#pragma once
#include "onnxruntime_c_api.h"
#ifdef NEX_SESSION_ZHOUYI
#include "zhouyi_provider_factory.h"
#endif

// Sessions retain the OrtValues over our reusable dense CPU buffers. A CUDA EP
// may transfer those buffers internally. No device-resident I/O is implied.
class Engine {
  Library library{config().at("runtime").get<std::string>().c_str()};
  const OrtApi *api = nullptr;
  OrtEnv *env = nullptr;
  OrtSessionOptions *options = nullptr;
  OrtSession *session = nullptr;
  OrtMemoryInfo *memory = nullptr;
  OrtAllocator *allocator = nullptr;
  std::vector<const char *> inputNames, outputNames;
  std::vector<OrtValue *> inputs, outputs;
  std::vector<const OrtValue *> arguments;

  void check(OrtStatus *status, const char *code = "E_MODEL_RUNTIME") {
    if (!status) return;
    std::string message = api->GetErrorMessage(status);
    api->ReleaseStatus(status);
    throw Failure(code, message);
  }

  void bind(bool incoming, Buffers &buffers) {
    const auto &ports = config().at(incoming ? "inputs" : "outputs");
    auto &names = incoming ? inputNames : outputNames;
    auto &values = incoming ? inputs : outputs;
    size_t count = 0;
    check(incoming ? api->SessionGetInputCount(session, &count)
                   : api->SessionGetOutputCount(session, &count));
    if (count != ports.size()) throw Failure("E_MODEL_ARTIFACT", "port count mismatch");
    names.reserve(count);
    values.resize(count, nullptr);
    for (size_t i = 0; i < count; ++i) {
      char *name = nullptr;
      check(incoming ? api->SessionGetInputName(session, i, allocator, &name)
                     : api->SessionGetOutputName(session, i, allocator, &name));
      names.push_back(name);
      if (ports[i].at("name") != name) throw Failure("E_MODEL_ARTIFACT", "port name/order mismatch");
      OrtTypeInfo *raw = nullptr;
      check(incoming ? api->SessionGetInputTypeInfo(session, i, &raw)
                     : api->SessionGetOutputTypeInfo(session, i, &raw));
      std::unique_ptr<OrtTypeInfo, decltype(api->ReleaseTypeInfo)> info(raw, api->ReleaseTypeInfo);
      const OrtTensorTypeAndShapeInfo *shape = nullptr;
      check(api->CastTypeInfoToTensorInfo(info.get(), &shape));
      if (!shape) throw Failure("E_MODEL_ARTIFACT", "expected dense tensors");
      ONNXTensorElementDataType type;
      size_t rank = 0;
      check(api->GetTensorElementType(shape, &type));
      check(api->GetDimensionsCount(shape, &rank));
      const auto dims = ports[i].at("shape").get<std::vector<int64_t>>();
      if (uint32_t(type) != dtype(ports[i]) || rank != dims.size())
        throw Failure("E_MODEL_ARTIFACT", "dtype or rank mismatch");
      std::vector<int64_t> actual(rank);
      check(api->GetDimensions(shape, actual.data(), rank));
      if (actual != dims) throw Failure("E_MODEL_ARTIFACT", "expected exact static dimensions");
      check(api->CreateTensorWithDataAsOrtValue(memory, buffers[i].data(), buffers[i].size(),
                                               dims.data(), rank, type, &values[i]));
    }
  }

public:
  ~Engine() {
    if (!api) return;
    for (auto v : outputs) if (v) api->ReleaseValue(v);
    for (auto v : inputs) if (v) api->ReleaseValue(v);
    for (auto v : inputNames) allocator->Free(allocator, const_cast<char *>(v));
    for (auto v : outputNames) allocator->Free(allocator, const_cast<char *>(v));
    if (memory) api->ReleaseMemoryInfo(memory);
    if (session) api->ReleaseSession(session);
    if (options) api->ReleaseSessionOptions(options);
    if (env) api->ReleaseEnv(env);
  }

  void open(Buffers &in, Buffers &out) {
    auto base = library.symbol<decltype(&OrtGetApiBase)>("OrtGetApiBase")();
    api = base->GetApi(ORT_API_VERSION);
    if (!api) throw Failure("E_MODEL_ABI", "ONNX Runtime C API 20 unavailable");
    check(api->CreateEnv(ORT_LOGGING_LEVEL_WARNING, "nex", &env));
    check(api->CreateSessionOptions(&options));
    check(api->SetIntraOpNumThreads(options, 1));
    check(api->SetInterOpNumThreads(options, 1));
    if (config().at("backend") == "onnx-cuda") {
      OrtCUDAProviderOptions cuda{};
      cuda.device_id = config().at("device").get<int>();
      check(api->AddSessionConfigEntry(options, "session.disable_cpu_ep_fallback", "1"));
      check(api->SessionOptionsAppendExecutionProvider_CUDA(options, &cuda), "E_MODEL_UNAVAILABLE");
    }
#ifdef NEX_SESSION_ZHOUYI
    if (config().at("backend") != "onnx-zhouyi" || !std::getenv("OPERATOR_PATH"))
      throw Failure("E_MODEL_CONFIGURATION", "set OPERATOR_PATH before starting the Zhouyi host");
    auto append = library.symbol<decltype(&OrtSessionOptionsAppendExecutionProvider_Zhouyi)>(
        "OrtSessionOptionsAppendExecutionProvider_Zhouyi");
    check(api->AddSessionConfigEntry(options, "session.disable_cpu_ep_fallback", "1"));
    check(append(options), "E_MODEL_UNAVAILABLE");
#endif
    auto data = readArtifact();
    check(api->CreateSessionFromArray(env, data.data(), data.size(), options, &session),
          "E_MODEL_ARTIFACT");
    check(api->GetAllocatorWithDefaultOptions(&allocator));
    check(api->CreateCpuMemoryInfo(OrtArenaAllocator, OrtMemTypeDefault, &memory));
    bind(true, in);
    bind(false, out);
    arguments.assign(inputs.begin(), inputs.end());
  }

  void run() {
    check(api->Run(session, nullptr, inputNames.data(), arguments.data(), arguments.size(),
                   outputNames.data(), outputs.size(), outputs.data()));
  }
};
