#include "assignment.hpp"
#include "config.hpp"
#include "nex_ffi_module.h"
#include "payload.hpp"
#include "tensor.hpp"
#include <cmath>
#include <cstdio>
#include <string_view>
#ifdef NX_ARTIFACTS
#include "artifact.hpp"
#ifdef NX_WEIGHTS
#include "weights.hpp"
#endif
#endif
#ifdef NX_CUDA
#include "cuda.hpp"
#ifdef NX_NVJPEG
#include "video_nvjpeg.hpp"
#endif
#endif
#ifdef NX_ORT
#include "onnx.hpp"
#endif
#ifdef NX_OPENCV
#include "vision.hpp"
#endif
#ifdef NX_FFMPEG
#include "video_pool.hpp"
#endif
#ifdef NX_TORCH
#include "torch.hpp"
#endif
#ifdef NX_RKNN
#include "rknn.hpp"
#endif

namespace nx {
using Ref = nex_ffi_ref;
struct Host {
  nex_ffi_status status;
};
inline void check(nex_ffi_status s) {
  if (s == NEX_FFI_RESOURCE_CLOSED)
    throw Error("E_TENSOR_CLOSED", "resource is closed");
  if (s)
    throw Host{s};
}
struct Call {
  const nex_ffi_api_v1 &api;
  nex_ffi_call token;
  const Ref *arg;
  void poll() const { check(api.poll(token)); }
  int64_t number(Ref r) const {
    int64_t v;
    check(api.get_i64(token, r, &v));
    return v;
  }
  int64_t i(int j) const { return number(arg[j]); }
  double real(Ref r) const {
    double v;
    check(api.get_f64(token, r, &v));
    need(std::isfinite(v), "E_TENSOR_ARGUMENT", "non-finite number");
    return v;
  }
  bool b(int j) const {
    uint32_t v;
    check(api.get_bool(token, arg[j], &v));
    return v;
  }
  string text(int j) const {
    uint64_t size, done;
    check(api.byte_size(token, arg[j], &size));
    need(size > 0 && size <= 256, "E_TENSOR_ARGUMENT", "expected short name");
    string s(size, ' ');
    check(api.copy_bytes(token, arg[j], 0,
                         reinterpret_cast<uint8_t *>(s.data()), size, &done));
    need(done == size, "E_TENSOR_ARGUMENT", "short read");
    return s;
  }
  std::pair<const uint8_t *, uint64_t> view(int j) const {
    uint64_t size;
    const uint8_t *data;
    check(api.byte_size(token, arg[j], &size));
    need(size && size <= limits.io, "E_TENSOR_LIMIT", "invalid payload size");
    check(api.borrow_bytes(token, arg[j], 0, size, &data));
    return {data, size};
  }
  std::vector<Ref> children(int j, uint64_t maximum = 32) const {
    uint64_t n;
    check(api.child_count(token, arg[j], &n));
    need(n > 0 && n <= maximum, "E_TENSOR_ARGUMENT", "invalid list length");
    std::vector<Ref> result(n);
    for (size_t k = 0; k < n; ++k)
      check(api.child(token, arg[j], k, &result[k]));
    return result;
  }
  Shape ints(int j) const {
    Shape a;
    for (auto r : children(j))
      a.push_back(number(r));
    return a;
  }
  std::vector<double> floats(int j) const {
    std::vector<double> a;
    for (auto r : children(j))
      a.push_back(real(r));
    return a;
  }
  Ref integer(int64_t n) const {
    Ref r;
    check(api.make_i64(token, n, &r));
    return r;
  }
  Ref boolean(bool n) const {
    Ref r;
    check(api.make_bool(token, n, &r));
    return r;
  }
  Ref string_ref(const string &s) const {
    Ref r;
    check(api.make_string(token, (const uint8_t *)s.data(), s.size(), &r));
    return r;
  }
  Ref numbers(const Shape &vals) const {
    std::vector<Ref> refs;
    for (auto n : vals)
      refs.push_back(integer(n));
    Ref r;
    check(api.make_list(token, refs.data(), refs.size(), &r));
    return r;
  }
  template <class T> T &get(int j, Ref item = 0) const {
    nex_ffi_type type;
    check(api.argument_type(token, j, &type));
    if (item) {
      nex_ffi_type child;
      check(api.type_child(token, type, 0, 0, &child));
      type = child;
    }
    void *p = nullptr;
    check(api.resource_borrow(token, item ? item : arg[j], type, &p));
    return *static_cast<T *>(p);
  }
  const Tensor &t(int j = 0) const { return get<Tensor>(j); }
  template <class T> Ref own(T x, uint64_t charge = 0) const {
    nex_ffi_type result, type;
    check(api.result_type(token, &result));
    check(api.type_child(token, result, 0, 0, &type));
    Ref r;
    auto factory = [](const nex_ffi_api_v1 *, nex_ffi_call, void *src,
                      void **out) noexcept -> nex_ffi_status {
      try {
        *out = new T(std::move(*static_cast<T *>(src)));
        return NEX_FFI_OK;
      } catch (...) {
        return NEX_FFI_LIMIT;
      }
    };
    check(api.resource_create(
        token, type, sizeof(T) + charge, factory,
        [](void *p) { delete static_cast<T *>(p); }, &x, &r));
    return r;
  }
  Ref tensor(Tensor v) const {
    v.validate();
    auto n = v.storage->capacity;
    return own(std::move(v), n);
  }
  Ref full_f32() const {
    auto shape = ints(0);
    auto number = real(arg[1]);
    need(std::isfinite(float(number)), "E_TENSOR_TYPE", "f32 overflow");
    auto value = Tensor::cpu(shape, nx::dtype("f32"));
    std::fill_n(reinterpret_cast<float *>(value.data()), volume(shape),
                float(number));
    return tensor(std::move(value));
  }
  Ref payload(Payload v) const {
    auto n = v.data->capacity();
    return own(std::move(v), n);
  }
  Ref payload_size() const { return integer(get<Payload>(0).data->size()); }
  Ref payload_read() const {
    const auto &v = *get<Payload>(0).data;
    auto offset = i(1), count = i(2);
    need(offset >= 0 && count >= 0 && count <= 1048576 &&
             uint64_t(offset) <= v.size() &&
             uint64_t(count) <= v.size() - offset,
         "E_PAYLOAD_RANGE", "invalid byte range");
    Ref out;
    check(api.make_bytes(token, count ? v.data() + offset : nullptr, count,
                         &out));
    stats.host += count;
    return out;
  }
  Ref payload_tensor() const {
    auto &blob = get<Payload>(0);
    auto dims = ints(1);
    auto type = nx::dtype(text(2));
    need(bytes(dims, type) == blob.data->size(), "E_TENSOR_SIZE",
         "payload size mismatch");
    auto x = Tensor::layout(dims, type);
    x.storage->ptr = std::shared_ptr<void>(blob.data, blob.data->data());
    return tensor(std::move(x));
  }
  std::pair<const uint8_t *, uint64_t> body(int j) const {
    uint64_t n = 0;
    check(api.byte_size(token, arg[j], &n));
    return n ? view(j) : std::pair<const uint8_t *, uint64_t>{nullptr, 0};
  }
#ifdef NX_VALKEY
  Ref kv_get() const { return payload(kv::get(text(0), i(1), i(2))); }
  Ref kv_set_tensor() const {
    auto &x = t(1);
    host_dense(x);
    kv::set(text(0), x.data(), x.size(), i(2), i(3));
    return boolean(true);
  }
  Ref kv_set() const {
    auto [data, n] = body(1);
    kv::set(text(0), data, n, i(2), i(3));
    return boolean(true);
  }
#endif
#ifdef NX_HTTP
  using Reader = std::shared_ptr<http::Download>;
  Ref stream(const string &profile) const {
    return own(std::make_shared<http::Download>(profile, text(0), i(1), i(2)),
               http::Download::window);
  }
  Ref http_open() const { return stream("HTTP"); }
  Ref s3_open() const { return stream("S3"); }
  Ref stream_cancel() const { return boolean(get<Reader>(0)->cancel()); }
  Ref stream_next() const {
    auto data = get<Reader>(0)->read(i(1), [&] { poll(); });
    Ref r;
    check(api.make_bytes(token, data.data(), data.size(), &r));
    return r;
  }
  std::vector<double> embedding(int j) const {
    std::vector<double> values;
    uint64_t count;
    check(api.child_count(token, arg[j], &count));
    need(count && count <= 16384, "E_MILVUS_LIMIT",
         "expected 1..16384 vector components");
    values.reserve(count);
    for (uint64_t k = 0; k < count; k++) {
      Ref item;
      check(api.child(token, arg[j], k, &item));
      values.push_back(real(item));
      check(api.release(token, item));
    }
    return values;
  }
  Ref milvus_upsert() const {
    auto row = http::Json{{"id", i(1)}, {"vector", embedding(2)}};
    auto data =
        http::vector_request("upsert",
                             {{"collectionName", text(0)},
                              {"data", http::Json::array({std::move(row)})}},
                             i(3));
    need(data.is_object() && data.value("upsertCount", 0) == 1,
         "E_MILVUS_REPLY", "upsert not confirmed");
    return boolean(true);
  }
  Ref milvus_search() const {
    auto hits = http::search(text(0), embedding(1), i(2), i(3));
    auto size = hits.ids.size() * (sizeof(int64_t) + sizeof(double));
    return own(std::move(hits), size);
  }
  Ref hit_ids() const { return numbers(get<http::Hits>(0).ids); }
  Ref hit_distances() const {
    std::vector<Ref> values;
    for (auto value : get<http::Hits>(0).distances) {
      Ref ref;
      check(api.make_f64(token, value, &ref));
      values.push_back(ref);
    }
    Ref r;
    check(api.make_list(token, values.data(), values.size(), &r));
    return r;
  }
  Ref status() const { return integer(get<Payload>(0).status); }
  Ref response_header() const {
    auto &fields = get<Payload>(0).headers;
    auto entry = fields.find(http::lower(text(1)));
    need(entry != fields.end(), "E_HTTP_HEADER", "header missing");
    return string_ref(entry->second);
  }
  Ref http_request() const {
    return payload(
        http::request("HTTP", text(0), text(1), body(2), -1, -1, i(3), i(4)));
  }
  Ref s3_put_tensor() const {
    auto &x = t(1);
    host_dense(x);
    return payload(http::request("S3", "PUT", text(0), {x.data(), x.size()}, -1,
                                 -1, 65536, i(2)));
  }
  Ref s3() const {
    return payload(
        http::request("S3", text(0), text(1), body(2), i(3), i(4), i(5), i(6)));
  }
  Ref milvus() const {
    return payload(
        http::request("MILVUS", "POST", text(0), body(1), -1, -1, i(2), i(3)));
  }
#endif
  Ref assign() const { return tensor(assignment(t(), real(arg[1]))); }
  Ref zeros() const { return tensor(Tensor::cpu(ints(0), nx::dtype(text(1)))); }
  Ref view_bytes() const {
    auto dims = ints(1);
    auto type = nx::dtype(text(2));
    uint64_t n;
    check(api.byte_size(token, arg[0], &n));
    need(n == bytes(dims, type), "E_TENSOR_SIZE",
         "byte length differs from tensor size");
    Tensor x = Tensor::layout(dims, type);
    nex_ffi_bytes_pin_v1 pin{};
    check(api.pin_bytes(token, arg[0], 0, n, &pin));
    std::shared_ptr<void> owner(pin.owner, pin.release);
    need(reinterpret_cast<uintptr_t>(pin.data) % (type.bits / 8) == 0,
         "E_TENSOR_LAYOUT",
         "unaligned view; use from_bytes for an explicit copy");
    x.storage->ptr =
        std::shared_ptr<void>(owner, const_cast<uint8_t *>(pin.data));
    return tensor(std::move(x));
  }
  Ref as_bytes() const {
    const auto &x = t();
    host_dense(x);
    nex_ffi_type type;
    check(api.argument_type(token, 0, &type));
    Ref r;
    check(api.resource_bytes(token, arg[0], type, x.data(), x.size(), &r));
    return r;
  }
  Ref from_bytes() const {
    auto [p, n] = view(0);
    auto shape = ints(1);
    auto type = nx::dtype(text(2));
    need(bytes(shape, type) == n, "E_TENSOR_SIZE", "wrong input byte length");
    return tensor(Tensor::cpu(shape, type, p));
  }
  Ref read() const {
    auto &v = t();
    host_dense(v);
    auto off = i(1), n = i(2);
    need(off >= 0 && n >= 0 && n <= 1048576 && uint64_t(off) <= v.size() &&
             uint64_t(n) <= v.size() - off,
         "E_TENSOR_RANGE", "read at most 1 MiB within the tensor");
    Ref r;
    check(api.make_bytes(token, v.data() + off, n, &r));
    stats.host += n;
    return r;
  }
  Ref narrow() const { return tensor(t().slice(i(1), i(2), i(3), i(4))); }
  Ref shape() const { return numbers(t().shape); }
  Ref strides() const { return numbers(t().steps); }
  Ref dtype() const { return string_ref(name(t().type)); }
  Ref device() const { return string_ref(device_name(t())); }
  Ref ready() const { return boolean(t().ready()); }
  Ref wait() const {
    t().wait();
    return boolean(true);
  }
  Ref alias() const { return tensor(t()); }
  Ref telemetry() const {
    return numbers({int64_t(stats.queued), int64_t(stats.running),
                    int64_t(stats.peak), int64_t(stats.rejected),
                    int64_t(stats.cancelled), int64_t(stats.timeouts),
                    int64_t(stats.queue_ns), int64_t(stats.cpu_calls),
                    int64_t(stats.cpu_ns), int64_t(stats.gpu_calls),
                    int64_t(stats.gpu_ns), int64_t(stats.npu_calls),
                    int64_t(stats.npu_ns), int64_t(stats.device_live),
                    int64_t(stats.device_peak), int64_t(stats.cached),
                    int64_t(stats.reused), int64_t(stats.frames),
                    int64_t(stats.d2d)});
  }
  Ref metrics() const {
    return numbers({int64_t(stats.live), int64_t(stats.high),
                    int64_t(stats.allocations), int64_t(stats.host),
                    int64_t(stats.h2d), int64_t(stats.d2h),
                    int64_t(stats.calls), int64_t(stats.waits)});
  }
#ifdef NX_CUDA
#ifdef NX_NVJPEG
  Ref nvjpeg_encode() const {
    return tensor(gpu::jpeg_encode(t(), i(1), i(2)));
  }
  Ref nvjpeg_decode() const { return tensor(gpu::jpeg_decode(t(), i(1))); }
#endif
  Ref trim_gpu() const { return integer(gpu::pool().trim()); }
  Ref upload() const { return tensor(gpu::upload(t(), i(1), i(2))); }
  Ref download() const { return tensor(gpu::download(t(), i(1))); }
#ifndef NX_CUDA_VIDEO_ONLY
  Ref gemm() const { return tensor(gpu::gemm(t(), t(1), i(2))); }
  Ref relu() const { return tensor(gpu::relu(t(), i(1))); }
#endif
#endif
#ifdef NX_ORT
  Ref sha256() const {
    auto &v = t();
    host_dense(v);
    return string_ref(digest(v.data(), v.size()));
  }
  using Session = std::shared_ptr<Onnx>;
  Ref open_onnx() const {
    return own(std::make_shared<Onnx>(text(0), text(1), i(2), i(3)));
  }
  using Pending = std::shared_ptr<Job>;
  Ref infer_async() const {
    Outputs inputs;
    for (auto item : children(1))
      inputs.push_back(get<Tensor>(1, item));
    auto job = std::make_shared<Job>(get<Session>(0), inputs);
    uint64_t n = 0;
    for (auto &v : job->bound.outputs)
      n = add(n, v.size());
    return own(job, n);
  }
  Ref completed() const { return boolean(get<Pending>(0)->ready()); }
  Ref cancel() const { return boolean(get<Pending>(0)->cancel()); }
  Ref collect() const {
    auto out = get<Pending>(0)->collect(i(1));
    uint64_t n = 0;
    for (auto &v : out)
      n = add(n, v.size());
    return own(std::move(out), n);
  }
  Ref infer() const {
    Outputs inputs;
    for (auto item : children(1))
      inputs.push_back(get<Tensor>(1, item));
    auto out = get<Session>(0)->run(inputs);
    uint64_t size = 0;
    for (auto &v : out)
      size = add(size, v.size());
    return own(std::move(out), size);
  }
  using Plan = std::shared_ptr<Prepared>;
  Ref prepare() const { return prepare_for({}); }
  Ref prepare_shaped() const {
    std::vector<Shape> shapes;
    for (auto list : children(2)) {
      uint64_t rank;
      check(api.child_count(token, list, &rank));
      need(rank && rank <= 8, "E_TENSOR_SHAPE", "expected rank 1..8");
      Shape shape;
      for (uint64_t axis = 0; axis < rank; ++axis) {
        Ref dim;
        check(api.child(token, list, axis, &dim));
        shape.push_back(number(dim));
      }
      volume(shape);
      shapes.push_back(std::move(shape));
    }
    return prepare_for(std::move(shapes));
  }
  Ref prepare_for(std::vector<Shape> shapes) const {
    Outputs inputs;
    for (auto item : children(1))
      inputs.push_back(get<Tensor>(1, item));
    auto plan =
        std::make_shared<Prepared>(get<Session>(0), inputs, std::move(shapes));
    uint64_t charge = 0;
    for (auto &v : plan->bound.outputs)
      charge = add(charge, v.size());
    return own(plan, charge);
  }
  Ref execute_with() const {
    Outputs inputs;
    for (auto item : children(1))
      inputs.push_back(get<Tensor>(1, item));
    get<Plan>(0)->run_with(inputs);
    return boolean(true);
  }
  Ref engine_ns() const { return integer(get<Plan>(0)->engine_ns()); }
  Ref execute() const {
    get<Plan>(0)->run();
    return boolean(true);
  }
  Ref snapshot() const { return tensor(get<Plan>(0)->snapshot(i(1))); }
#endif
#if defined(NX_ORT) || defined(NX_TORCH)
  using Outputs = std::vector<Tensor>;
  Ref output() const {
    auto &values = get<Outputs>(0);
    need(uint64_t(i(1)) < values.size(), "E_TENSOR_PORT",
         "output index out of range");
    return tensor(values[i(1)]);
  }
  Ref output_count() const { return integer(get<Outputs>(0).size()); }
#endif
#ifdef NX_ORT
  Ref backend() const { return string_ref(get<Session>(0)->backend_name); }
  Ref port_count() const {
    auto &s = *get<Session>(0);
    return integer(b(1) ? s.in.size() : s.out.size());
  }
  Ref port_shape() const {
    auto &s = *get<Session>(0);
    auto &ports = b(1) ? s.in : s.out;
    auto index = i(2);
    need(uint64_t(index) < ports.size(), "E_TENSOR_PORT",
         "port index out of range");
    return numbers(ports[index].shape);
  }
  Ref port_dtype() const {
    auto &s = *get<Session>(0);
    auto &ports = b(1) ? s.in : s.out;
    auto index = i(2);
    need(uint64_t(index) < ports.size(), "E_TENSOR_PORT",
         "port index out of range");
    return string_ref(name(ports[index].type));
  }
  Ref port_name() const {
    return string_ref(get<Session>(0)->port(b(1), i(2)));
  }
#endif
#ifdef NX_OPENCV
  Ref decode_payload() const {
    auto &data = *get<Payload>(0).data;
    return tensor(vision::decode(data.data(), data.size()));
  }
  Ref decode() const {
    auto [p, n] = view(0);
    return tensor(vision::decode(p, n));
  }
  Ref jpeg() const { return tensor(vision::jpeg(t(), i(1))); }
  Ref color() const { return tensor(vision::color(t(), text(1))); }
  Ref resize() const {
    return tensor(vision::resize(t(), i(1), i(2), text(3)));
  }
  Ref pad() const { return tensor(vision::pad(t(), ints(1), ints(2))); }
  Ref normalize() const {
    return tensor(vision::normalize(t(), text(1), floats(2), floats(3)));
  }
  Ref warp() const { return tensor(vision::warp(t(), floats(1), i(2), i(3))); }
  Ref laplacian() const { return tensor(vision::laplacian(t())); }
  Ref histogram() const { return tensor(vision::histogram(t(), i(1), i(2))); }
  Ref statistics() const { return tensor(vision::statistics(t())); }
  Ref blend() const { return tensor(vision::blend(t(), t(1), real(arg[2]))); }
  Ref rectangle() const {
    return tensor(vision::rectangle(t(), ints(1), ints(2)));
  }
  Ref matmul() const { return tensor(vision::matmul(t(), t(1))); }
  Ref svd() const { return tensor(vision::svd(t(), text(1))); }
#endif
#ifdef NX_FFMPEG
  using Video = std::shared_ptr<Decoder>;
  Ref video(Video d) const {
    auto charge = d->length;
    return own(std::move(d), charge);
  }
  using Cache = std::shared_ptr<VideoPool>;
  using JobHandle = std::shared_ptr<VideoJob>;
  Shape offsets() const {
    Shape list;
    for (auto ref : children(1, 256))
      list.push_back(number(ref));
    return list;
  }
  Ref batch(VideoBatch out) const {
    auto size = out.retained;
    return own(std::move(out), size);
  }
  Ref open_video_backend() const {
    return video(std::make_shared<Decoder>(text(0), i(1), false, text(2)));
  }
  Ref open_tensor_backend() const {
    return video(std::make_shared<Decoder>(t(), i(1), i(2), false, text(3)));
  }
  Ref open_rtsp_backend() const {
    return video(
        std::make_shared<Decoder>(text(0), i(1), i(2), false, text(3)));
  }
  Ref seek_us() const { return integer(get<Video>(0)->seek_us(i(1))); }
  Ref frames_at() const {
    auto list = offsets();
    return batch(get<Video>(0)->batch(list, list.size(), 0));
  }
  Ref frames_at_jpeg() const {
    auto list = offsets();
    auto q = i(2);
    need(q >= 1 && q <= 31, "E_VIDEO_QUALITY", "JPEG qscale must be in 1..31");
    return batch(get<Video>(0)->batch(list, list.size(), q));
  }
  Ref decode_batch() const { return batch(get<Video>(0)->batch({}, i(1), 0)); }
  Ref video_batch_size() const {
    return integer(get<VideoBatch>(0).images.size());
  }
  Ref video_batch_pts() const { return numbers(get<VideoBatch>(0).timestamps); }
  Ref video_batch_frame() const { return tensor(get<VideoBatch>(0).at(i(1))); }
  Ref video_batch_hashes() const {
    std::vector<Ref> refs;
    for (auto &image : get<VideoBatch>(0).images) {
      poll();
      host_dense(image);
      refs.push_back(string_ref(digest(image.data(), image.size())));
    }
    Ref r;
    check(api.make_list(token, refs.data(), refs.size(), &r));
    return r;
  }
  Ref jpeg_frame() const {
    AVFrame f{};
    VideoEncoder::bgr(t(), f);
    return tensor(VideoEncoder().jpeg(&f, i(1)));
  }
  Ref video_stats() const { return numbers(get<Video>(0)->counters()); }
  Ref video_cache() const {
    return own(std::make_shared<VideoPool>(i(0), i(1)));
  }
  Ref open_cached_video() const {
    auto key = text(1), device = text(3);
    auto ms = i(2);
    return video(get<Cache>(0)->take("file:" + device + ":" + key, ms, 0, [&] {
      return std::make_shared<Decoder>(key, ms, false, device);
    }));
  }
  Ref open_cached_tensor() const {
    const auto &encoded = t(1);
    host_dense(encoded);
    need(name(encoded.type) == "u8" && encoded.shape.size() == 1,
         "E_VIDEO_INPUT", "expected encoded bytes");
    auto index = i(2), ms = i(3);
    auto device = text(4);
    auto key = "memory:" + device + ":" + std::to_string(index) + ":" +
               digest(encoded.data(), encoded.size());
    return video(get<Cache>(0)->take(key, ms, encoded.storage->capacity, [&] {
      return std::make_shared<Decoder>(encoded, index, ms, false, device);
    }));
  }
  Ref video_cache_stats() const { return numbers(get<Cache>(0)->info()); }
  Ref trim_video_cache() const { return integer(get<Cache>(0)->trim()); }
  Ref frames_at_async() const {
    auto list = offsets();
    auto size = list.size();
    return own(
        video_executor().submit(get<Video>(0), std::move(list), size, i(2)));
  }
  Ref decode_batch_async() const {
    return own(video_executor().submit(get<Video>(0), {}, i(1), 0));
  }
  Ref video_ready() const { return boolean(get<JobHandle>(0)->ready()); }
  Ref video_collect() const { return batch(get<JobHandle>(0)->collect(i(1))); }
  Ref video_cancel_job() const {
    auto &job = get<JobHandle>(0);
    auto changed = job->cancel();
    if (changed)
      ++stats.cancelled;
    return boolean(changed);
  }
  Ref encode_video() const {
    return tensor(
        VideoEncoder().movie(get<VideoBatch>(0), text(1), i(2), i(3)));
  }
  Ref open_rtsp() const {
    return video(std::make_shared<Decoder>(text(0), i(1), i(2), b(3)));
  }
  Ref open_video_tensor() const {
    return video(std::make_shared<Decoder>(t(), i(1), i(2), b(3)));
  }
  Ref video_timing() const { return numbers(get<Video>(0)->last_timing()); }
  Ref cancel_video() const {
    return boolean(!get<Video>(0)->cancelled.exchange(true));
  }
  Ref rewind_video() const {
    get<Video>(0)->rewind();
    return boolean(true);
  }
  Ref open_nvdec() const {
    return video(std::make_shared<Decoder>(text(0), i(1), true));
  }
  Ref open_video() const {
    return video(std::make_shared<Decoder>(text(0), i(1)));
  }
#ifdef NX_NVDEC
  Ref next_cuda_rgb() const {
    auto h = i(1), w = i(2), slot = i(3);
    need(slot >= 0 && slot < 8, "E_TENSOR_STREAM", "stream index outside 0..7");
    bytes({1, 3, h, w}, nx::dtype("f32"));
    return tensor(get<Video>(0)->next(h, w, slot));
  }
#endif
  Ref next_frame() const { return tensor(get<Video>(0)->next()); }
  Ref pts_us() const { return integer(get<Video>(0)->pts.load()); }
#endif
#ifdef NX_TORCH
  using Torch = std::shared_ptr<TorchModel>;
  Ref open_torch() const {
    return own(std::make_shared<TorchModel>(text(0), i(1)));
  }
  Ref forward() const {
    auto result = get<Torch>(0)->forward({t(1)});
    need(result.size() == 1, "E_TENSOR_PORT",
         "use forward_many for multiple outputs");
    return tensor(std::move(result[0]));
  }
  Ref forward_many() const {
    Outputs inputs;
    for (auto item : children(1))
      inputs.push_back(get<Tensor>(1, item));
    auto result = get<Torch>(0)->forward(inputs);
    uint64_t bytes = 0;
    for (auto &v : result)
      bytes = add(bytes, v.size());
    return own(std::move(result), bytes);
  }
#endif
#ifdef NX_WEIGHTS
  Ref load_weight() const { return tensor(loadWeight(text(0), text(1))); }
#endif
#ifdef NX_RKNN
  using Rockchip = std::shared_ptr<Rknn>;
  Ref open_rknn() const { return own(std::make_shared<Rknn>(text(0))); }
  Ref npu_input() const { return tensor(get<Rockchip>(0)->upload(t(1))); }
  Ref predict() const { return tensor(get<Rockchip>(0)->predict(t(1))); }
#endif
};

template <auto Op, size_t Arity>
nex_ffi_status invoke(const nex_ffi_api_v1 *api, nex_ffi_call token,
                      const Ref *args, uint64_t n, Ref *out, void *) noexcept {
  if (!api || !out || n != Arity || (n && !args))
    return NEX_FFI_ARGUMENT;
  auto fail = [&](std::string_view code, std::string_view message) {
    return api->make_failure(token, (const uint8_t *)code.data(), code.size(),
                             (const uint8_t *)message.data(), message.size(),
                             out);
  };
  try {
    configure();
    Call c{*api, token, args};
    c.poll();
    auto value = (c.*Op)();
    c.poll();
    return api->make_success(token, value, out);
  } catch (const Host &h) {
    return h.status;
  } catch (const Error &e) {
    return fail(e.code, e.what());
  } catch (const std::bad_alloc &) {
    return fail("E_TENSOR_MEMORY", "allocation failed");
  } catch (...) {
    return fail("E_TENSOR_NATIVE", "native library call failed");
  }
}
// Generic host fast path for a single resource -> result<bool>. The host
// still validates ownership, exact type and scope before handing out a lease.
#ifdef NX_ORT
int32_t run_prepared(void *value, nex_ffi_action_error_v1 *error) noexcept {
  try {
    (*static_cast<Call::Plan *>(value))->run();
    return 1;
  } catch (const Error &e) {
    std::snprintf(error->code, sizeof error->code, "%s", e.code);
    std::snprintf(error->message, sizeof error->message, "%s", e.what());
  } catch (const std::bad_alloc &) {
    std::snprintf(error->code, sizeof error->code, "E_TENSOR_MEMORY");
    std::snprintf(error->message, sizeof error->message, "allocation failed");
  } catch (...) {
    std::snprintf(error->code, sizeof error->code, "E_TENSOR_NATIVE");
    std::snprintf(error->message, sizeof error->message,
                  "native library call failed");
  }
  return -1;
}
#endif
constexpr nex_ffi_action_fn_v1 action(std::string_view name) {
#ifdef NX_ORT
  if (name == "execute")
    return run_prepared;
#endif
  return nullptr;
}
#define ENTRY(symbol, arity, digest)                                           \
  {{sizeof(nex_ffi_action_v1), 0, #symbol, digest,                             \
    invoke<&Call::symbol, arity>, nullptr},                                    \
   NEX_FFI_ACTION_TAG,                                                         \
   action(#symbol)},
constexpr nex_ffi_action_v1 exports[] = {
#include "exports.inc"
};
constexpr nex_ffi_module_v1 module{
    NEX_FFI_MODULE_ABI_V1, sizeof(nex_ffi_module_v1), std::size(exports),
    sizeof(nex_ffi_action_v1), &exports[0].base};
} // namespace nx
extern "C" NEX_FFI_MODULE_EXPORT const nex_ffi_module_v1 *
nex_ffi_module_entry(uint32_t abi, uint32_t size) {
  return abi == NEX_FFI_ABI_V1 && size >= NEX_FFI_V1_PINNED_BYTES_SIZE
             ? &nx::module
             : nullptr;
}
