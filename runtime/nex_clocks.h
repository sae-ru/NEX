#pragma once
#include <chrono>
#include <cstdint>

namespace nexrt {
inline int64_t utcMilliseconds() {
  return std::chrono::floor<std::chrono::milliseconds>(
      std::chrono::system_clock::now().time_since_epoch()).count();
}

inline int64_t monotonicNanoseconds() {
  static const auto origin = std::chrono::steady_clock::now();
  return std::chrono::duration_cast<std::chrono::nanoseconds>(
      std::chrono::steady_clock::now() - origin).count();
}
}
