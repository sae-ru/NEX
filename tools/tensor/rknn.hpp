#pragma once
#include "artifact.hpp"
#include <rknn_api.h>

namespace nx {
// The public port uses host tensors. The Rockchip runtime owns accelerator
// memory.
struct Rknn : std::enable_shared_from_this<Rknn> {
  rknn_context ctx{};
  std::vector<uint8_t> model;
  std::mutex lock;
  rknn_tensor_attr input{}, output{};
  Shape shape(const rknn_tensor_attr &a) {
    need(a.n_dims > 0 && a.n_dims <= 8, "E_TENSOR_SHAPE",
         "unsupported RKNN rank");
    Shape dims(a.dims, a.dims + a.n_dims);
    need(volume(dims) == a.n_elems, "E_TENSOR_SHAPE", "invalid RKNN layout");
    return dims;
  }
  static void check(int status) {
    if (status != RKNN_SUCC)
      throw Error("E_TENSOR_RKNN", "RKNN status " + std::to_string(status));
  }
  Rknn(const string &alias) : model(artifact(alias)) {
    check(rknn_init(&ctx, model.data(), uint32_t(model.size()), 0, nullptr));
    try {
      rknn_input_output_num ports{};
      check(rknn_query(ctx, RKNN_QUERY_IN_OUT_NUM, &ports, sizeof(ports)));
      need(ports.n_input == 1 && ports.n_output == 1, "E_TENSOR_PORT",
           "RKNN requires one input and output");
      check(rknn_query(ctx, RKNN_QUERY_INPUT_ATTR, &input, sizeof(input)));
      check(rknn_query(ctx, RKNN_QUERY_OUTPUT_ATTR, &output, sizeof(output)));
      need(input.fmt == RKNN_TENSOR_NHWC || input.fmt == RKNN_TENSOR_NCHW,
           "E_TENSOR_LAYOUT", "unsupported RKNN layout");
      shape(input);
      shape(output);
    } catch (...) {
      rknn_destroy(ctx);
      throw;
    }
  }
  ~Rknn() { if (rknn_destroy(ctx) != RKNN_SUCC) ++stats.release_errors; }
  struct Release {
    std::shared_ptr<Rknn> owner;
    rknn_tensor_mem *mem;
    void operator()(void *) const {
      std::lock_guard guard(owner->lock);
      if (rknn_destroy_mem(owner->ctx, mem) != RKNN_SUCC) ++stats.release_errors;
    }
  };
  Tensor upload(const Tensor &x) {
    host_dense(x);
    need(shape(input) == x.shape && x.size() == input.size &&
             input.size_with_stride <= input.size &&
             ((name(x.type) == "i8" && input.type == RKNN_TENSOR_INT8) ||
              (name(x.type) == "u8" && input.type == RKNN_TENSOR_UINT8) ||
              (name(x.type) == "f32" && input.type == RKNN_TENSOR_FLOAT32)),
         "E_TENSOR_LAYOUT", "RKNN DMA requires matching, unpadded input");
    auto y = Tensor::layout(x.shape, x.type, {kDLExtDev, 0});
    rknn_tensor_mem *mem;
    {
      std::lock_guard guard(lock);
      mem = rknn_create_mem(ctx, uint32_t(x.size()));
    }
    need(mem, "E_TENSOR_MEMORY", "RKNN allocation failed");
    y.storage->ptr = {mem->virt_addr, Release{shared_from_this(), mem}};
    need(mem->virt_addr && mem->size >= x.size(), "E_TENSOR_MEMORY",
         "RKNN memory not mapped");
    std::memcpy(y.data(), x.data(), x.size());
    stats.h2d += x.size();
    {
      std::lock_guard guard(lock);
      check(rknn_mem_sync(ctx, mem, RKNN_MEMORY_SYNC_TO_DEVICE));
    }
    return y;
  }
  Tensor predict(const Tensor &x) {
    if (x.device.device_type == kDLExtDev) {
      auto region = std::get_deleter<Release>(x.storage->ptr);
      need(region && region->owner.get() == this && x.dense() && !x.offset,
           "E_TENSOR_DEVICE", "RKNN input belongs to another session");
    } else
      host_dense(x);
    auto type = name(x.type);
    need(shape(input) == x.shape &&
             ((input.type == RKNN_TENSOR_INT8 && type == "i8") ||
              (input.type == RKNN_TENSOR_UINT8 && type == "u8") ||
              type == "f32"),
         "E_TENSOR_TYPE", "invalid RKNN input");
    auto dims = shape(output);
    need(x.size() + bytes(dims, dtype("f32")) <= limits.io, "E_TENSOR_LIMIT",
         "combined RKNN I/O too large");
    Tensor y = Tensor::cpu(dims, dtype("f32"));
    rknn_input in{};
    in.type = type == "f32" ? RKNN_TENSOR_FLOAT32 : input.type;
    in.fmt = input.fmt;
    in.size = x.size();
    in.buf = x.data();
    rknn_output out{};
    out.is_prealloc = 1;
    out.want_float = 1;
    out.buf = y.data();
    out.size = y.size();
    std::lock_guard guard(lock);
    Timing monitor(stats.npu_ns);
    check(rknn_inputs_set(ctx, 1, &in));
    check(rknn_run(ctx, nullptr));
    check(rknn_outputs_get(ctx, 1, &out, nullptr));
    bool ok = out.buf == y.data() && out.size == y.size();
    check(rknn_outputs_release(ctx, 1, &out));
    need(ok, "E_TENSOR_RKNN", "invalid output buffer");
    ++stats.npu_calls;
    ++stats.calls;
    return y;
  }
};
} // namespace nx
