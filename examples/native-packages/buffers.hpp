#pragma once
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <vector>

namespace nexkit {
using Buffer = std::vector<uint8_t>;

// The default NEX FFI copy budget is 1 MiB per call.
inline constexpr size_t limit = 1024 * 1024;

inline void check(bool condition) {
  if (!condition) throw std::invalid_argument("invalid input");
}

inline size_t bounded(size_t bytes) {
  if (bytes > limit) throw std::length_error("NEX copy budget exceeded");
  return bytes;
}

inline size_t image_size(int width, int height, int channels) {
  check(width > 0 && height > 0);
  return bounded(size_t(width) * size_t(height) * size_t(channels));
}
} // namespace nexkit
