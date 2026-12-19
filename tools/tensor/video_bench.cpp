// Direct FFmpeg baseline, intentionally independent of the NEX adapter.
// Input is a seekable, full-range 4:2:0 clip with a single video track.
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <memory>
#include <openssl/sha.h>
#include <stdexcept>
#include <string>
#include <vector>
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libswscale/swscale.h>
}

namespace {
void require(bool value) {
  if (!value)
    throw std::runtime_error("invalid benchmark input or FFmpeg call");
}
struct Source {
  std::vector<uint8_t> data;
  int64_t pos = 0;
  static int read(void *p, uint8_t *dst, int n) {
    auto &s = *static_cast<Source *>(p);
    n = std::min<int64_t>(n, int64_t(s.data.size()) - s.pos);
    if (!n)
      return AVERROR_EOF;
    std::memcpy(dst, s.data.data() + s.pos, n);
    s.pos += n;
    return n;
  }
  static int64_t seek(void *p, int64_t delta, int how) {
    auto &s = *static_cast<Source *>(p);
    auto n = int64_t(s.data.size());
    how &= ~AVSEEK_FORCE;
    if (how == AVSEEK_SIZE)
      return n;
    int64_t base = how == SEEK_SET   ? 0
                   : how == SEEK_CUR ? s.pos
                   : how == SEEK_END ? n
                                     : -1;
    if (base < 0 || delta < -base || delta > n - base)
      return AVERROR(EINVAL);
    return s.pos = base + delta;
  }
};
struct Video {
  Source source;
  AVIOContext *io = nullptr;
  AVFormatContext *fmt = nullptr;
  AVCodecContext *dec = nullptr, *enc = nullptr;
  AVPacket *pkt = av_packet_alloc(), *jpeg = av_packet_alloc();
  AVFrame *frame = av_frame_alloc();
  SwsContext *sws = nullptr;
  int stream = -1;
  int64_t origin = 0, seq = 0;
  AVRational tb{};
  bool draining = false;
  ~Video() {
    av_packet_free(&pkt);
    av_packet_free(&jpeg);
    av_frame_free(&frame);
    avcodec_free_context(&dec);
    avcodec_free_context(&enc);
    avformat_close_input(&fmt);
    if (io)
      av_freep(&io->buffer);
    avio_context_free(&io);
    sws_freeContext(sws);
  }
  void open(const char *path, int threads) {
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    require(f.tellg() > 0);
    source.data.resize(size_t(f.tellg()));
    f.seekg(0);
    require(bool(f.read((char *)source.data.data(), source.data.size())));
    auto *buf = static_cast<uint8_t *>(av_malloc(32768));
    require(buf && pkt && frame && jpeg);
    io = avio_alloc_context(buf, 32768, 0, &source, Source::read, nullptr,
                            Source::seek);
    fmt = avformat_alloc_context();
    require(io && fmt);
    fmt->pb = io;
    fmt->flags |= AVFMT_FLAG_CUSTOM_IO;
    fmt->io_open = [](AVFormatContext *, AVIOContext **, const char *, int,
                      AVDictionary **) { return AVERROR(EACCES); };
    require(avformat_open_input(&fmt, nullptr, nullptr, nullptr) >= 0);
    require(avformat_find_stream_info(fmt, nullptr) >= 0);
    stream = av_find_best_stream(fmt, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
    require(stream >= 0);
    auto *s = fmt->streams[stream];
    tb = s->time_base;
    origin = s->start_time == AV_NOPTS_VALUE ? 0 : s->start_time;
    auto *codec = avcodec_find_decoder(s->codecpar->codec_id);
    require(codec);
    dec = avcodec_alloc_context3(codec);
    require(dec && avcodec_parameters_to_context(dec, s->codecpar) >= 0);
    dec->thread_count = threads;
    require(avcodec_open2(dec, codec, nullptr) >= 0);
  }
  void jump(int64_t us) {
    auto t = av_rescale_q_rnd(us, {1, 1000000}, tb, AV_ROUND_DOWN);
    require(av_seek_frame(fmt, stream, origin + t, AVSEEK_FLAG_BACKWARD) >= 0);
    avcodec_flush_buffers(dec);
    av_frame_unref(frame);
    av_packet_unref(pkt);
    draining = false;
  }
  void next() {
    for (;;) {
      int r = avcodec_receive_frame(dec, frame);
      if (!r)
        return;
      require(r == AVERROR(EAGAIN) && !draining);
      do {
        av_packet_unref(pkt);
        r = av_read_frame(fmt, pkt);
        if (r == AVERROR_EOF) {
          draining = true;
          break;
        }
        require(r >= 0);
      } while (pkt->stream_index != stream);
      require(avcodec_send_packet(dec, draining ? nullptr : pkt) >= 0);
    }
  }
  std::vector<uint8_t> encode() {
    require(frame->format == AV_PIX_FMT_YUVJ420P ||
            (frame->format == AV_PIX_FMT_YUV420P &&
             frame->color_range == AVCOL_RANGE_JPEG));
    if (!enc) {
      auto codec = avcodec_find_encoder(AV_CODEC_ID_MJPEG);
      require(codec);
      enc = avcodec_alloc_context3(codec);
      require(enc);
      enc->width = frame->width;
      enc->height = frame->height;
      enc->pix_fmt = AV_PIX_FMT_YUVJ420P;
      enc->color_range = AVCOL_RANGE_JPEG;
      enc->thread_count = 1;
      enc->time_base = {1, 25};
      enc->framerate = {25, 1};
      enc->flags |= AV_CODEC_FLAG_QSCALE;
      enc->global_quality = 3 * FF_QP2LAMBDA;
      require(avcodec_open2(enc, codec, nullptr) >= 0);
    }
    frame->pts = seq++;
    frame->pict_type = AV_PICTURE_TYPE_NONE;
    frame->quality = enc->global_quality;
    frame->format = enc->pix_fmt;
    require(avcodec_send_frame(enc, frame) >= 0);
    av_packet_unref(jpeg);
    require(avcodec_receive_packet(enc, jpeg) >= 0);
    return {jpeg->data, jpeg->data + jpeg->size};
  }
  std::vector<uint8_t> bgr() {
    auto w = frame->width, h = frame->height;
    sws = sws_getCachedContext(sws, w, h, AVPixelFormat(frame->format), w, h,
                               AV_PIX_FMT_BGR24, SWS_BILINEAR, nullptr, nullptr,
                               nullptr);
    require(sws);
    std::vector<uint8_t> out(size_t(w) * h * 3);
    uint8_t *planes[] = {out.data(), nullptr, nullptr, nullptr};
    int strides[] = {w * 3, 0, 0, 0};
    require(sws_scale(sws, frame->data, frame->linesize, 0, h, planes,
                      strides) == h);
    return out;
  }
};
} // namespace
int main(int argc, char **argv) try {
  require(argc >= 6);
  Video video;
  video.open(argv[1], std::stoi(argv[3]));
  av_log_set_level(AV_LOG_ERROR);
  const int repeat = std::stoi(argv[4]);
  bool jpeg = std::string(argv[2]) == "jpeg";
  std::vector<int64_t> times;
  for (int i = 5; i < argc; i++)
    times.push_back(std::stoll(argv[i]));
  for (int round = 0; round < repeat; ++round) {
    auto start = std::chrono::steady_clock::now();
    std::vector<std::vector<uint8_t>> frames;
    std::vector<int64_t> pts;
    video.jump(times.front());
    for (auto target : times) {
      int64_t t;
      do {
        video.next();
        require(video.frame->best_effort_timestamp != AV_NOPTS_VALUE);
        t = video.frame->best_effort_timestamp - video.origin;
      } while (av_compare_ts(t, video.tb, target, {1, 1000000}) < 0);
      pts.push_back(av_rescale_q(t, video.tb, {1, 1000000}));
      frames.push_back(jpeg ? video.encode() : video.bgr());
    }
    auto elapsed = std::chrono::steady_clock::now() - start;
    std::cout
        << std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed).count()
        << '\n';
    if (round + 1 == repeat) {
      for (auto p : pts)
        std::cout << p << '\n';
      for (const auto &v : frames) {
        uint8_t md[32];
        SHA256(v.data(), v.size(), md);
        for (auto x : md)
          std::printf("%02x", x);
        std::printf("\n");
      }
    }
  }
  return 0;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}
