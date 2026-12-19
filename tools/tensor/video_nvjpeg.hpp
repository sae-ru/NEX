#pragma once
#include "cuda.hpp"
#include <nvjpeg.h>

namespace nx::gpu {
inline void check_jpeg(nvjpegStatus_t status) {
  if (status != NVJPEG_STATUS_SUCCESS)
    throw Error("E_VIDEO_NVJPEG",
                "nvJPEG status " + std::to_string(int(status)));
}

// Keep state with its CUDA stream. Aliasing shared_ptrs received by FFmpeg
// and the tensor provider must remain alive until the stream has completed.
struct Jpeg {
  nvjpegHandle_t handle = nullptr;
  nvjpegJpegState_t decoder = nullptr;
  nvjpegEncoderState_t encoder = nullptr;
  nvjpegEncoderParams_t params = nullptr;
  std::shared_ptr<Queue> q;
  explicit Jpeg(std::shared_ptr<Queue> stream) : q(std::move(stream)) {
    check_jpeg(nvjpegCreateSimple(&handle));
  }
  Jpeg(const Jpeg &) = delete;
  ~Jpeg() {
    int old = 0;
    cudaGetDevice(&old);
    cudaSetDevice(q->device);
    if (params)
      nvjpegEncoderParamsDestroy(params);
    if (encoder)
      nvjpegEncoderStateDestroy(encoder);
    if (decoder)
      nvjpegJpegStateDestroy(decoder);
    nvjpegDestroy(handle);
    cudaSetDevice(old);
  }
};
inline std::shared_ptr<Jpeg> jpeg_engine(int id, int64_t slot) {
  auto q = queue(id, slot);
  static std::mutex mutex;
  static std::map<std::pair<int, int64_t>, std::shared_ptr<Jpeg>> engines;
  std::lock_guard lock(mutex);
  auto &entry = engines[{id, slot}];
  if (!entry)
    entry = std::make_shared<Jpeg>(q);
  return entry;
}
inline Tensor jpeg_decode(const Tensor &compressed, int64_t slot) {
  host_dense(compressed);
  need(compressed.shape.size() == 1 && name(compressed.type) == "u8",
       "E_VIDEO_INPUT", "expected CPU JPEG bytes");
  Device guard(0);
  auto engine = jpeg_engine(0, slot);
  std::lock_guard lock(engine->q->submit);
  auto stream = engine->q->stream;
  if (!engine->decoder)
    check_jpeg(nvjpegJpegStateCreate(engine->handle, &engine->decoder));
  int channels = 0, w[NVJPEG_MAX_COMPONENT]{}, h[NVJPEG_MAX_COMPONENT]{};
  nvjpegChromaSubsampling_t chroma;
  check_jpeg(nvjpegGetImageInfo(engine->handle, compressed.data(),
                                compressed.size(), &channels, &chroma, w, h));
  auto output = allocate({h[0], w[0], 3}, dtype("u8"), 0);
  nvjpegImage_t image{};
  image.channel[0] = output.data();
  image.pitch[0] = size_t(w[0]) * 3;
  auto rc = nvjpegDecode(engine->handle, engine->decoder, compressed.data(),
                         compressed.size(), NVJPEG_OUTPUT_BGRI, &image, stream);
  check(cudaStreamSynchronize(stream));
  check_jpeg(rc);
  return output;
}
inline Tensor jpeg_encode(const Tensor &input, int64_t quality, int64_t slot) {
  need(quality >= 1 && quality <= 100, "E_VIDEO_QUALITY",
       "nvJPEG quality must be in 1..100");
  need(input.shape.size() == 3 && input.shape[2] == 3 &&
           name(input.type) == "u8",
       "E_VIDEO_INPUT", "expected a CUDA BGR image");
  int id = device(input);
  Device guard(id);
  input.wait();
  auto engine = jpeg_engine(id, slot);
  std::lock_guard lock(engine->q->submit);
  auto stream = engine->q->stream;
  if (!engine->encoder)
    check_jpeg(
        nvjpegEncoderStateCreate(engine->handle, &engine->encoder, stream));
  if (!engine->params)
    check_jpeg(
        nvjpegEncoderParamsCreate(engine->handle, &engine->params, stream));
  auto h = int(input.shape[0]), w = int(input.shape[1]);
  check_jpeg(nvjpegEncoderParamsSetSamplingFactors(engine->params,
                                                   NVJPEG_CSS_420, stream));
  check_jpeg(
      nvjpegEncoderParamsSetQuality(engine->params, int(quality), stream));
  nvjpegImage_t image{};
  image.channel[0] = input.data();
  image.pitch[0] = size_t(w) * 3;
  auto rc = nvjpegEncodeImage(engine->handle, engine->encoder, engine->params,
                              &image, NVJPEG_INPUT_BGRI, w, h, stream);
  check(cudaStreamSynchronize(stream));
  check_jpeg(rc);
  size_t n = 0;
  check_jpeg(nvjpegEncodeRetrieveBitstream(engine->handle, engine->encoder,
                                           nullptr, &n, stream));
  check(cudaStreamSynchronize(stream));
  need(n > 0 && n <= limits.io, "E_VIDEO_LIMIT", "invalid encoded JPEG size");
  auto output = Tensor::cpu({int64_t(n)}, dtype("u8"));
  rc = nvjpegEncodeRetrieveBitstream(engine->handle, engine->encoder,
                                     output.data(), &n, stream);
  check(cudaStreamSynchronize(stream));
  check_jpeg(rc);
  need(n == output.size(), "E_VIDEO_ENCODE", "incomplete JPEG output");
  return output;
}
} // namespace nx::gpu
