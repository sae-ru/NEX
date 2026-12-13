#pragma once
#include "../buffers.hpp"
#include <zstd.h>

namespace nexkit {
inline Buffer compress(const uint8_t* data, size_t count, int level) {
  check(level >= 1 && level <= 9);
  Buffer out(ZSTD_compressBound(bounded(count)));
  auto written = ZSTD_compress(out.data(), out.size(), data, count, level);
  check(!ZSTD_isError(written));
  out.resize(bounded(written));
  return out;
}

inline Buffer decompress(const uint8_t* data, size_t count) {
  auto size = ZSTD_getFrameContentSize(data, bounded(count));
  check(size != ZSTD_CONTENTSIZE_ERROR && size != ZSTD_CONTENTSIZE_UNKNOWN);
  check(ZSTD_findFrameCompressedSize(data, count) == count);
  Buffer out(bounded(size));
  auto written = ZSTD_decompress(out.data(), out.size(), data, count);
  check(!ZSTD_isError(written) && written == size);
  return out;
}
} // namespace nexkit
