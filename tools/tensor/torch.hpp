#pragma once
#include "artifact.hpp"
#include <ATen/DLConvertor.h>
#include <string_view>
#include <torch/script.h>

namespace nx {
struct TorchModel {
  std::mutex lock;
  torch::jit::Module module;
  int id;
  TorchModel(const string &alias, int64_t gpu) {
    need(gpu >= -1 && gpu < 64, "E_TENSOR_DEVICE", "invalid Torch device");
    id = int(gpu);
    auto raw = artifact(alias);
    std::istringstream stream(
        string(reinterpret_cast<char *>(raw.data()), raw.size()));
    try {
      module =
          torch::jit::load(stream, id < 0 ? torch::Device(torch::kCPU)
                                          : torch::Device(torch::kCUDA, id));
      module.eval();
    } catch (const std::exception &) {
      throw Error("E_TENSOR_TORCH_LOAD",
                  "cannot load TorchScript on the selected device");
    }
  }
  std::vector<Tensor> forward(const std::vector<Tensor> &inputs) {
    need(!inputs.empty() && inputs.size() <= 64, "E_TENSOR_PORT",
         "expected 1..64 inputs");
    std::lock_guard guard(lock);
    c10::InferenceMode guard_grad;
    std::vector<torch::jit::IValue> args;
    for (const auto &x : inputs) {
      x.wait();
      need((id < 0 && x.device.device_type == kDLCPU) ||
               (id >= 0 && x.device.device_type == kDLCUDA &&
                id == x.device.device_id),
           "E_TENSOR_DEVICE",
           "input and Torch session must use the same device");
      // Authorized modules must treat shared DLPack inputs as read-only.
      args.emplace_back(at::fromDLPack(export_dl(x)));
    }
    Timing monitor(id >= 0 ? stats.gpu_ns : stats.cpu_ns);
    std::vector<at::Tensor> results;
    try {
      auto result = module.forward(args);
      if (result.isTensor())
        results.push_back(result.toTensor());
      else if (result.isTensorList())
        results = result.toTensorVector();
      else if (result.isTuple()) {
        for (const auto &element : result.toTupleRef().elements()) {
          need(element.isTensor(), "E_TENSOR_TYPE",
               "expected a flat tensor tuple");
          results.push_back(element.toTensor());
        }
      }
      need(!results.empty() && results.size() <= 64, "E_TENSOR_PORT",
           "expected 1..64 tensor outputs");
    } catch (const Error &) {
      throw;
    } catch (const std::exception &e) {
      // Vendor diagnostics may include source paths and private model metadata.
      std::string_view message(e.what());
      if (message.find("same device") != message.npos ||
          message.find("different devices") != message.npos)
        throw Error("E_TENSOR_DEVICE", "mixed Torch devices; export weights as "
                                       "parameters or registered buffers");
      throw Error(
          "E_TENSOR_TORCH_RUN",
          "TorchScript forward failed; check the input and operator support");
    }
    for (const auto &y : results)
      need(y.is_contiguous() && y.device() == args.front().toTensor().device(),
           "E_TENSOR_LAYOUT", "expected contiguous outputs on input device");
#ifdef NX_CUDA
    if (id >= 0) {
      gpu::Device guard(id);
      gpu::check(cudaDeviceSynchronize());
    }
#endif
    if (id >= 0)
      ++stats.gpu_calls;
    else
      ++stats.cpu_calls;
    ++stats.calls;
    std::vector<Tensor> outputs;
    for (auto &y : results)
      outputs.emplace_back(import_dl(at::toDLPack(y), y.nbytes()));
    return outputs;
  }
};
} // namespace nx
