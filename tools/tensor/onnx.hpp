#pragma once
#include "artifact.hpp"
#include "onnxruntime_c_api.h"
#include <chrono>
#include <future>
#ifdef NX_CUDA
#include <filesystem>
#endif
#include <map>
#ifdef NX_ZHOUYI
#include "zhouyi_provider_factory.h"
#endif
namespace nx {
// Resolve symbolic dimensions and validate every allocation before Run.
struct Onnx {
  struct Port {
    string name;
    Shape shape;
    DLDataType type;
    ONNXTensorElementDataType ort;
    std::vector<string> symbols;
  };
  std::vector<Port> in, out;
  const OrtApi *api = OrtGetApiBase()->GetApi(ORT_API_VERSION);
  OrtEnv *env = nullptr;
  OrtSessionOptions *options = nullptr;
  OrtSession *session = nullptr;
  OrtMemoryInfo *memory = nullptr;
  OrtAllocator *allocator = nullptr;
  DLDevice target{kDLCPU, 0};
  string backend_name;
  mutable std::atomic<bool> graph_bound{false};
  bool captured() const { return backend_name == "tensorrt_graph"; }
  int64_t max_batch;
  void check(OrtStatus *err) const {
    if (!err)
      return;
    string what = api->GetErrorMessage(err);
    api->ReleaseStatus(err);
    throw Error("E_TENSOR_ONNX", what.substr(0, 1024));
  }
  void release() noexcept {
    if (memory)
      api->ReleaseMemoryInfo(memory);
    if (session)
      api->ReleaseSession(session);
    if (options)
      api->ReleaseSessionOptions(options);
    if (env)
      api->ReleaseEnv(env);
  }
  Onnx(const Onnx &) = delete;
  ~Onnx() { release(); }
  static DLDataType convert(ONNXTensorElementDataType type) {
    switch (type) {
    case ONNX_TENSOR_ELEMENT_DATA_TYPE_UINT8:
      return dtype("u8");
    case ONNX_TENSOR_ELEMENT_DATA_TYPE_INT8:
      return dtype("i8");
    case ONNX_TENSOR_ELEMENT_DATA_TYPE_INT32:
      return dtype("i32");
    case ONNX_TENSOR_ELEMENT_DATA_TYPE_INT64:
      return dtype("i64");
    case ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT16:
      return dtype("f16");
    case ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT:
      return dtype("f32");
    case ONNX_TENSOR_ELEMENT_DATA_TYPE_DOUBLE:
      return dtype("f64");
    default:
      throw Error("E_TENSOR_TYPE", "unsupported ONNX element type");
    }
  }
  void ports(bool input) {
    size_t n;
    check((input ? api->SessionGetInputCount
                 : api->SessionGetOutputCount)(session, &n));
    need(n && n <= 16, "E_TENSOR_PORT", "expected 1..16 model ports");
    for (size_t i = 0; i < n; ++i) {
      char *raw = nullptr;
      check((input ? api->SessionGetInputName
                   : api->SessionGetOutputName)(session, i, allocator, &raw));
      string label(raw);
      allocator->Free(allocator, raw);
      OrtTypeInfo *type = nullptr;
      check((input ? api->SessionGetInputTypeInfo
                   : api->SessionGetOutputTypeInfo)(session, i, &type));
      std::unique_ptr<OrtTypeInfo, decltype(api->ReleaseTypeInfo)> guard(
          type, api->ReleaseTypeInfo);
      const OrtTensorTypeAndShapeInfo *meta = nullptr;
      check(api->CastTypeInfoToTensorInfo(type, &meta));
      need(meta, "E_TENSOR_TYPE", "expected dense tensors");
      size_t rank;
      check(api->GetDimensionsCount(meta, &rank));
      need(rank && rank <= 8, "E_TENSOR_SHAPE", "expected rank 1..8");
      Shape shape(rank);
      check(api->GetDimensions(meta, shape.data(), rank));
      ONNXTensorElementDataType elem;
      check(api->GetTensorElementType(meta, &elem));
      std::vector<const char *> rawSymbols(rank);
      check(api->GetSymbolicDimensions(meta, rawSymbols.data(), rank));
      std::vector<string> symbols;
      auto concrete = shape;
      for (size_t axis = 0; axis < rank; ++axis) {
        symbols.emplace_back(rawSymbols[axis] ? rawSymbols[axis] : "");
        if (concrete[axis] == -1)
          concrete[axis] = 1;
      }
      bytes(concrete, convert(elem));
      (input ? in : out)
          .push_back({label, shape, convert(elem), elem, std::move(symbols)});
    }
  }
  string port(bool input, int64_t index) const {
    auto &ports = input ? in : out;
    need(uint64_t(index) < ports.size(), "E_TENSOR_PORT",
         "port index out of range");
    return ports[index].name;
  }
  Onnx(const string &key, const string &backend, int64_t id, int64_t batch)
      : backend_name(backend), max_batch(batch) {
    need(api, "E_TENSOR_ABI", "ONNX Runtime C API 20 required");
    need(batch >= 1 && batch <= 1024 && id >= 0 && id < 64, "E_TENSOR_ARGUMENT",
         "invalid batch or device");
    try {
      string checked_sha;
      auto data = artifact(key, &checked_sha);
      check(api->CreateEnv(ORT_LOGGING_LEVEL_ERROR, "nex", &env));
      check(api->CreateSessionOptions(&options));
      check(api->SetIntraOpNumThreads(options, 1));
      check(api->SetInterOpNumThreads(options, 1));
      if (backend != "cpu")
        check(api->AddSessionConfigEntry(
            options, "session.disable_cpu_ep_fallback", "1"));
      if (backend == "cuda" || backend == "tensorrt" || captured()) {
#ifdef NX_CUDA
        target = {kDLCUDA, int32_t(id)};
        gpu::Device guard(id);
        if (backend == "cuda") {
          OrtCUDAProviderOptions cuda{};
          cuda.device_id = id;
          check(
              api->SessionOptionsAppendExecutionProvider_CUDA(options, &cuda));
        } else {
          OrtTensorRTProviderOptionsV2 *raw = nullptr;
          check(api->CreateTensorRTProviderOptions(&raw));
          std::unique_ptr<OrtTensorRTProviderOptionsV2,
                          decltype(api->ReleaseTensorRTProviderOptions)>
              owner(raw, api->ReleaseTensorRTProviderOptions);
          auto gpu = std::to_string(id);
          const char *keys[] = {"device_id", "trt_engine_cache_enable",
                                "trt_engine_cache_path",
                                "trt_cuda_graph_enable"};
          auto root = std::getenv("NEX_TENSOR_TRT_CACHE");
          auto cache = root && *root;
          string path;
          if (cache) {
            // ORT may otherwise give graphs with the same name but different
            // shapes the same cached plan. Separate validated model bytes.
            auto tag = checked_sha + "-" + backend + "-" + gpu + "-" +
                       OrtGetApiBase()->GetVersionString();
            auto hash = digest(reinterpret_cast<const uint8_t *>(tag.data()),
                               tag.size());
            path = (std::filesystem::path(root) / hash).string();
            std::error_code ec;
            std::filesystem::create_directories(path, ec);
            need(!ec, "E_TENSOR_CACHE",
                 "cannot prepare TensorRT cache directory");
          }
          const char *vals[] = {gpu.c_str(), "1", path.c_str(), "1"};
          size_t count = cache ? 3 : 1;
          if (captured()) {
            keys[count] = "trt_cuda_graph_enable";
            vals[count++] = "1";
          }
          check(api->UpdateTensorRTProviderOptions(raw, keys, vals, count));
          check(api->SessionOptionsAppendExecutionProvider_TensorRT_V2(options,
                                                                       raw));
        }
#else
        throw Error("E_TENSOR_DEVICE", "build with cuda for GPU execution");
#endif
      } else if (backend == "zhouyi" && id == 0) {
#ifdef NX_ZHOUYI
        const char *operators = std::getenv("OPERATOR_PATH");
        need(operators && *operators, "E_TENSOR_DEVICE",
             "set OPERATOR_PATH for Zhouyi");
        check(OrtSessionOptionsAppendExecutionProvider_Zhouyi(options));
#else
        throw Error("E_TENSOR_DEVICE", "build with ZHOUYI=1");
#endif
      } else
        need(backend == "cpu" && id == 0, "E_TENSOR_DEVICE",
             "unsupported ONNX backend or device");
      check(api->CreateSessionFromArray(env, data.data(), data.size(), options,
                                        &session));
      check(api->GetAllocatorWithDefaultOptions(&allocator));
      if (target.device_type == kDLCPU)
        check(api->CreateCpuMemoryInfo(OrtArenaAllocator, OrtMemTypeDefault,
                                       &memory));
      else
        check(api->CreateMemoryInfo("Cuda", OrtDeviceAllocator,
                                    target.device_id, OrtMemTypeDefault,
                                    &memory));
      ports(true);
      ports(false);
      if (captured())
        for (const auto *ports : {&in, &out})
          for (const auto &port : *ports)
            for (auto dim : port.shape)
              need(dim > 0, "E_TENSOR_PROFILE",
                   "TensorRT CUDA graphs require static shapes");
    } catch (...) {
      release();
      throw;
    }
  }

  struct Bound {
    const Onnx &owner;
    OrtIoBinding *binding = nullptr;
    std::vector<OrtValue *> values;
    std::vector<Tensor> inputs, outputs;
    void bind(const Tensor &value, const Port &port, bool input) {
      OrtValue *raw = nullptr;
      owner.check(owner.api->CreateTensorWithDataAsOrtValue(
          owner.memory, value.data(), value.size(), value.shape.data(),
          value.shape.size(), port.ort, &raw));
      values.push_back(raw);
      owner.check((input ? owner.api->BindInput : owner.api->BindOutput)(
          binding, port.name.c_str(), raw));
    }
    void release() noexcept {
      if (binding)
        owner.api->ReleaseIoBinding(binding);
      for (auto *v : values)
        owner.api->ReleaseValue(v);
    }
    Bound(const Bound &) = delete;
    ~Bound() { release(); }
    Bound(const Onnx &s, const std::vector<Tensor> &args,
          const std::vector<Tensor> *reuse = nullptr,
          const std::vector<Shape> &profile = {}, bool prepared = false)
        : owner(s), inputs(args) {
      need(args.size() == s.in.size(), "E_TENSOR_PORT", "input count mismatch");
      uint64_t n = 0;
      std::map<string, int64_t> known;
      int64_t batch = 0;
      need(profile.empty() || profile.size() == s.out.size(), "E_TENSOR_PORT",
           "profile covers every output");
      for (size_t i = 0; i < args.size(); ++i) {
        const auto &v = args[i];
        v.validate();
        auto shape = s.in[i].shape;
        need(shape.size() == v.shape.size(), "E_TENSOR_SHAPE",
             "input rank differs from model");
        for (size_t axis = 0; axis < shape.size(); ++axis)
          if (shape[axis] == -1) {
            const auto dim = v.shape[axis];
            const auto &sym = s.in[i].symbols[axis];
            if (!axis) {
              need(dim <= s.max_batch, "E_TENSOR_BATCH",
                   "dynamic batch exceeds session profile");
              if (!batch)
                batch = dim;
              if (sym.empty())
                need(batch == dim, "E_TENSOR_BATCH",
                     "inconsistent unnamed batch");
            }
            if (!sym.empty())
              need(known.emplace(sym, dim).first->second == dim,
                   "E_TENSOR_SHAPE", "inconsistent dimension " + sym);
            shape[axis] = dim;
          }
        need(v.shape == shape && v.dense() &&
                 name(v.type) == name(s.in[i].type),
             "E_TENSOR_SHAPE", "incompatible input " + s.in[i].name);
        need(v.device.device_type == s.target.device_type &&
                 v.device.device_id == s.target.device_id,
             "E_TENSOR_DEVICE", "explicit tensor transfer required");
        n = add(n, v.size());
      }
      std::vector<Shape> shapes;
      for (auto &p : s.out) {
        auto shape = p.shape;
        auto index = shapes.size();
        if (!profile.empty())
          need(profile[index].size() == shape.size(), "E_TENSOR_SHAPE",
               "invalid output rank");
        for (size_t axis = 0; axis < shape.size(); ++axis) {
          const auto &symbol = p.symbols[axis];
          if (shape[axis] == -1) {
            if (!symbol.empty() && known.contains(symbol))
              shape[axis] = known.at(symbol);
            else if (!profile.empty())
              shape[axis] = profile[index][axis];
            else if (!axis && symbol.empty() && batch)
              shape[axis] = batch;
            else
              throw Error("E_TENSOR_PROFILE",
                          "supply an explicit shape for " + p.name);
            if (!symbol.empty())
              need(known.emplace(symbol, shape[axis]).first->second ==
                       shape[axis],
                   "E_TENSOR_SHAPE", "inconsistent output symbol");
          }
          need(profile.empty() || profile[index][axis] == shape[axis],
               "E_TENSOR_SHAPE", "profile contradicts model");
        }
        n = add(n, bytes(shape, p.type));
        shapes.push_back(shape);
      }
      if (n > limits.io)
        throw Error("E_TENSOR_LIMIT", "total I/O required " +
                                          std::to_string(n) + ", limit " +
                                          std::to_string(limits.io));
      if (reuse) {
        need(reuse->size() == shapes.size(), "E_TENSOR_PORT",
             "unexpected output count");
        for (size_t i = 0; i < shapes.size(); ++i)
          need((*reuse)[i].shape == shapes[i], "E_TENSOR_SHAPE",
               "new output sizes require a new plan");
      }
#ifdef NX_CUDA
      if (s.captured()) {
        need(prepared && !reuse, "E_TENSOR_PROFILE",
             "use prepare once per graph session");
        for (auto &x : inputs)
          x = gpu::allocate(x.shape, x.type, s.target.device_id);
        stage(args);
      }
#endif
      values.reserve(args.size() + shapes.size());
      s.check(s.api->CreateIoBinding(s.session, &binding));
      try {
        for (size_t i = 0; i < args.size(); ++i) {
          inputs[i].wait();
          bind(inputs[i], s.in[i], true);
        }
        for (size_t i = 0; i < shapes.size(); ++i) {
          if (reuse) {
            outputs.push_back((*reuse)[i]);
            bind(outputs.back(), s.out[i], false);
            continue;
          }
#ifdef NX_CUDA
          if (s.target.device_type == kDLCUDA)
            outputs.push_back(
                gpu::allocate(shapes[i], s.out[i].type, s.target.device_id));
          else
#endif
            outputs.push_back(Tensor::cpu(shapes[i], s.out[i].type));
          bind(outputs.back(), s.out[i], false);
        }
        if (s.captured() && s.graph_bound.exchange(true))
          throw Error("E_TENSOR_PROFILE",
                      "a CUDA graph session already owns a plan");
      } catch (...) {
        release();
        throw;
      }
    }
#ifdef NX_CUDA
    // A captured engine retains its I/O addresses. Rebinding to fresh
    // allocations would replay the graph with stale data.
    void stage(const std::vector<Tensor> &args) {
      gpu::Device guard(owner.target.device_id);
      need(args.size() == inputs.size(), "E_TENSOR_PORT",
           "input count mismatch");
      for (size_t i = 0; i < args.size(); ++i) {
        auto &a = args[i];
        a.validate();
        need(a.device.device_type == kDLCUDA &&
                 a.device.device_id == owner.target.device_id && a.dense() &&
                 a.shape == inputs[i].shape &&
                 name(a.type) == name(inputs[i].type),
             "E_TENSOR_SHAPE", "CUDA graph input differs");
        a.wait();
      }
      auto q = gpu::queue(owner.target.device_id, 0);
      std::lock_guard guard_stream(q->submit);
      try {
        for (size_t i = 0; i < args.size(); ++i) {
          gpu::check(cudaMemcpyAsync(inputs[i].data(), args[i].data(),
                                     args[i].size(), cudaMemcpyDeviceToDevice,
                                     q->stream));
          stats.d2d += args[i].size();
        }
        gpu::check(cudaStreamSynchronize(q->stream));
      } catch (...) {
        cudaStreamSynchronize(q->stream);
        throw;
      }
    }
#endif
    void run(const OrtRunOptions *opts = nullptr) {
      const bool gpu = owner.target.device_type == kDLCUDA;
      const bool npu = !gpu && owner.backend_name == "zhouyi";
      Timing measure(gpu ? stats.gpu_ns : npu ? stats.npu_ns : stats.cpu_ns);
      owner.check(owner.api->RunWithBinding(owner.session, opts, binding));
      owner.check(owner.api->SynchronizeBoundOutputs(binding));
      (gpu   ? stats.gpu_calls
       : npu ? stats.npu_calls
             : stats.cpu_calls)
          .fetch_add(1, std::memory_order_relaxed);
      ++stats.calls;
    }
  };
  std::vector<Tensor> run(const std::vector<Tensor> &args) const {
    Bound bound(*this, args);
    bound.run();
    return std::move(bound.outputs);
  }
};
// Each job owns all storage and the model, never a NEX call token. Closing a
// pending job requests termination and joins before unloading vendor code.
struct Job {
  static inline std::mutex gate;
  static inline std::condition_variable changed;
  struct Admission {
    bool waiting = true;
    std::chrono::steady_clock::time_point queued_at;
    Admission() {
      std::lock_guard guard(gate);
      if (stats.running + stats.queued >= limits.workers + limits.queued) {
        ++stats.rejected;
        throw Error("E_TENSOR_BUSY", "inference queue full");
      }
      Stats::observe(stats.peak, ++stats.queued);
      if (limits.timing)
        queued_at = std::chrono::steady_clock::now();
    }
    void enter(const std::atomic<bool> &stop) {
      std::unique_lock guard(gate);
      changed.wait(
          guard, [&] { return stop.load() || stats.running < limits.workers; });
      if (stop.load())
        throw Error("E_TENSOR_CANCELLED", "cancelled before dispatch");
      --stats.queued;
      ++stats.running;
      waiting = false;
      if (limits.timing)
        stats.queue_ns += std::chrono::duration_cast<std::chrono::nanoseconds>(
                              std::chrono::steady_clock::now() - queued_at)
                              .count();
    }
    ~Admission() {
      {
        std::lock_guard guard(gate);
        if (waiting)
          --stats.queued;
        else
          --stats.running;
      }
      changed.notify_all();
    }
  };
  std::unique_ptr<Admission> admission = std::make_unique<Admission>();
  std::shared_ptr<Onnx> session;
  Onnx::Bound bound;
  OrtRunOptions *options = nullptr;
  std::shared_future<void> done;
  std::atomic<bool> cancelled{false};
  std::mutex finish;
  bool collected = false;
  Job(std::shared_ptr<Onnx> s, const std::vector<Tensor> &xs)
      : session(std::move(s)), bound(*session, xs) {
    try {
      session->check(session->api->CreateRunOptions(&options));
      done = std::async(std::launch::async, [this] {
               auto ticket = std::move(admission);
               ticket->enter(cancelled);
#ifdef NX_CUDA
               if (session->target.device_type == kDLCUDA) {
                 gpu::Device guard(session->target.device_id);
                 bound.run(options);
                 return;
               }
#endif
               bound.run(options);
             }).share();
    } catch (...) {
      if (options)
        session->api->ReleaseRunOptions(options);
      throw;
    }
  }
  bool ready() const {
    return done.wait_for(std::chrono::milliseconds(0)) ==
           std::future_status::ready;
  }
  bool cancel() {
    std::lock_guard guard(finish);
    if (ready() || cancelled.exchange(true))
      return false;
    ++stats.cancelled;
    {
      std::lock_guard sync(gate);
    }
    changed.notify_all();
    session->check(session->api->RunOptionsSetTerminate(options));
    return true;
  }
  std::vector<Tensor> collect(int64_t ms) {
    need(ms >= 0 && ms <= 300000, "E_TENSOR_TIMEOUT", "expected 0..300000 ms");
    if (done.wait_for(std::chrono::milliseconds(ms)) !=
        std::future_status::ready) {
      ++stats.timeouts;
      throw Error("E_TENSOR_TIMEOUT", "result still pending");
    }
    std::lock_guard guard(finish);
    need(!cancelled, "E_TENSOR_CANCELLED", "operation cancelled");
    need(!collected, "E_TENSOR_CLOSED", "output already collected");
    done.get();
    collected = true;
    return bound.outputs;
  }
  ~Job() {
    try {
      cancel();
    } catch (...) {
    }
    done.wait();
    session->api->ReleaseRunOptions(options);
  }
};
struct Prepared {
  std::shared_ptr<Onnx> session;
  Onnx::Bound bound;
  std::mutex mutex;
  bool done = false;
  int64_t last_ns = 0;
  bool timed = false;
  std::vector<Shape> profile;
  Prepared(std::shared_ptr<Onnx> s, const std::vector<Tensor> &xs,
           std::vector<Shape> shapes = {})
      : session(std::move(s)), bound(*session, xs, nullptr, shapes, true),
        profile(std::move(shapes)) {
    if (const auto *setting = std::getenv("NEX_TENSOR_TIMING"))
      timed = std::strcmp(setting, "1") == 0;
  }
  void execute_bound() {
    done = false;
    if (timed) {
      auto start = std::chrono::steady_clock::now();
      bound.run();
      last_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
                    std::chrono::steady_clock::now() - start)
                    .count();
    } else {
      bound.run();
    }
    done = true;
  }
  int64_t engine_ns() {
    std::lock_guard lock(mutex);
    need(done && timed, "E_TENSOR_TIMING",
         "set NEX_TENSOR_TIMING=1 and complete a run");
    return last_ns;
  }
  void run() {
    std::lock_guard lock(mutex);
    execute_bound();
  }
  // Bind fresh input addresses without copying them or reallocating the output
  // storage. Keep all old addresses alive until the new binding is complete.
  void run_with(const std::vector<Tensor> &args) {
    std::lock_guard lock(mutex);
#ifdef NX_CUDA
    if (session->captured()) {
      done = false;
      bound.stage(args);
    } else
#endif
      replace_binding(args);
    execute_bound();
  }
  void replace_binding(const std::vector<Tensor> &args) {
    Onnx::Bound next(*session, args, &bound.outputs, profile);
    std::swap(bound.binding, next.binding);
    bound.inputs.swap(next.inputs);
    bound.values.swap(next.values);
  }
  // A snapshot never aliases memory written by a subsequent invocation.
  Tensor snapshot(int64_t i) {
    std::lock_guard lock(mutex);
    need(done && uint64_t(i) < bound.outputs.size(), "E_TENSOR_PORT",
         "no completed output for this index");
    auto &x = bound.outputs[i];
#ifdef NX_CUDA
    if (x.device.device_type == kDLCUDA) {
      auto copy = gpu::download(x, 0);
      copy.wait();
      return copy;
    }
#endif
    return Tensor::cpu(x.shape, x.type, x.data());
  }
};
} // namespace nx
