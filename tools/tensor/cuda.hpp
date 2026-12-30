#pragma once
#include "tensor.hpp"
#ifndef NX_CUDA_VIDEO_ONLY
#include <cublas_v2.h>
#endif
#include <cuda_runtime_api.h>
#ifndef NX_CUDA_VIDEO_ONLY
#include <cudnn.h>
#endif
#include <map>
namespace nx::gpu {
inline void check(cudaError_t e) {
  if (e != cudaSuccess)
    throw Error("E_TENSOR_CUDA", cudaGetErrorString(e));
}
#ifndef NX_CUDA_VIDEO_ONLY
inline void check(cublasStatus_t e) {
  if (e != CUBLAS_STATUS_SUCCESS)
    throw Error("E_TENSOR_CUBLAS", "cuBLAS status " + std::to_string(int(e)));
}
inline void check(cudnnStatus_t e) {
  if (e != CUDNN_STATUS_SUCCESS)
    throw Error("E_TENSOR_CUDNN", cudnnGetErrorString(e));
}
#endif
struct Device {
  int old = -1;
  explicit Device(int64_t id) {
    need(id >= 0 && id < 64, "E_TENSOR_DEVICE", "invalid CUDA device id");
    check(cudaGetDevice(&old));
    if (old != id)
      check(cudaSetDevice(int(id)));
  }
  ~Device() {
    if (old >= 0)
      cudaSetDevice(old);
  }
};
struct Queue {
  int device;
  cudaStream_t stream = nullptr;
#ifndef NX_CUDA_VIDEO_ONLY
  cublasHandle_t blas = nullptr;
  cudnnHandle_t dnn = nullptr;
#endif
  std::mutex submit;
  explicit Queue(int device) : device(device) {
    check(cudaStreamCreateWithFlags(&stream, cudaStreamNonBlocking));
  }
#ifndef NX_CUDA_VIDEO_ONLY
  cublasHandle_t matrix() {
    if (!blas)
      check(cublasCreate(&blas));
    check(cublasSetStream(blas, stream));
    return blas;
  }
  cudnnHandle_t neural() {
    if (!dnn)
      check(cudnnCreate(&dnn));
    check(cudnnSetStream(dnn, stream));
    return dnn;
  }
#endif
  ~Queue() {
    int old = -1;
    cudaGetDevice(&old);
    cudaSetDevice(device);
    cudaStreamSynchronize(stream);
#ifndef NX_CUDA_VIDEO_ONLY
    if (blas)
      cublasDestroy(blas);
    if (dnn)
      cudnnDestroy(dnn);
#endif
    cudaStreamDestroy(stream);
    if (old >= 0)
      cudaSetDevice(old);
  }
};
inline std::shared_ptr<Queue> queue(int device, int64_t slot) {
  need(slot >= 0 && slot < 8, "E_TENSOR_STREAM", "stream index outside 0..7");
  static std::mutex lock;
  static std::map<std::pair<int, int64_t>, std::shared_ptr<Queue>> queues;
  std::lock_guard guard(lock);
  auto &q = queues[{device, slot}];
  if (!q)
    q = std::make_shared<Queue>(device);
  return q;
}
struct Event final : Fence {
  std::shared_ptr<Queue> q;
  std::vector<Tensor> inputs;
  cudaEvent_t value = nullptr;
  Event(std::shared_ptr<Queue> q, std::vector<Tensor> inputs)
      : q(std::move(q)), inputs(std::move(inputs)) {
    check(cudaEventCreateWithFlags(&value, cudaEventDisableTiming));
  }
  ~Event() {
    int old = -1;
    cudaGetDevice(&old);
    cudaSetDevice(q->device);
    cudaEventSynchronize(value);
    cudaEventDestroy(value);
    if (old >= 0)
      cudaSetDevice(old);
  }
  bool ready() override {
    Device g(q->device);
    auto status = cudaEventQuery(value);
    if (status == cudaErrorNotReady)
      return false;
    check(status);
    return true;
  }
  void wait() override {
    Device g(q->device);
    check(cudaEventSynchronize(value));
    ++stats.waits;
  }
};
template <class F>
inline Tensor submit(Tensor out, int id, int64_t slot,
                     std::vector<Tensor> inputs, F enqueue) {
  auto q = queue(id, slot);
  std::lock_guard lock(q->submit);
  auto ready = std::make_shared<Event>(q, std::move(inputs));
  for (auto &x : ready->inputs) {
    if (auto ev = std::dynamic_pointer_cast<Event>(x.storage->fence))
      check(cudaStreamWaitEvent(q->stream, ev->value, 0));
    else
      x.wait();
  }
  try {
    enqueue(*q, out);
    check(cudaEventRecord(ready->value, q->stream));
  } catch (...) {
    cudaStreamSynchronize(q->stream);
    throw;
  }
  out.storage->fence = ready;
  return out;
}
// Storage destroys the producer fence first. Only retired allocations enter
// this bounded, exact-size device cache. Do not retain a CUDA context here.
struct Pool {
  struct Block {
    int device;
    uint64_t size;
    void *pointer;
  };
  std::mutex mutex;
  std::array<Block, 64> blocks{};
  void *acquire(int id, uint64_t n) {
    std::lock_guard guard(mutex);
    for (auto &b : blocks)
      if (b.pointer && b.device == id && b.size == n) {
        stats.cached -= n;
        ++stats.reused;
        return std::exchange(b.pointer, nullptr);
      }
    return nullptr;
  }
  bool put(int id, uint64_t n, void *p) {
    std::lock_guard guard(mutex);
    if (stats.cached + n > limits.gpu_cache)
      return false;
    for (auto &b : blocks)
      if (!b.pointer) {
        b = {id, n, p};
        stats.cached += n;
        return true;
      }
    return false;
  }
  uint64_t trim() noexcept {
    std::lock_guard guard(mutex);
    int old = -1;
    cudaGetDevice(&old);
    uint64_t bytes = 0;
    for (auto &b : blocks)
      if (b.pointer && cudaSetDevice(b.device) == cudaSuccess) {
        if (cudaFree(b.pointer) == cudaSuccess) {
          bytes += b.size;
          b.pointer = nullptr;
        }
      }
    if (old >= 0)
      cudaSetDevice(old);
    stats.cached -= bytes;
    return bytes;
  }
  ~Pool() { trim(); if (stats.cached.load()) ++stats.release_errors; }
};
inline Pool &pool() {
  static Pool idle;
  return idle;
}
inline Tensor allocate(const Shape &shape, DLDataType type, int id) {
  Device g(id);
  auto y = Tensor::layout(shape, type, {kDLCUDA, id});
  auto n = y.size();
  void *p = pool().acquire(id, n);
  if (!p) {
    auto rc = cudaMalloc(&p, n);
    if (rc == cudaErrorMemoryAllocation && pool().trim())
      rc = cudaMalloc(&p, n);
    check(rc);
  }
  Stats::observe(stats.device_peak, stats.device_live.fetch_add(n) + n);
  y.storage->ptr = {p, [id, n](void *p) {
                      stats.device_live -= n;
                      if (pool().put(id, n, p))
                        return;
                      int old = -1;
                      cudaGetDevice(&old);
                      cudaSetDevice(id);
                      if (cudaFree(p) != cudaSuccess) ++stats.release_errors;
                      if (old >= 0)
                        cudaSetDevice(old);
                    }};
  return y;
}
inline Tensor upload(const Tensor &x, int64_t id, int64_t slot) {
  host_dense(x);
  Device g(id);
  return submit(allocate(x.shape, x.type, id), id, slot, {x},
                [&](Queue &q, Tensor &out) {
                  check(cudaMemcpyAsync(out.data(), x.data(), x.size(),
                                        cudaMemcpyHostToDevice, q.stream));
                  stats.h2d += x.size();
                });
}
inline int device(const Tensor &x) {
  need(x.dense() && x.device.device_type == kDLCUDA, "E_TENSOR_DEVICE",
       "expected dense CUDA tensor");
  return x.device.device_id;
}
inline Tensor download(const Tensor &x, int64_t slot) {
  int id = device(x);
  Device g(id);
  auto y = Tensor::layout(x.shape, x.type);
  void *p = nullptr;
  check(cudaMallocHost(&p, y.size()));
  y.storage->ptr = {p, [](void *p) { cudaFreeHost(p); }};
  return submit(std::move(y), id, slot, {x}, [&](Queue &q, Tensor &out) {
    check(cudaMemcpyAsync(out.data(), x.data(), x.size(),
                          cudaMemcpyDeviceToHost, q.stream));
    stats.d2h += x.size();
  });
}
#ifndef NX_CUDA_VIDEO_ONLY
inline Tensor gemm(const Tensor &a, const Tensor &b, int64_t slot) {
  int id = device(a);
  Device g(id);
  need(device(b) == id && a.shape.size() == 2 && b.shape.size() == 2 &&
           a.shape[1] == b.shape[0] && name(a.type) == "f32" &&
           name(b.type) == "f32",
       "E_TENSOR_SHAPE", "GEMM requires f32 [m,k] and [k,n] on one GPU");
  int m = a.shape[0], k = a.shape[1], n = b.shape[1];
  return submit(allocate({m, n}, a.type, id), id, slot, {a, b},
                [&](Queue &q, Tensor &out) {
                  float alpha = 1, beta = 0;
                  // Transpose the problem for the column-major BLAS convention.
                  check(cublasSgemm(q.matrix(), CUBLAS_OP_N, CUBLAS_OP_N, n, m,
                                    k, &alpha, (const float *)b.data(), n,
                                    (const float *)a.data(), k, &beta,
                                    (float *)out.data(), n));
                });
}
struct Activation {
  cudnnTensorDescriptor_t desc = nullptr;
  cudnnActivationDescriptor_t op = nullptr;
  ~Activation() {
    if (op)
      cudnnDestroyActivationDescriptor(op);
    if (desc)
      cudnnDestroyTensorDescriptor(desc);
  }
};
inline Tensor relu(const Tensor &x, int64_t slot) {
  int id = device(x);
  Device g(id);
  need(name(x.type) == "f32" || name(x.type) == "f16", "E_TENSOR_TYPE",
       "ReLU expects f32 or f16");
  return submit(
      allocate(x.shape, x.type, id), id, slot, {x}, [&](Queue &q, Tensor &out) {
        Activation a;
        check(cudnnCreateTensorDescriptor(&a.desc));
        check(cudnnSetTensor4dDescriptor(a.desc, CUDNN_TENSOR_NCHW,
                                         x.type.bits == 32 ? CUDNN_DATA_FLOAT
                                                           : CUDNN_DATA_HALF,
                                         1, 1, 1, int(volume(x.shape))));
        check(cudnnCreateActivationDescriptor(&a.op));
        check(cudnnSetActivationDescriptor(a.op, CUDNN_ACTIVATION_RELU,
                                           CUDNN_PROPAGATE_NAN, 0));
        float alpha = 1, beta = 0;
        check(cudnnActivationForward(q.neural(), a.op, &alpha, a.desc, x.data(),
                                     &beta, a.desc, out.data()));
      });
}
#endif
} // namespace nx::gpu
