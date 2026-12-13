#pragma once
#include "../buffers.hpp"
#include <memory>
#include <webp/decode.h>
#include <webp/encode.h>

namespace nexkit {
inline Buffer encode_rgba(const uint8_t* data, size_t count, int width, int height) {
  check(count == image_size(width, height, 4));
  uint8_t* bytes = nullptr;
  size_t size = WebPEncodeLosslessRGBA(data, width, height, width * 4, &bytes);
  std::unique_ptr<uint8_t, decltype(&WebPFree)> owner(bytes, WebPFree);
  check(size && owner);
  return Buffer(bytes, bytes + bounded(size));
}

inline Buffer decode_rgba(const uint8_t* data, size_t count) {
  int width, height;
  check(WebPGetInfo(data, bounded(count), &width, &height));
  Buffer out(image_size(width, height, 4));
  check(WebPDecodeRGBAInto(data, count, out.data(), out.size(), width * 4) != nullptr);
  return out;
}
} // namespace nexkit
