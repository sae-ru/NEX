#pragma once
#include "../buffers.hpp"
#include <curl/curl.h>
#include <memory>
#include <string>

namespace nexkit {
inline std::string url_escape(const uint8_t* data, int count) {
  if (count == 0) return {};
  bounded(count);
  std::unique_ptr<char, decltype(&curl_free)> result(
      curl_easy_escape(nullptr, reinterpret_cast<const char*>(data), count), curl_free);
  check(result != nullptr);
  std::string text(result.get());
  bounded(text.size());
  return text;
}

inline Buffer url_unescape(const uint8_t* data, int count) {
  if (count == 0) return {};
  bounded(count);
  int length = 0;
  std::unique_ptr<char, decltype(&curl_free)> result(
      curl_easy_unescape(nullptr, reinterpret_cast<const char*>(data), count, &length), curl_free);
  check(result && length >= 0 && length <= count);
  return Buffer(result.get(), result.get() + length);
}
} // namespace nexkit
