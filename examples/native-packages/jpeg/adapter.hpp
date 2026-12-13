#pragma once
#include "../buffers.hpp"
#include <memory>
#include <turbojpeg.h>

namespace nexkit {
using Codec = std::unique_ptr<void, decltype(&tjDestroy)>;

inline Buffer encode_rgb(const uint8_t* data, size_t count, int width, int height, int quality) {
  check(count == image_size(width, height, 3) && quality >= 1 && quality <= 100);
  Codec codec(tjInitCompress(), tjDestroy);
  check(codec != nullptr);
  unsigned char* bytes = nullptr;
  unsigned long size = 0;
  int result = tjCompress2(codec.get(), data, width, 0, height, TJPF_RGB, &bytes, &size,
                           TJSAMP_444, quality, 0);
  std::unique_ptr<unsigned char, decltype(&tjFree)> owner(bytes, tjFree);
  check(result == 0 && bytes && size);
  return Buffer(bytes, bytes + bounded(size));
}

inline Buffer decode_rgb(const uint8_t* data, size_t count) {
  Codec codec(tjInitDecompress(), tjDestroy);
  int width, height, sampling, color;
  check(codec && tjDecompressHeader3(codec.get(), data, bounded(count), &width, &height,
                                    &sampling, &color) == 0);
  Buffer out(image_size(width, height, 3));
  check(tjDecompress2(codec.get(), data, count, out.data(), width, 0, height, TJPF_RGB, 0) == 0);
  return out;
}
} // namespace nexkit
