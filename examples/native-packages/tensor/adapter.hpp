#pragma once
#include "../buffers.hpp"
#include <bit>

namespace nexkit {
// One packed RGB image to three normalized f32 planes in NEX Tensor.data order.
inline Buffer rgb_to_nchw(const uint8_t* data, size_t count, int width, int height) {
  check(count == image_size(width, height, 3));
  Buffer out(bounded(count * 4));
  for (size_t plane = 0; plane < 3; ++plane) {
    for (size_t i = 0; i < count / 3; ++i) {
      uint32_t bits = std::bit_cast<uint32_t>(float(data[i * 3 + plane]) / 255.0f);
      size_t offset = (plane * (count / 3) + i) * 4;
      for (int b = 0; b < 4; ++b) out[offset + b] = uint8_t(bits >> (8 * b));
    }
  }
  return out;
}
} // namespace nexkit
