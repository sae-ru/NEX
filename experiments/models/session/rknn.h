#pragma once
#include "rknn_api.h"

// Rockchip runtime v2. The artifact must already be compiled for this SoC.
// This is ordinary host I/O, not pass-through of the NPU's padded storage.
class Engine {
  Library lib{config().at("runtime").get<std::string>().c_str()};
  decltype(&rknn_init) init = lib.symbol<decltype(init)>("rknn_init");
  decltype(&rknn_destroy) destroy = lib.symbol<decltype(destroy)>("rknn_destroy");
  decltype(&rknn_query) query = lib.symbol<decltype(query)>("rknn_query");
  decltype(&rknn_inputs_set) set = lib.symbol<decltype(set)>("rknn_inputs_set");
  decltype(&rknn_run) execute = lib.symbol<decltype(execute)>("rknn_run");
  decltype(&rknn_outputs_get) get = lib.symbol<decltype(get)>("rknn_outputs_get");
  decltype(&rknn_outputs_release) release = lib.symbol<decltype(release)>("rknn_outputs_release");
  rknn_context ctx{};
  bool active = false;
  Buffer artifact;
  std::vector<rknn_input> inputs;
  std::vector<rknn_output> descriptors;

  static void check(int status, const char *operation) {
    if (status != RKNN_SUCC)
      throw Failure("E_MODEL_RUNTIME", std::string(operation) + " returned " + std::to_string(status));
  }
  static rknn_tensor_type element(const JSON &port) {
    switch (dtype(port)) {
    case 1: return RKNN_TENSOR_FLOAT32;
    case 2: return RKNN_TENSOR_UINT8;
    case 3: return RKNN_TENSOR_INT8;
    case 6: return RKNN_TENSOR_INT32;
    default: throw Failure("E_MODEL_CONFIGURATION", "unsupported RKNN tensor type");
    }
  }
  rknn_tensor_attr checkPort(uint32_t i, bool input) {
    rknn_tensor_attr attr{};
    attr.index = i;
    check(query(ctx, input ? RKNN_QUERY_INPUT_ATTR : RKNN_QUERY_OUTPUT_ATTR, &attr, sizeof(attr)),
          "rknn_query tensor");
    const auto &port = config().at(input ? "inputs" : "outputs")[i];
    const auto dims = port.at("shape").get<std::vector<uint32_t>>();
    auto length = strnlen(attr.name, sizeof(attr.name));
    if (length == sizeof(attr.name) || port.at("name") != std::string(attr.name, length) ||
        attr.index != i || attr.n_dims != dims.size() ||
        !std::equal(dims.begin(), dims.end(), attr.dims))
      throw Failure("E_MODEL_ARTIFACT", "RKNN name, order or shape mismatch");
    if (attr.fmt != RKNN_TENSOR_NCHW && attr.fmt != RKNN_TENSOR_NHWC &&
        attr.fmt != RKNN_TENSOR_UNDEFINED)
      throw Failure("E_MODEL_UNSUPPORTED", "packed RKNN tensor layout");
    // F32 explicitly requests runtime conversion. Integer ports are raw data.
    bool floating = element(port) == RKNN_TENSOR_FLOAT32;
    if ((!floating && (attr.type != element(port) || attr.size != tensorBytes(port))) ||
        (floating && attr.n_elems != tensorBytes(port) / sizeof(float)))
      throw Failure("E_MODEL_ARTIFACT", "RKNN tensor dtype or size mismatch");
    return attr;
  }

public:
  ~Engine() { if (active) destroy(ctx); }

  void open(Buffers &in, Buffers &out) {
    artifact = readArtifact();
    check(init(&ctx, artifact.data(), uint32_t(artifact.size()), 0, nullptr), "rknn_init");
    active = true;
    rknn_input_output_num ports{};
    check(query(ctx, RKNN_QUERY_IN_OUT_NUM, &ports, sizeof(ports)), "rknn_query count");
    if (ports.n_input != in.size() || ports.n_output != out.size())
      throw Failure("E_MODEL_ARTIFACT", "RKNN port count mismatch");
    for (uint32_t i = 0; i < ports.n_input; ++i) {
      auto attr = checkPort(i, true);
      rknn_input tensor{};
      tensor.index = i;
      tensor.buf = in[i].data();
      tensor.size = uint32_t(in[i].size());
      tensor.type = element(config().at("inputs")[i]);
      tensor.fmt = attr.fmt;
      inputs.push_back(tensor);
    }
    for (uint32_t i = 0; i < ports.n_output; ++i) {
      checkPort(i, false);
      rknn_output tensor{};
      tensor.index = i;
      tensor.is_prealloc = 1;
      tensor.want_float = element(config().at("outputs")[i]) == RKNN_TENSOR_FLOAT32;
      tensor.buf = out[i].data();
      tensor.size = uint32_t(out[i].size());
      descriptors.push_back(tensor);
    }
  }

  void run() {
    auto outputs = descriptors;
    check(set(ctx, uint32_t(inputs.size()), inputs.data()), "rknn_inputs_set");
    check(execute(ctx, nullptr), "rknn_run");
    auto count = uint32_t(outputs.size());
    check(get(ctx, count, outputs.data(), nullptr), "rknn_outputs_get");
    bool valid = true;
    for (size_t i = 0; i < count; ++i)
      valid &= outputs[i].index == i && outputs[i].buf == descriptors[i].buf &&
               outputs[i].size == descriptors[i].size;
    check(release(ctx, count, outputs.data()), "rknn_outputs_release");
    if (!valid) throw Failure("E_MODEL_RESPONSE", "unexpected RKNN output buffer");
  }
};
