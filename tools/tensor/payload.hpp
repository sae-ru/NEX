#pragma once
#include "tensor.hpp"
#include <map>
#include <optional>
namespace nx {
struct Payload {
  std::shared_ptr<std::vector<uint8_t>> data =
      std::make_shared<std::vector<uint8_t>>();
  std::map<string, string> headers;
  long status = 0;
};
inline string setting(const string &key, bool optional = false) {
  auto *value = std::getenv(("NEX_" + key).c_str());
  need(optional || (value && *value), "E_SERVICE_CONFIG", "set NEX_" + key);
  return value ? value : "";
}
inline int64_t numeric(const string &key, int64_t fallback, int64_t max) {
  auto text = setting(key, true);
  if (text.empty())
    return fallback;
  int64_t n = 0;
  auto end = text.data() + text.size();
  auto parsed = std::from_chars(text.data(), end, n);
  need(parsed.ec == std::errc{} && parsed.ptr == end && n >= 0 && n <= max,
       "E_SERVICE_CONFIG", "invalid NEX_" + key);
  return n;
}
} // namespace nx
#ifdef NX_VALKEY
#include "valkey.hpp"
#endif
#ifdef NX_HTTP
#include "http.hpp"
#endif
