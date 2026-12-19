#pragma once
#include "artifact.hpp"
#include "payload.hpp"
#include "video_encode.hpp"
#include <chrono>
#include <climits>
#include <numeric>
#include <optional>
#include <thread>
#ifdef NX_NVDEC
#include "nvdec.hpp"
#endif
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/hwcontext.h>
#include <libswscale/swscale.h>
}
namespace nx {
struct Decoder {
  std::shared_ptr<const void> owner;
  const uint8_t *data = nullptr;
  int64_t length = 0;
  std::atomic<bool> cancelled{false}, scheduled{false};
  Shape timing;
  struct Options {
    AVDictionary *dict = nullptr;
    ~Options() { av_dict_free(&dict); }
    void set(const char *key, const char *value) {
      if (av_dict_set(&dict, key, value, 0) < 0)
        throw std::bad_alloc();
    }
  };
  int64_t cursor = 0, timeout;
  AVFormatContext *fmt = nullptr;
  AVIOContext *io = nullptr;
  AVCodecContext *codec = nullptr;
  AVPacket *packet = nullptr;
  AVFrame *frame = nullptr, *host = nullptr;
  SwsContext *sws = nullptr;
  int swsWidth = 0, swsHeight = 0, swsFormat = AV_PIX_FMT_NONE;
  std::atomic<int64_t> pts{AV_NOPTS_VALUE};
  int stream = -1;
  bool draining = false, pending = false, nvdec = false;
  AVPixelFormat hwPixel = AV_PIX_FMT_NONE;
  string backend;
  VideoEncoder encoder;
  AVFrame *planar = nullptr;
  int64_t seeks = 0, decoded = 0, batches = 0;
  const std::atomic<bool> *stop = nullptr;
  bool interrupted() const { return cancelled || (stop && stop->load()); }
  std::mutex mutex;
  using Clock = std::chrono::steady_clock;
  Clock::time_point deadline;
  static int interrupt(void *ctx) {
    auto &d = *static_cast<Decoder *>(ctx);
    return d.interrupted() || Clock::now() >= d.deadline;
  }
  static int read(void *ctx, uint8_t *dst, int count) {
    auto &d = *static_cast<Decoder *>(ctx);
    if (interrupt(ctx))
      return AVERROR_EXIT;
    int n = std::min<int64_t>(count, d.length - d.cursor);
    if (!n)
      return AVERROR_EOF;
    std::memcpy(dst, d.data + d.cursor, n);
    d.cursor += n;
    return n;
  }
  static int64_t seek(void *ctx, int64_t offset, int mode) {
    auto &d = *static_cast<Decoder *>(ctx);
    int64_t n = d.length;
    mode &= ~AVSEEK_FORCE;
    if (mode == AVSEEK_SIZE)
      return n;
    int64_t base = mode == SEEK_SET   ? 0
                   : mode == SEEK_CUR ? d.cursor
                   : mode == SEEK_END ? n
                                      : -1;
    if (base < 0 || offset < -base || offset > n - base)
      return AVERROR(EINVAL);
    d.cursor = base + offset;
    return d.cursor;
  }
  void check(int rc) const {
    if (interrupted())
      throw Error("E_VIDEO_CANCELLED", "video stopped");
    if (rc == AVERROR_EOF)
      throw Error("E_VIDEO_EOF", "end of stream");
    if (rc == AVERROR_EXIT || rc == AVERROR(ETIMEDOUT))
      throw Error("E_VIDEO_TIMEOUT", "decode deadline");
    if (rc < 0)
      throw Error("E_VIDEO_DECODE", "FFmpeg error " + std::to_string(rc));
  }
  void cleanup() {
    if (sws)
      sws_freeContext(sws);
    av_frame_free(&frame);
    av_frame_free(&host);
    av_frame_free(&planar);
    av_packet_free(&packet);
    avcodec_free_context(&codec);
    avformat_close_input(&fmt);
    if (io)
      av_freep(&io->buffer);
    avio_context_free(&io);
  }
  Decoder(const string &key, int64_t ms, bool gpu = false, string engine = {})
      : timeout(ms),
        backend(engine.empty() ? (gpu ? "nvdec" : "cpu") : std::move(engine)) {
    auto v = std::make_shared<std::vector<uint8_t>>(artifact(key));
    owner = v;
    data = v->data();
    length = v->size();
    initialize(-1);
  }
  Decoder(const Tensor &encoded, int64_t index, int64_t ms, bool gpu,
          string engine = {})
      : timeout(ms),
        backend(engine.empty() ? (gpu ? "nvdec" : "cpu") : std::move(engine)) {
    host_dense(encoded);
    need(name(encoded.type) == "u8" && encoded.shape.size() == 1,
         "E_VIDEO_INPUT", "expected encoded bytes");
    owner = encoded.storage;
    data = encoded.data();
    length = encoded.size();
    initialize(index);
  }
  Decoder(const string &alias, int64_t index, int64_t ms, bool gpu,
          string engine = {})
      : timeout(ms),
        backend(engine.empty() ? (gpu ? "nvdec" : "cpu") : std::move(engine)) {
    need(!alias.empty() && alias.size() <= 48 &&
             alias.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") ==
                 string::npos,
         "E_VIDEO_SOURCE", "expected a configured source alias");
    const char *url = std::getenv(("NEX_VIDEO_" + alias).c_str());
    need(url && string(url).starts_with("rtsp://"), "E_VIDEO_SOURCE",
         "set a private RTSP source for this alias");
    initialize(index, url);
  }
  void initialize(int64_t index, const char *source = nullptr) {
    need(index >= -1 && index <= INT_MAX, "E_VIDEO_STREAM",
         "invalid stream index");
    need(timeout >= 1 && timeout <= 300000, "E_VIDEO_TIMEOUT",
         "expected 1..300000 ms");
    deadline = Clock::now() + std::chrono::milliseconds(timeout);
    try {
      fmt = avformat_alloc_context();
      if (!fmt)
        throw std::bad_alloc();
      fmt->interrupt_callback = {interrupt, this};
      if (source) {
        Options opts;
        opts.set("rtsp_transport", "tcp");
        opts.set("protocol_whitelist", "rtsp,tcp");
        opts.set("timeout", std::to_string(timeout * 1000).c_str());
        auto *rtsp = av_find_input_format("rtsp");
        need(rtsp, "E_VIDEO_SOURCE", "RTSP unavailable");
        check(avformat_open_input(&fmt, source, rtsp, &opts.dict));
      } else {
        auto buf = (uint8_t *)av_malloc(32768);
        if (!buf)
          throw std::bad_alloc();
        io = avio_alloc_context(buf, 32768, 0, this, read, nullptr, seek);
        if (!io) {
          av_free(buf);
          throw std::bad_alloc();
        }
        fmt->pb = io;
        fmt->flags |= AVFMT_FLAG_CUSTOM_IO;
        fmt->io_open = [](AVFormatContext *, AVIOContext **, const char *, int,
                          AVDictionary **) { return AVERROR(EACCES); };
        check(avformat_open_input(&fmt, nullptr, nullptr, nullptr));
      }
      check(avformat_find_stream_info(fmt, nullptr));
      need(index == -1 || (index < fmt->nb_streams &&
                           fmt->streams[index]->codecpar->codec_type ==
                               AVMEDIA_TYPE_VIDEO),
           "E_VIDEO_STREAM", "stream is missing or not video");
      stream = av_find_best_stream(fmt, AVMEDIA_TYPE_VIDEO, int(index), -1,
                                   nullptr, 0);
      check(stream);
      auto par = fmt->streams[stream]->codecpar;
      volume({par->height, par->width, 3});
      nvdec = backend == "nvdec";
      auto decoder = avcodec_find_decoder(par->codec_id);
      auto deviceType = AV_HWDEVICE_TYPE_NONE;
      if (nvdec) {
        hwPixel = AV_PIX_FMT_CUDA;
      } else if (backend == "videotoolbox") {
        deviceType = AV_HWDEVICE_TYPE_VIDEOTOOLBOX;
        hwPixel = AV_PIX_FMT_VIDEOTOOLBOX;
      } else if (backend == "qsv" || backend == "rkmpp") {
        auto name = string(avcodec_get_name(par->codec_id)) + "_" + backend;
        decoder = avcodec_find_decoder_by_name(name.c_str());
        if (backend == "qsv") {
          deviceType = AV_HWDEVICE_TYPE_QSV;
          hwPixel = AV_PIX_FMT_QSV;
        } else
          hwPixel = AV_PIX_FMT_DRM_PRIME;
      } else
        need(backend == "cpu", "E_VIDEO_DEVICE", "unknown video backend");
      need(decoder, "E_VIDEO_CODEC", "decoder unavailable");
      codec = avcodec_alloc_context3(decoder);
      if (!codec)
        throw std::bad_alloc();
      check(avcodec_parameters_to_context(codec, par));
      codec->max_pixels = limits.elements / 3;
      if (deviceType != AV_HWDEVICE_TYPE_NONE) {
        need(av_hwdevice_ctx_create(&codec->hw_device_ctx, deviceType, nullptr,
                                    nullptr, 0) >= 0,
             "E_VIDEO_DEVICE", "requested hardware device unavailable");
      }
      if (backend == "cpu") {
        auto threads = numeric("VIDEO_THREADS", 1, 32);
        need(threads > 0, "E_VIDEO_ARGUMENT",
             "NEX_VIDEO_THREADS must be in 1..32");
        codec->thread_count = int(threads);
      }
      if (nvdec) {
        Options settings;
#ifdef NX_NVDEC
        // Reuse the CUDA runtime's context. FFmpeg's primary_ctx requests
        // its own scheduling flags, which conflict with an active TRT session.
        gpu::Device device(0);
        gpu::check(cudaSetDevice(0));
        gpu::check(cudaFree(nullptr));
        settings.set("current_ctx", "1");
#else
        settings.set("primary_ctx", "1");
#endif
        check(av_hwdevice_ctx_create(&codec->hw_device_ctx,
                                     AV_HWDEVICE_TYPE_CUDA, "0", settings.dict,
                                     0));
      }
      if (hwPixel != AV_PIX_FMT_NONE) {
        codec->opaque = this;
        codec->get_format = [](AVCodecContext *context,
                               const AVPixelFormat *f) {
          for (; *f != AV_PIX_FMT_NONE; f++)
            if (*f == static_cast<Decoder *>(context->opaque)->hwPixel)
              return *f;
          return AV_PIX_FMT_NONE;
        };
      }
      check(avcodec_open2(codec, decoder, nullptr));
      packet = av_packet_alloc();
      frame = av_frame_alloc();
      host = av_frame_alloc();
      if (!packet || !frame || !host)
        throw std::bad_alloc();
    } catch (...) {
      cleanup();
      throw;
    }
  }
  ~Decoder() { cleanup(); }
  Shape last_timing() {
    std::lock_guard lock(mutex);
    need(!timing.empty(), "E_VIDEO_FRAME", "read a frame first");
    return timing;
  }
  int64_t origin() const {
    auto start = fmt->streams[stream]->start_time;
    return start == AV_NOPTS_VALUE ? 0 : start;
  }
  void begin() {
    need(stop || !scheduled, "E_VIDEO_BUSY", "decoder has an outstanding job");
    deadline = Clock::now() + std::chrono::milliseconds(timeout);
    check(0);
  }
  void jump(int64_t us) {
    need(data, "E_VIDEO_SEEK", "live stream is not seekable");
    need(us >= 0, "E_VIDEO_SEEK", "negative offset");
    auto tb = fmt->streams[stream]->time_base;
    auto delta = av_rescale_q_rnd(us, {1, 1000000}, tb, AV_ROUND_DOWN);
    need(delta >= 0 && origin() <= INT64_MAX - delta, "E_VIDEO_SEEK",
         "offset out of range");
    check(av_seek_frame(fmt, stream, origin() + delta, AVSEEK_FLAG_BACKWARD));
    avcodec_flush_buffers(codec);
    av_packet_unref(packet);
    av_frame_unref(frame);
    av_frame_unref(host);
    pending = false;
    draining = false;
    timing.clear();
    pts = AV_NOPTS_VALUE;
    ++seeks;
  }
  void rewind() {
    std::lock_guard lock(mutex);
    begin();
    jump(0);
  }
  void receive() {
    if (pending) {
      pending = false;
      return;
    }
    while (true) {
      if (interrupt(this))
        check(AVERROR_EXIT);
      int rc = avcodec_receive_frame(codec, frame);
      if (rc == 0)
        break;
      if (rc != AVERROR(EAGAIN))
        check(rc);
      if (draining)
        check(AVERROR_EOF);
      do {
        av_packet_unref(packet);
        for (;;) {
          rc = av_read_frame(fmt, packet);
          if (rc != AVERROR(EAGAIN))
            break;
          if (interrupt(this))
            check(AVERROR_EXIT);
          std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        if (rc == AVERROR_EOF) {
          draining = true;
          break;
        }
        check(rc);
      } while (packet->stream_index != stream);
      check(avcodec_send_packet(codec, draining ? nullptr : packet));
    }
    auto time_base = fmt->streams[stream]->time_base;
    timing = {stream, frame->pts, frame->pkt_dts, time_base.num, time_base.den};
    pts = frame->best_effort_timestamp == AV_NOPTS_VALUE
              ? AV_NOPTS_VALUE
              : av_rescale_q(frame->best_effort_timestamp, time_base,
                             AVRational{1, 1000000});

    ++stats.frames;
    ++decoded;
    if (hwPixel != AV_PIX_FMT_NONE)
      need(frame->format == hwPixel, "E_VIDEO_DEVICE",
           "hardware decoder did not return a device frame");
  }
  int64_t relative_ticks() const {
    auto p = frame->best_effort_timestamp, base = origin();
    need(p != AV_NOPTS_VALUE && !(base > 0 && p < INT64_MIN + base) &&
             !(base < 0 && p > INT64_MAX + base),
         "E_VIDEO_PTS", "frame has no usable presentation timestamp");
    return p - base;
  }
  int64_t relative_us() const {
    return av_rescale_q(relative_ticks(), fmt->streams[stream]->time_base,
                        {1, 1000000});
  }
  void advance(int64_t us) {
    do {
      receive();
    } while (av_compare_ts(relative_ticks(), fmt->streams[stream]->time_base,
                           us, {1, 1000000}) < 0);
  }
  int64_t seek_us(int64_t us) {
    std::lock_guard lock(mutex);
    begin();
    jump(us);
    advance(us);
    pending = true; // the next sequential read must return this exact frame
    return relative_us();
  }
  AVFrame *host_frame() {
    if (hwPixel == AV_PIX_FMT_NONE)
      return frame;
    av_frame_unref(host);
    if (hwPixel == AV_PIX_FMT_DRM_PRIME)
      check(av_hwframe_map(host, frame, AV_HWFRAME_MAP_READ));
    else
      check(av_hwframe_transfer_data(host, frame, 0));
    check(av_frame_copy_props(host, frame));
    return host;
  }
  // Give swscale the same 4:2:0 input as the software decoder. Converting
  // NV12 directly can change chroma rounding and ignore full-range samples.
  AVFrame *planar_420(AVFrame *src) {
    if (src->format != AV_PIX_FMT_NV12)
      return src;
    const auto format = src->color_range == AVCOL_RANGE_JPEG
                            ? AV_PIX_FMT_YUVJ420P
                            : AV_PIX_FMT_YUV420P;
    const int w = src->width, h = src->height;
    volume({h, w, 3});
    if (!planar || planar->width != w || planar->height != h ||
        planar->format != format || !planar->data[0]) {
      av_frame_free(&planar);
      planar = av_frame_alloc();
      if (!planar)
        throw std::bad_alloc();
      planar->format = format;
      planar->width = w;
      planar->height = h;
      check(av_frame_get_buffer(planar, 32));
    }
    check(av_frame_make_writable(planar));
    planar->color_range = src->color_range;
    planar->colorspace = src->colorspace;
    for (int y = 0; y < h; ++y)
      std::memcpy(planar->data[0] + int64_t(y) * planar->linesize[0],
                  src->data[0] + int64_t(y) * src->linesize[0], w);
    for (int y = 0; y < (h + 1) / 2; ++y) {
      const auto *uv = src->data[1] + int64_t(y) * src->linesize[1];
      auto *u = planar->data[1] + int64_t(y) * planar->linesize[1];
      auto *v = planar->data[2] + int64_t(y) * planar->linesize[2];
      for (int x = 0; x < (w + 1) / 2; ++x) {
        u[x] = uv[2 * x];
        v[x] = uv[2 * x + 1];
      }
    }
    return planar;
  }
  Tensor image(int64_t q) {
    auto *src = planar_420(host_frame());
    if (q)
      return encoder.jpeg(src, q);
    int w = src->width, h = src->height;
    auto out = Tensor::cpu({h, w, 3}, dtype("u8"));
    const auto format = src->format == AV_PIX_FMT_YUV420P &&
                                src->color_range == AVCOL_RANGE_JPEG
                            ? AV_PIX_FMT_YUVJ420P
                            : AVPixelFormat(src->format);
    if (!sws || swsWidth != w || swsHeight != h || swsFormat != format) {
      sws = sws_getCachedContext(sws, w, h, format, w, h, AV_PIX_FMT_BGR24,
                                 SWS_BILINEAR, nullptr, nullptr, nullptr);
      need(sws, "E_VIDEO_CONVERT", "cannot create BGR conversion");
      swsWidth = w;
      swsHeight = h;
      swsFormat = format;
    }
    uint8_t *planes[] = {out.data(), nullptr, nullptr, nullptr};
    int pitches[] = {3 * w, 0, 0, 0};
    need(sws_scale(sws, src->data, src->linesize, 0, h, planes, pitches) == h,
         "E_VIDEO_CONVERT", "incomplete conversion");

    return out;
  }
  Tensor next(int64_t height = 0, int64_t width = 0, int64_t slot = -1) {
    std::lock_guard lock(mutex);
    begin();
    receive();
#ifdef NX_NVDEC
    if (slot != -1) {
      need(nvdec, "E_VIDEO_DEVICE", "NVDEC required");
      return gpu::convert_frame(frame, height, width, slot);
    }
#endif
    return image(0);
  }
  static void validate_request(const Shape &offsets, int64_t maximum,
                               int64_t q) {
    need(q >= 0 && q <= 31, "E_VIDEO_QUALITY",
         "expected zero for BGR or JPEG qscale 1..31");
    need(maximum >= 1 && maximum <= 256 &&
             (offsets.empty() || int64_t(offsets.size()) == maximum),
         "E_VIDEO_LIMIT", "request 1..256 frames");
    for (auto us : offsets)
      need(us >= 0, "E_VIDEO_SEEK", "negative offset");
  }
  VideoBatch batch(const Shape &offsets, int64_t maximum, int64_t q,
                   const std::atomic<bool> *cancel = nullptr) {
    validate_request(offsets, maximum, q);
    std::lock_guard lock(mutex);
    struct Reset {
      Decoder &d;
      ~Reset() { d.stop = nullptr; }
    } reset{*this};
    stop = cancel;
    begin();
    VideoBatch result;
    result.encoded = q != 0;
    if (offsets.empty()) {
      for (int64_t i = 0; i < maximum; i++) {
        check(0);
        try {
          receive();
        } catch (const Error &e) {
          if (!result.images.empty() && string(e.code) == "E_VIDEO_EOF")
            break;
          throw;
        }
        auto us = frame->best_effort_timestamp == AV_NOPTS_VALUE
                      ? AV_NOPTS_VALUE
                      : relative_us();
        result.add_frame(image(q), us);
      }
    } else {
      std::vector<size_t> order(offsets.size());
      std::iota(order.begin(), order.end(), 0);
      std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
        return offsets[a] < offsets[b];
      });
      result.images.resize(order.size());
      result.timestamps.resize(order.size());
      std::optional<Tensor> current;
      for (size_t index : order) {
        const auto target = offsets[index];
        check(0);
        if (!current)
          jump(target);
        if (!current ||
            av_compare_ts(relative_ticks(), fmt->streams[stream]->time_base,
                          target, {1, 1000000}) < 0) {
          advance(target);
          current = image(q);
          result.retained = add(result.retained, current->storage->capacity);
        }
        result.images[index] = *current;
        result.timestamps[index] = relative_us();
      }
    }
    if (interrupt(this))
      check(AVERROR_EXIT);
    ++batches;
    return result;
  }
  Shape counters() {
    std::lock_guard lock(mutex);
    return {seeks, decoded, batches};
  }
};
} // namespace nx
