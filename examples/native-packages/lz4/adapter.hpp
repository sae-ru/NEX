#pragma once
#include "../buffers.hpp"
#include <lz4.h>

namespace nexkit {
inline Buffer compress_block(const uint8_t* data, int count) {
  bounded(count);
  Buffer out(LZ4_compressBound(count));
  int length = LZ4_compress_default(reinterpret_cast<const char*>(data),
                                    reinterpret_cast<char*>(out.data()), count, int(out.size()));
  check(length > 0);
  out.resize(bounded(length));
  return out;
}

inline Buffer decompress_block(const uint8_t* data, int count, int expected) {
  check(expected >= 0);
  Buffer out(bounded(expected) + 1);
  int length = LZ4_decompress_safe(reinterpret_cast<const char*>(data),
                                   reinterpret_cast<char*>(out.data()), int(bounded(count)), expected);
  check(length == expected);
  out.resize(expected);
  return out;
}
} // namespace nexkit
