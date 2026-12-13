#pragma once
#include "../buffers.hpp"
#include <Eigen/Core>
#include <bit>
#include <cblas.h>
#include <cstring>
#include <span>

namespace nexkit {
inline std::vector<float> floats(std::span<const uint8_t> data) {
  static_assert(std::endian::native == std::endian::little && sizeof(float) == 4);
  check(!data.empty() && bounded(data.size()) % 4 == 0);
  std::vector<float> out(data.size() / 4);
  std::memcpy(out.data(), data.data(), data.size());
  return out;
}

inline double eigen_norm(std::span<const uint8_t> data) {
  auto x = floats(data);
  return Eigen::Map<const Eigen::VectorXf>(x.data(), x.size()).stableNorm();
}

inline double openblas_dot(std::span<const uint8_t> left, std::span<const uint8_t> right) {
  check(left.size() == right.size());
  auto x = floats(left);
  auto y = floats(right);
#ifdef NEX_SCIPY_BLAS
  return scipy_cblas_sdot(int(x.size()), x.data(), 1, y.data(), 1);
#else
  return cblas_sdot(int(x.size()), x.data(), 1, y.data(), 1);
#endif
}
} // namespace nexkit
