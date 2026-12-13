#pragma once
#include <ATen/ATen.h>
#include <c10/core/InferenceMode.h>
#ifdef NEX_SESSION_AOTI
#include <torch/csrc/inductor/aoti_package/model_package_loader.h>
#else
#include <torch/script.h>
#endif

class Engine {
  const c10::Device device = config().at("device_kind") == "GPU"
      ? c10::Device(c10::kCUDA, config().at("device").get<int>())
      : c10::Device(c10::kCPU);
  std::vector<at::Tensor> hostInputs, hostOutputs, inputs;
#ifdef NEX_SESSION_AOTI
  std::unique_ptr<torch::inductor::AOTIModelPackageLoader> model;
#else
  std::optional<torch::jit::Module> model;
#endif

  static at::ScalarType element(const JSON &port) {
    switch (dtype(port)) {
    case 1: return at::kFloat;
    case 2: return at::kByte;
    case 3: return at::kChar;
    case 6: return at::kInt;
    default: throw Failure("E_MODEL_CONFIGURATION", "unsupported tensor dtype");
    }
  }
  static void bind(const char *direction, Buffers &buffers, std::vector<at::Tensor> &views) {
    const auto &ports = config().at(direction);
    for (size_t i = 0; i < ports.size(); ++i) {
      auto dims = ports[i].at("shape").get<std::vector<int64_t>>();
      views.emplace_back(at::from_blob(buffers[i].data(), dims, at::TensorOptions().dtype(element(ports[i]))));
    }
  }

public:
  void open(Buffers &in, Buffers &out) {
    c10::InferenceMode guard;
    bind("inputs", in, hostInputs);
    bind("outputs", out, hostOutputs);
    for (const auto &t : hostInputs)
      inputs.push_back(device.is_cuda() ? at::empty_like(t, t.options().device(device)) : t);
#ifdef NEX_SESSION_AOTI
    model = std::make_unique<torch::inductor::AOTIModelPackageLoader>(
        artifactPath().string(), "model", true, 1, device.index());
#else
    model.emplace(torch::jit::load(artifactPath().string(), device));
    model->eval();
#endif
  }

  void run() {
    c10::InferenceMode guard;
    if (device.is_cuda())
      for (size_t i = 0; i < inputs.size(); ++i) inputs[i].copy_(hostInputs[i]);
#ifdef NEX_SESSION_AOTI
    auto result = model->run(inputs);
#else
    std::vector<torch::jit::IValue> args(inputs.begin(), inputs.end());
    auto value = model->forward(args);
    std::vector<at::Tensor> result;
    if (value.isTensor()) result.push_back(value.toTensor());
    else if (value.isTensorList()) result = value.toTensorVector();
    else if (value.isTuple()) {
      for (const auto &v : value.toTupleRef().elements()) {
        if (!v.isTensor()) throw Failure("E_MODEL_RESPONSE", "expected a flat tensor tuple");
        result.push_back(v.toTensor());
      }
    } else throw Failure("E_MODEL_RESPONSE", "expected tensors");
#endif
    if (result.size() != hostOutputs.size()) throw Failure("E_MODEL_RESPONSE", "wrong output count");
    for (size_t i = 0; i < result.size(); ++i) {
      const auto &v = result[i];
      if (!v.defined() || v.device() != device || v.layout() != at::kStrided ||
          v.scalar_type() != hostOutputs[i].scalar_type() || v.sizes() != hostOutputs[i].sizes())
        throw Failure("E_MODEL_RESPONSE", "wrong output device, shape or type");
      hostOutputs[i].copy_(v);
    }
  }
};
