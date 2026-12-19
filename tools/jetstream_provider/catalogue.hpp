#pragma once
#include "third_party/json.hpp"
#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace nex_js {
using Json = nlohmann::json;
struct Endpoint {
  std::string alias, url, ca, credentials;
  size_t pool;
};

inline void requireConfig(bool ok) {
  if (!ok)
    throw std::invalid_argument("invalid JetStream operator catalogue");
}
inline bool letter(char c) {
  return ('a' <= c && c <= 'z') || ('A' <= c && c <= 'Z');
}
inline bool digit(char c) { return '0' <= c && c <= '9'; }
inline bool service(const std::string &host) {
  return !host.empty() && host.size() <= 63 && letter(host.front()) &&
         host.back() != '-' &&
         std::all_of(host.begin(), host.end(),
                     [](char c) { return letter(c) || digit(c) || c == '-'; });
}
inline std::string filePath(const Json &row, const char *key) {
  if (!row.contains(key))
    return {};
  auto path = row.at(key).get<std::string>();
  requireConfig(path.find('\0') == std::string::npos &&
                std::filesystem::path(path).is_absolute() &&
                std::filesystem::is_regular_file(path));
  return path;
}
inline std::vector<Endpoint> parseCatalogue(const std::string &text) {
  requireConfig(text.size() <= 65536 && text.find('\0') == text.npos);
  std::vector<std::set<std::string>> keys;
  auto doc =
      Json::parse(text, [&](int depth, Json::parse_event_t event, Json &v) {
        requireConfig(depth <= 4);
        if (event == Json::parse_event_t::object_start)
          keys.emplace_back();
        if (event == Json::parse_event_t::object_end)
          keys.pop_back();
        if (event == Json::parse_event_t::key)
          requireConfig(keys.back().insert(v.get<std::string>()).second);
        return true;
      });
  requireConfig(doc.size() == 2 &&
                doc.at("schema") == "nex.jetstream-endpoints/1");
  const auto &rows = doc.at("endpoints");
  requireConfig(rows.is_object() && !rows.empty() && rows.size() <= 16);
  std::vector<Endpoint> result;
  for (const auto &[alias, row] : rows.items()) {
    requireConfig(!alias.empty() && alias.size() <= 64 &&
                  std::all_of(alias.begin(), alias.end(), [](char c) {
                    return letter(c) || digit(c) || c == '_' || c == '-' ||
                           c == '.';
                  }));
    requireConfig(row.is_object());
    for (const auto &[key, val] : row.items())
      requireConfig(key == "url" || key == "ca" || key == "credentials" ||
                    key == "transport" || key == "pool");
    const auto url = row.at("url").get<std::string>();
    requireConfig(url.size() <= 512 &&
                  (url.starts_with("nats://") || url.starts_with("tls://")));
    const auto tls = url.starts_with("tls://");
    const auto address = url.substr(tls ? 6 : 7);
    const auto colon = address.rfind(':');
    requireConfig(colon != address.npos && colon > 0);
    const auto host = address.substr(0, colon),
               port = address.substr(colon + 1);
    requireConfig(!port.empty() && port.size() <= 5 &&
                  std::all_of(port.begin(), port.end(), digit) &&
                  std::stoi(port) > 0 && std::stoi(port) <= 65535);
    const auto mode = row.value("transport", std::string{});
    if (tls) {
      requireConfig(mode.empty() && row.contains("ca"));
      const bool ip6 =
          host.starts_with('[') && host.ends_with(']') && host.size() > 2;
      for (char c : ip6 ? host.substr(1, host.size() - 2) : host)
        requireConfig(letter(c) || digit(c) || c == '-' || c == '.' ||
                      (ip6 && c == ':'));
    } else {
      requireConfig(!row.contains("ca") && !row.contains("credentials"));
      if (mode == "compose")
        requireConfig(service(host));
      else
        requireConfig(mode.empty() && (host == "127.0.0.1" || host == "[::1]"));
    }
    auto count = row.contains("pool") ? row.at("pool") : Json(2u);
    requireConfig(count.is_number_unsigned() && count >= 1 && count <= 8);
    result.push_back({alias, url, filePath(row, "ca"),
                      filePath(row, "credentials"), count.get<size_t>()});
  }
  return result;
}

inline std::vector<Endpoint> loadCatalogue() {
  const char *path = std::getenv("NEX_JETSTREAM_ENDPOINTS");
  requireConfig(path && std::filesystem::path(path).is_absolute() &&
                std::filesystem::is_regular_file(path));
  std::ifstream file(path, std::ios::binary);
  std::string buf(65537, '\0');
  file.read(buf.data(), buf.size());
  requireConfig(!file.bad() && file.gcount() > 0);
  buf.resize(file.gcount());
  return parseCatalogue(buf);
}
} // namespace nex_js
