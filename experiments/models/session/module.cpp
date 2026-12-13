// Trusted in-process adapter. A pinned NEX module owns one model and one set of
// host tensors. The request and its FFI handles never outlive model_run.
#include "common.h"
#include <memory>
#include <array>
#include <thread>

namespace {
using Buffer = std::vector<uint8_t>;
using Buffers = std::vector<Buffer>;

std::filesystem::path artifactPath() {
  Dl_info image{};
  if (!dladdr(reinterpret_cast<void *>(&artifactPath), &image) || !image.dli_fname)
    throw Failure("E_MODEL_ARTIFACT", "cannot locate loaded model bundle");
  return std::filesystem::path(image.dli_fname).parent_path() / "model.bin";
}

Buffer readArtifact() {
  auto path = artifactPath();
  auto size = std::filesystem::file_size(path);
  if (!size || size > 64 * 1024 * 1024)
    throw Failure("E_MODEL_ARTIFACT", "invalid model size");
  Buffer result(size);
  std::ifstream file(path, std::ios::binary);
  if (!file.read(reinterpret_cast<char *>(result.data()), size))
    throw Failure("E_MODEL_ARTIFACT", "cannot read model");
  return result;
}

Buffers allocatePorts(const char *direction) {
  Buffers values;
  for (const auto &port : config().at(direction))
    values.emplace_back(tensorBytes(port));
  return values;
}
} // namespace

#if defined(NEX_SESSION_ORT)
#include "ort.h"
#elif defined(NEX_SESSION_RKNN)
#include "rknn.h"
#elif defined(NEX_SESSION_TORCH)
#include "torch.h"
#else
#error "Select a session backend"
#endif

namespace {
struct State {
  Buffers inputs = allocatePorts("inputs"), outputs = allocatePorts("outputs");
  std::unique_ptr<Engine> engine;
  // Fixed by the immutable module configuration. Recheck the actual
  // buffers on every call without parsing tensor dimensions again.
  struct Port { uint32_t size, type; };
  static std::vector<Port> ports(const char *direction) {
    std::vector<Port> result;
    for (const auto &port : config().at(direction))
      result.push_back({tensorBytes(port),dtype(port)});
    return result;
  }
  const std::vector<Port> inputPorts=ports("inputs"), outputPorts=ports("outputs");

  uint64_t runs = 0;
};

nex_ffi_status run(const nex_ffi_api_v1 *api, nex_ffi_call call, const nex_ffi_ref *args,
                   uint64_t count, nex_ffi_ref *out, void *batch) noexcept {
  try {
    if (count != 1) return NEX_FFI_ARGUMENT;
    FFI(api->poll(call));
    static const bool validated = []{ validateConfiguration(); return true; }();
    (void)validated;
    static std::mutex mutex;
    std::unique_lock lock(mutex, std::defer_lock);
    while (!lock.try_lock()) {
      FFI(api->poll(call));
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    // Reuse only buffers owned by this module. Reject malformed input before
    // initializing the vendor runtime. Every call completely replaces all inputs.
    static State state;
    uint64_t n = 0;
    FFI(api->child_count(call, args[0], &n));
    const uint64_t frames = batch ? n : 1;
    if (batch && (state.inputs.size()!=1 || state.outputs.size()!=1))
      throw Failure("E_MODEL_PORT", "frame lists require a single input and output");
    if (!frames || frames>16 || n!=frames*state.inputs.size())
      throw Failure("E_MODEL_PORT", "wrong input count");
    if (batch && frames*(state.inputs.front().size()+state.outputs.front().size())>786432)
      throw Failure("E_MODEL_SIZE", "combined frames exceed host tensor limit");
    const bool tracing = std::getenv("NEX_MODEL_TRACE_FILE") != nullptr;
    // A batch has a single output per frame. A single frame has at most
    // 16 configured ports. Keep the handles scoped to this one FFI call.
    std::array<nex_ffi_ref,16> values;
    const size_t valueCount=frames*state.outputs.size();
    if(valueCount>values.size())throw Failure("E_MODEL_PORT","too many output ports");
    for (size_t frame=0; frame<frames; ++frame) {
      for (size_t i = 0; i < state.inputs.size(); ++i) {
        nex_ffi_ref child{};
        uint64_t size = 0, copied = 0;
        FFI(api->child(call, args[0], frame*state.inputs.size()+i, &child));
        FFI(api->byte_size(call, child, &size));
        auto &bytes = state.inputs[i];
        if (size != bytes.size()) throw Failure("E_MODEL_SIZE", "wrong input byte count");
        FFI(api->copy_bytes(call, child, 0, bytes.data(), size, &copied));
        if (size != copied) return NEX_FFI_INTERNAL;
        validateTensor(bytes,state.inputPorts[i].size,state.inputPorts[i].type);
      }
      const bool cold = !state.engine;
      if (cold) {
        FFI(api->poll(call));
        auto engine = std::make_unique<Engine>();
        engine->open(state.inputs, state.outputs);
        state.engine = std::move(engine);
      }
      FFI(api->poll(call));
      using Clock = std::chrono::steady_clock;
      const auto start = tracing ? Clock::now() : Clock::time_point{};
      try {
        state.engine->run();
      } catch (...) {
        state.engine.reset();
        throw;
      }
      const auto elapsed = tracing ? Clock::now() - start : Clock::duration{};
#ifdef NEX_SESSION_ZHOUYI
      // The provider creates process-wide driver objects lazily. Register
      // teardown after the first run so the graph is released before those
      // objects, even if dlclose defers module cleanup until process exit.
      struct CloseGraph {
        State &owner;
        ~CloseGraph() { owner.engine.reset(); }
      };
      static CloseGraph closeGraph{state};
#endif
      ++state.runs;
      FFI(api->poll(call));
      for (size_t i = 0; i < state.outputs.size(); ++i) {
        const auto &bytes = state.outputs[i];
        validateTensor(bytes,state.outputPorts[i].size,state.outputPorts[i].type);
        FFI(api->make_bytes(call, bytes.data(), bytes.size(), &values[frame*state.outputs.size()+i]));
      }
      if (tracing)
        trace({{"schema", "nex.model-session/1"}, {"backend", config().at("backend")},
               {"sha256", config().at("sha256")}, {"cold", cold}, {"run", state.runs},
               {"host_run_ns", std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed).count()}});
    }
    nex_ffi_ref result{};
    FFI(api->make_list(call, values.data(), valueCount, &result));
    return api->make_success(call, result, out);
  } catch (const Failure &e) {
    return failure(api, call, out, e.code, e.what());
  } catch (const std::exception &e) {
    return failure(api, call, out, "E_MODEL_RUNTIME", e.what());
  } catch (...) {
    return NEX_FFI_INTERNAL;
  }
}
} // namespace

NEX_FFI_MODULE_EXPORT const nex_ffi_module_v1 *nex_ffi_module_entry(uint32_t abi, uint32_t size) {
#ifdef NEX_SESSION_BATCH
  static int batchTag;
#endif
  static const nex_ffi_export_v1 exports[] = {
#ifdef NEX_SESSION_BATCH
      {sizeof(nex_ffi_export_v1), 0, "model_run_many", NEX_MODEL_SIGNATURE, run, &batchTag},
#endif
      {sizeof(nex_ffi_export_v1), 0, "model_run", NEX_MODEL_SIGNATURE, run, nullptr}};
  static const nex_ffi_module_v1 module = {
      NEX_FFI_MODULE_ABI_V1, sizeof(nex_ffi_module_v1), sizeof(exports)/sizeof(exports[0]), sizeof(nex_ffi_export_v1), exports};
  return abi == NEX_FFI_ABI_V1 && size >= sizeof(nex_ffi_api_v1) ? &module : nullptr;
}
