#pragma once
#include "dlpack/dlpack.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace nx {
using Shape = std::vector<int64_t>;
using std::string;
struct Error : std::runtime_error {
  const char *code;
  Error(const char *code, string what)
      : std::runtime_error(std::move(what)), code(code) {}
};
inline void need(bool ok, const char *code, const string &message) {
  if (!ok)
    throw Error(code, message);
}

struct Limits {
  uint64_t workers = 8, queued = 32, gpu_cache = 64ull << 20;
  bool timing = false;
  uint64_t elements = 1ull << 24, io = 128ull << 20, artifact = 512ull << 20,
           pool = 768ull << 20;
};
inline Limits limits;
inline void configure() {
  static std::once_flag once;
  std::call_once(once, [] {
    Limits selected;
    auto set = [](const char *key, uint64_t &v, uint64_t ceiling,
                  bool allowZero = false) {
      if (auto s = std::getenv(key)) {
        auto end = s + std::strlen(s);
        auto p = std::from_chars(s, end, v);
        need(p.ec == std::errc{} && p.ptr == end && (allowZero || v > 0) &&
                 v <= ceiling,
             "E_TENSOR_LIMIT", key);
      }
    };
    set("NEX_TENSOR_ELEMENTS", selected.elements, 1ull << 28);
    set("NEX_TENSOR_IO_BYTES", selected.io, 1ull << 30);
    set("NEX_TENSOR_ARTIFACT_BYTES", selected.artifact, 1ull << 30);
    set("NEX_TENSOR_POOL_BYTES", selected.pool, 1ull << 30);
    set("NEX_TENSOR_WORKERS", selected.workers, 32);
    set("NEX_TENSOR_QUEUE", selected.queued, 128);
    set("NEX_TENSOR_GPU_CACHE_BYTES", selected.gpu_cache, 1ull << 30, true);
    auto *timing = std::getenv("NEX_TENSOR_TIMING");
    selected.timing = timing && std::strcmp(timing, "1") == 0;
    limits = selected;
  });
}
struct Stats {
  std::atomic<uint64_t> queued{}, running{}, peak{}, rejected{}, cancelled{},
      timeouts{}, queue_ns{}, cpu_ns{}, gpu_ns{}, npu_ns{}, cpu_calls{},
      gpu_calls{}, npu_calls{}, device_live{}, device_peak{}, cached{},
      reused{}, frames{}, d2d{};
  static void observe(std::atomic<uint64_t> &high, uint64_t n) {
    auto prev = high.load(std::memory_order_relaxed);
    while (prev < n &&
           !high.compare_exchange_weak(prev, n, std::memory_order_relaxed)) {
    }
  }

  std::atomic<uint64_t> live{}, high{}, allocations{}, host{}, h2d{}, d2h{},
      calls{}, waits{};
  std::atomic<uint64_t> release_errors{};
  ~Stats() {
    const auto *flag = std::getenv("NEX_MEMCHECK");
    if (!flag || std::strcmp(flag, "1") != 0)
      return;
    // Storage, idle pools and session owners constructed after stats retire first.
    std::fprintf(stderr, "NEX_TENSOR_MEMORY/1 %llu %llu %llu %llu %llu %llu %llu\n",
                 static_cast<unsigned long long>(live.load()),
                 static_cast<unsigned long long>(device_live.load()),
                 static_cast<unsigned long long>(device_peak.load()),
                 static_cast<unsigned long long>(cached.load()),
                 static_cast<unsigned long long>(gpu_calls.load()),
                 static_cast<unsigned long long>(npu_calls.load()),
                 static_cast<unsigned long long>(release_errors.load()));
  }
  void acquire(uint64_t bytes) {
    uint64_t old = live.load();
    do {
      need(old <= limits.pool && bytes <= limits.pool - old, "E_TENSOR_POOL",
           "tensor storage budget exhausted");
    } while (!live.compare_exchange_weak(old, old + bytes));
    auto value = high.load();
    while (value < old + bytes &&
           !high.compare_exchange_weak(value, old + bytes)) {
    }
    ++allocations;
  }
};
inline Stats stats;
struct Timing {
  using Clock = std::chrono::steady_clock;
  std::atomic<uint64_t> &ns;
  Clock::time_point start;
  explicit Timing(std::atomic<uint64_t> &counter) : ns(counter) {
    if (limits.timing)
      start = Clock::now();
  }
  ~Timing() {
    if (limits.timing)
      ns.fetch_add(std::chrono::duration_cast<std::chrono::nanoseconds>(
                       Clock::now() - start)
                       .count(),
                   std::memory_order_relaxed);
  }
};

inline uint64_t mul(uint64_t a, uint64_t b) {
  need(!b || a <= UINT64_MAX / b, "E_TENSOR_SHAPE", "tensor size overflow");
  return a * b;
}
inline uint64_t add(uint64_t a, uint64_t b) {
  need(a <= UINT64_MAX - b, "E_TENSOR_SHAPE", "tensor offset overflow");
  return a + b;
}
inline uint64_t volume(const Shape &dims) {
  need(!dims.empty() && dims.size() <= 8, "E_TENSOR_SHAPE",
       "expected rank 1..8");
  uint64_t count = 1;
  for (auto d : dims) {
    need(d > 0, "E_TENSOR_SHAPE", "expected positive dimensions");
    count = mul(count, d);
  }
  if (count > limits.elements)
    throw Error("E_TENSOR_LIMIT", "elements required " + std::to_string(count) +
                                      ", limit " +
                                      std::to_string(limits.elements));
  return count;
}
inline Shape contiguous(const Shape &shape) {
  Shape steps(shape.size(), 1);
  for (size_t i = shape.size() - 1; i > 0; --i)
    steps[i - 1] = steps[i] * shape[i];
  return steps;
}
inline DLDataType dtype(const string &s) {
  if (s == "u8")
    return {kDLUInt, 8, 1};
  if (s == "i8")
    return {kDLInt, 8, 1};
  if (s == "i32")
    return {kDLInt, 32, 1};
  if (s == "i64")
    return {kDLInt, 64, 1};
  if (s == "f16")
    return {kDLFloat, 16, 1};
  if (s == "f32")
    return {kDLFloat, 32, 1};
  if (s == "f64")
    return {kDLFloat, 64, 1};
  throw Error("E_TENSOR_TYPE", "unsupported dtype");
}
inline string name(DLDataType t) {
  need(t.lanes == 1, "E_TENSOR_TYPE", "vector lanes unsupported");
  for (auto s : {"u8", "i8", "i32", "i64", "f16", "f32", "f64"}) {
    auto other = dtype(s);
    if (t.bits == other.bits && t.code == other.code)
      return s;
  }
  throw Error("E_TENSOR_TYPE", "unsupported scalar type");
}
inline uint64_t bytes(const Shape &shape, DLDataType t) {
  name(t);
  auto n = mul(volume(shape), t.bits / 8);
  if (n > limits.io)
    throw Error("E_TENSOR_LIMIT", "bytes required " + std::to_string(n) +
                                      ", limit " + std::to_string(limits.io));
  return n;
}

// A completion owns its producer, dependent inputs and event until the stream
// settles.
struct Fence {
  virtual void wait() = 0;
  virtual bool ready() = 0;
  virtual ~Fence() = default;
};
struct Storage {
  const uint64_t capacity;
  std::shared_ptr<void> ptr;
  std::shared_ptr<Fence> fence;
  explicit Storage(uint64_t n) : capacity(n) { stats.acquire(n); }
  Storage(const Storage &) = delete;
  ~Storage() {
    fence.reset();
    ptr.reset();
    stats.live -= capacity;
  }
};
struct Tensor {
  std::shared_ptr<Storage> storage;
  Shape shape, steps;
  DLDataType type{};
  DLDevice device{kDLCPU, 0};
  uint64_t offset = 0;
  uint64_t size() const { return bytes(shape, type); }
  bool dense() const { return steps == contiguous(shape); }
  void wait() const {
    if (storage->fence)
      storage->fence->wait();
  }
  bool ready() const { return !storage->fence || storage->fence->ready(); }
  uint8_t *data() const {
    return static_cast<uint8_t *>(storage->ptr.get()) + offset;
  }
  void validate() const {
    size();
    need(storage && steps.size() == shape.size() &&
             offset % (type.bits / 8) == 0,
         "E_TENSOR_VIEW", "invalid storage, rank or alignment");
    uint64_t span = 1;
    for (size_t i = 0; i < shape.size(); ++i) {
      need(steps[i] > 0, "E_TENSOR_VIEW", "strides must be positive");
      span = add(span, mul(shape[i] - 1, steps[i]));
    }
    need(add(offset, mul(span, type.bits / 8)) <= storage->capacity,
         "E_TENSOR_VIEW", "view outside allocation");
  }
  Tensor slice(int64_t axis, int64_t first, int64_t count, int64_t step) const {
    need(axis >= 0 && uint64_t(axis) < shape.size() && first >= 0 &&
             count > 0 && step > 0 && first < shape[axis] &&
             count - 1 <= (shape[axis] - 1 - first) / step,
         "E_TENSOR_VIEW", "slice outside view");
    Tensor t = *this;
    t.shape[axis] = count;
    t.offset = add(offset, mul(mul(first, steps[axis]), type.bits / 8));
    uint64_t stride = mul(steps[axis], step);
    need(stride <= INT64_MAX, "E_TENSOR_VIEW", "stride too large");
    t.steps[axis] = stride;
    t.validate();
    return t;
  }
  static Tensor layout(Shape shape, DLDataType type,
                       DLDevice device = {kDLCPU, 0}) {
    auto st = std::make_shared<Storage>(bytes(shape, type));
    return {st, shape, contiguous(shape), type, device, 0};
  }
  static Tensor cpu(const Shape &dims, DLDataType type,
                    const void *src = nullptr) {
    auto t = layout(dims, type);
    auto n = t.size();
    auto *ptr = ::operator new(n, std::align_val_t(64));
    t.storage->ptr = {
        ptr, [](void *p) { ::operator delete(p, std::align_val_t(64)); }};
    if (src) {
      std::memcpy(ptr, src, n);
      stats.host += n;
    } else
      std::memset(ptr, 0, n);
    return t;
  }
};

// DLManagedTensor is the v0.x exchange ABI used by ATen. Metadata and data
// both outlive the exporting Tensor. Import consumes the owner even on error.
inline DLManagedTensor *export_dl(const Tensor &t) {
  t.validate();
  t.wait();
  auto m = std::make_unique<DLManagedTensor>();
  auto *owner = new Tensor(t);
  m->manager_ctx = owner;
  m->dl_tensor = {owner->storage->ptr.get(),
                  t.device,
                  int32_t(t.shape.size()),
                  t.type,
                  owner->shape.data(),
                  owner->steps.data(),
                  t.offset};
  m->deleter = [](DLManagedTensor *m) {
    delete static_cast<Tensor *>(m->manager_ctx);
    delete m;
  };
  return m.release();
}
inline Tensor import_dl(DLManagedTensor *m, uint64_t capacity) {
  need(m && m->deleter, "E_DLPACK", "missing managed tensor owner");
  std::shared_ptr<DLManagedTensor> keep(m, m->deleter);
  auto &d = m->dl_tensor;
  need(d.data && d.shape && d.ndim > 0 && d.ndim <= 8 &&
           d.device.device_id >= 0 &&
           (d.device.device_type == kDLCPU || d.device.device_type == kDLCUDA ||
            d.device.device_type == kDLExtDev),
       "E_DLPACK", "unsupported device, rank or data");
  Shape shape(d.shape, d.shape + d.ndim);
  bytes(shape, d.dtype);
  auto st = std::make_shared<Storage>(capacity);
  st->ptr = std::shared_ptr<void>(keep, d.data);
  Tensor t{st,
           shape,
           d.strides ? Shape(d.strides, d.strides + d.ndim) : contiguous(shape),
           d.dtype,
           d.device,
           d.byte_offset};
  t.validate();
  return t;
}
inline string device_name(const Tensor &t) {
  if (t.device.device_type == kDLCPU)
    return "cpu";
  return (t.device.device_type == kDLCUDA ? "cuda:" : "npu:") +
         std::to_string(t.device.device_id);
}
inline void host_dense(const Tensor &t) {
  need(t.device.device_type == kDLCPU && t.dense(), "E_TENSOR_LAYOUT",
       "expected contiguous CPU tensor");
  t.wait();
}
} // namespace nx
