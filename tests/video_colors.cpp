// Exercise the full-range hardware frame conversion without a device. The
// software decoder is used only to construct an ordinary SDK video session.
#include "config.hpp"
#include "video.hpp"
#include <iostream>

int main() try {
  nx::configure();
  nx::Decoder video("sample.mp4", 5000);
  auto nv12 = std::unique_ptr<AVFrame, void (*)(AVFrame *)>(
      av_frame_alloc(), [](AVFrame *f) { av_frame_free(&f); });
  auto *input = nv12.get();
  if (!input)
    return 1;
  for (int width : {127, 128, 128, 65}) {
    av_frame_unref(input);
    input->width = width;
    input->height = 63;
    input->format = AV_PIX_FMT_NV12;
    input->color_range = AVCOL_RANGE_JPEG;
    if (av_frame_get_buffer(input, 32) < 0)
      return 2;
    for (int y = 0; y < input->height; ++y)
      for (int x = 0; x < width; ++x)
        input->data[0][input->linesize[0] * y + x] = uint8_t(x * 17 + y);
    for (int y = 0; y < 32; ++y)
      for (int x = 0; x < (width + 1) / 2; ++x) {
        input->data[1][input->linesize[1] * y + 2 * x] = uint8_t(x + y);
        input->data[1][input->linesize[1] * y + 2 * x + 1] =
            uint8_t(255 - x - y);
      }
    auto p = video.planar_420(input);
    if (p->format != AV_PIX_FMT_YUVJ420P || p->color_range != AVCOL_RANGE_JPEG)
      return 3;
    for (int y = 0; y < 63; ++y)
      for (int x = 0; x < width; ++x)
        if (p->data[0][p->linesize[0] * y + x] != uint8_t(x * 17 + y))
          return 4;
    for (int y = 0; y < 32; ++y)
      for (int x = 0; x < (width + 1) / 2; ++x) {
        if (p->data[1][p->linesize[1] * y + x] != uint8_t(x + y))
          return 5;
        if (p->data[2][p->linesize[2] * y + x] != uint8_t(255 - x - y))
          return 6;
      }
    input->color_range = AVCOL_RANGE_MPEG;
    auto limited = video.planar_420(input);
    if (limited->format != AV_PIX_FMT_YUV420P ||
        limited->color_range != AVCOL_RANGE_MPEG ||
        limited->data[1][limited->linesize[1] * 2 + 3] != 5 ||
        limited->data[2][limited->linesize[2] * 2 + 3] != 250 ||
        video.planar_420(limited) != limited)
      return 7;
  }
  std::cout << "NV12 layout and range OK\n";
} catch (const std::exception &e) {
  std::cerr << e.what() << "\n";
  return 8;
}
