#pragma once
#include "tensor.hpp"
#include <climits>
extern "C" {
#include <libavcodec/avcodec.h>
#include <libswscale/swscale.h>
}

namespace nx {
struct VideoBatch {
  std::vector<Tensor> images;
  Shape timestamps;
  uint64_t retained = 0;
  bool encoded = false;
  void add_frame(const Tensor &t, int64_t us) {
    if (images.empty() || images.back().storage != t.storage)
      retained = add(retained, t.storage->capacity);
    images.push_back(t);
    timestamps.push_back(us);
  }
  const Tensor &at(int64_t index) const {
    need(index >= 0 && uint64_t(index) < images.size(), "E_VIDEO_INDEX",
         "frame outside batch");
    return images[index];
  }
};

inline void encode_check(int result) {
  if (result < 0)
    throw Error("E_VIDEO_ENCODE",
                "FFmpeg encoder error " + std::to_string(result));
}
struct VideoEncoder {
  AVCodecContext *context = nullptr;
  AVFrame *converted = nullptr;
  AVPacket *packet = nullptr;
  SwsContext *scaler = nullptr;
  int scalerInput = AV_PIX_FMT_NONE;
  int64_t sequence = 0;
  int quality = 0;
  VideoEncoder() = default;
  VideoEncoder(const VideoEncoder &) = delete;
  ~VideoEncoder() { reset(); }
  void reset() {
    avcodec_free_context(&context);
    av_frame_free(&converted);
    av_packet_free(&packet);
    sws_freeContext(scaler);
    scaler = nullptr;
    sequence = 0;
  }
  void open(int w, int h, int64_t q, const string &name = "mjpeg", int fps = 25,
            int64_t bitrate = 0) {
    if (context && context->width == w && context->height == h && quality == q)
      return;
    reset();
    quality = int(q);
    auto *codec = avcodec_find_encoder_by_name(name.c_str());
    need(codec, "E_VIDEO_CODEC",
         "encoder is not available in this FFmpeg build");
    context = avcodec_alloc_context3(codec);
    packet = av_packet_alloc();
    if (!context || !packet)
      throw std::bad_alloc();
    try {
      context->width = w;
      context->height = h;
      context->time_base = {1, fps};
      context->framerate = {fps, 1};
      context->thread_count = 1;
      if (q) {
        context->pix_fmt = AV_PIX_FMT_YUVJ420P;
        context->color_range = AVCOL_RANGE_JPEG;
        context->flags |= AV_CODEC_FLAG_QSCALE;
        context->global_quality = quality * FF_QP2LAMBDA;
      } else {
        context->pix_fmt = AV_PIX_FMT_NV12;
        context->bit_rate = bitrate;
        context->gop_size = fps;
        context->max_b_frames = 0;
      }
      encode_check(avcodec_open2(context, codec, nullptr));
    } catch (...) {
      reset();
      throw;
    }
  }
  AVFrame *convert(const AVFrame *src) {
    if (!converted) {
      converted = av_frame_alloc();
      if (!converted)
        throw std::bad_alloc();
      converted->format = context->pix_fmt;
      converted->width = context->width;
      converted->height = context->height;
      converted->color_range = context->color_range;
      encode_check(av_frame_get_buffer(converted, 32));
    }
    encode_check(av_frame_make_writable(converted));
    // The encoder resets on geometry or quality changes. Reuse the
    // context even when swscale normalizes its internal YUVJ format.
    if (!scaler || scalerInput != src->format) {
      scaler = sws_getCachedContext(scaler, src->width, src->height,
                                    AVPixelFormat(src->format), context->width,
                                    context->height, context->pix_fmt,
                                    SWS_BICUBIC, nullptr, nullptr, nullptr);
      need(scaler, "E_VIDEO_CONVERT", "encoder conversion unavailable");
      scalerInput = src->format;
    }
    need(sws_scale(scaler, src->data, src->linesize, 0, src->height,
                   converted->data, converted->linesize) == context->height,
         "E_VIDEO_CONVERT", "incomplete encoder input");
    return converted;
  }
  Tensor jpeg(const AVFrame *src, int64_t q) {
    need(q >= 1 && q <= 31, "E_VIDEO_QUALITY", "JPEG qscale must be in 1..31");
    open(src->width, src->height, q);
    // Retain the original planes when decoding full-range 4:2:0. Only
    // timestamps and encoder metadata are changed on our private header.
    auto *input = (src->format == AV_PIX_FMT_YUVJ420P ||
                   (src->format == AV_PIX_FMT_YUV420P &&
                    src->color_range == AVCOL_RANGE_JPEG))
                      ? src
                      : convert(src);
    AVFrame *f = av_frame_clone(input);
    if (!f)
      throw std::bad_alloc();
    f->format = context->pix_fmt;
    f->pts = sequence++;
    f->quality = context->global_quality;
    f->pict_type = AV_PICTURE_TYPE_NONE;
    int status = avcodec_send_frame(context, f);
    av_frame_free(&f);
    encode_check(status);
    av_packet_unref(packet);
    encode_check(avcodec_receive_packet(context, packet));
    auto result = Tensor::cpu({packet->size}, dtype("u8"), packet->data);
    av_packet_unref(packet);
    return result;
  }
  static void bgr(const Tensor &input, AVFrame &f) {
    host_dense(input);
    auto &s = input.shape;
    need(name(input.type) == "u8" && s.size() == 3 && s[2] == 3 &&
             s[1] <= INT_MAX / 3 && s[0] <= INT_MAX,
         "E_VIDEO_INPUT", "expected a dense BGR u8 image");
    f.format = AV_PIX_FMT_BGR24;
    f.height = int(s[0]);
    f.width = int(s[1]);
    f.data[0] = input.data();
    f.linesize[0] = 3 * f.width;
  }
  Tensor movie(const VideoBatch &batch, const string &codec, int64_t fps,
               int64_t bitrate) {
    need(!batch.encoded && !batch.images.empty(), "E_VIDEO_INPUT",
         "expected a decoded BGR batch");
    need(codec == "h264_nvenc" || codec == "hevc_nvenc", "E_VIDEO_CODEC",
         "choose h264_nvenc or hevc_nvenc");
    need(fps >= 1 && fps <= 240 && bitrate >= 1000 && bitrate <= 1000000000,
         "E_VIDEO_ARGUMENT", "invalid frame rate or bit rate");
    AVFrame src{};
    bgr(batch.at(0), src);
    need(!(src.width % 2 || src.height % 2), "E_VIDEO_INPUT",
         "NV12 needs even dimensions");
    open(src.width, src.height, 0, codec, int(fps), bitrate);
    std::vector<uint8_t> out;
    for (size_t i = 0; i <= batch.images.size(); ++i) {
      AVFrame *frame = nullptr;
      if (i < batch.images.size()) {
        AVFrame f{};
        bgr(batch.at(i), f);
        need(f.width == src.width && f.height == src.height, "E_VIDEO_INPUT",
             "video dimensions changed");
        frame = convert(&f);
        frame->pts = int64_t(i);
      }
      encode_check(avcodec_send_frame(context, frame));
      for (;;) {
        av_packet_unref(packet);
        int rc = avcodec_receive_packet(context, packet);
        if ((frame && rc == AVERROR(EAGAIN)) || (!frame && rc == AVERROR_EOF))
          break;
        encode_check(rc);
        need(add(out.size(), packet->size) <= limits.io, "E_VIDEO_LIMIT",
             "encoded video exceeds I/O limit");
        out.insert(out.end(), packet->data, packet->data + packet->size);
      }
    }
    need(!out.empty(), "E_VIDEO_ENCODE", "empty video");
    return Tensor::cpu({int64_t(out.size())}, dtype("u8"), out.data());
  }
};
} // namespace nx
