#pragma once
#include "download.hpp"
#include "third_party/json.hpp"
#include <curl/curl.h>
#include <string_view>
namespace nx::http {
inline string lower(string key) {
  for (auto &c : key)
    if (c >= 'A' && c <= 'Z')
      c += 32;
  return key;
}
struct Transfer {
  Payload out;
  size_t max, header_left = 65536;
  bool limited = false;
  Download *download = nullptr;
  CURL *handle = nullptr;
  size_t received = 0;
  std::exception_ptr writer_error;
  static int poll(void *ctx, curl_off_t, curl_off_t, curl_off_t,
                  curl_off_t) noexcept {
    return static_cast<Download *>(ctx)->stopped.load() ? 1 : 0;
  }
  static size_t write(char *p, size_t size, size_t count, void *ctx) noexcept {
    auto &t = *static_cast<Transfer *>(ctx);
    if (!size || count > (t.max - t.received) / size) {
      t.limited = true;
      return 0;
    }
    try {
      t.received += size * count;
      if (t.download) {
        long code = 0;
        if (curl_easy_getinfo(t.handle, CURLINFO_RESPONSE_CODE, &code) !=
                CURLE_OK ||
            code < 200 || code >= 300)
          throw Error("E_HTTP_STATUS", "stream request failed");
        if (!t.download->push(p, size * count))
          return 0;
      } else
        t.out.data->insert(t.out.data->end(), p, p + size * count);
      return size * count;
    } catch (...) {
      t.writer_error = std::current_exception();
      return 0;
    }
  }
  static size_t header(char *p, size_t size, size_t count, void *ctx) noexcept {
    auto &t = *static_cast<Transfer *>(ctx);
    if (!size || count > t.header_left / size) {
      t.limited = true;
      return 0;
    }
    t.header_left -= size * count;
    try {
      std::string_view line(p, count * size);
      auto pos = line.find(':');
      if (pos != line.npos) {
        auto val = line.substr(pos + 1);
        while (!val.empty() && val.front() == ' ')
          val.remove_prefix(1);
        while (!val.empty() && (val.back() == '\r' || val.back() == '\n'))
          val.remove_suffix(1);
        t.out.headers[lower(string(line.substr(0, pos)))] = string(val);
      }
      return size * count;
    } catch (...) {
      return 0;
    }
  }
};
inline void check(CURLcode status) {
  if (status != CURLE_OK)
    throw Error("E_HTTP_TRANSPORT", curl_easy_strerror(status));
}
inline string encode(const string &path) {
  string out;
  constexpr auto hex = "0123456789ABCDEF";
  for (unsigned char c : path) {
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
        (c >= '0' && c <= '9') || c == '/' || c == '_' || c == '-' ||
        c == '.' || c == '~')
      out += char(c);
    else {
      out += '%';
      out += hex[c / 16];
      out += hex[c % 16];
    }
  }
  return out;
}
inline Payload request(const string &profile, const string &method,
                       const string &key,
                       std::pair<const uint8_t *, uint64_t> body, int64_t first,
                       int64_t last, int64_t max, int64_t timeout,
                       Download *download = nullptr) {
  need(max >= 0 && uint64_t(max) <= limits.io && timeout > 0 &&
           timeout <= 300000,
       "E_HTTP_LIMIT", "invalid response quota or timeout");
  need((method == "GET" || method == "HEAD" || method == "POST" ||
        method == "PUT" || method == "DELETE") &&
           (body.second == 0 || method == "PUT" || method == "POST"),
       "E_HTTP_METHOD", "unsupported method or body");
  auto base = setting(profile + "_BASE");
  need(base.starts_with("https://") ||
           (base.starts_with("http://") &&
            setting(profile + "_ALLOW_HTTP", true) == "1"),
       "E_HTTP_ENDPOINT", "require HTTPS or an explicit private HTTP endpoint");
  while (base.ends_with('/'))
    base.pop_back();
  need(!key.empty() && key.front() != '/' && key.find('\0') == string::npos &&
           key != ".." && !key.starts_with("../") && !key.ends_with("/..") &&
           key.find("/../") == string::npos,
       "E_HTTP_PATH", "expected a relative object key");
  static const auto init = curl_global_init(CURL_GLOBAL_DEFAULT);
  check(init);
  std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> curl(curl_easy_init(),
                                                           curl_easy_cleanup);
  if (!curl)
    throw std::bad_alloc();
  auto option = [&](CURLoption opt, auto arg) {
    check(curl_easy_setopt(curl.get(), opt, arg));
  };
  Transfer t{{}, size_t(max)};
  if (download) {
    t.handle = curl.get();
    t.download = download;
    option(CURLOPT_NOPROGRESS, 0L);
    option(CURLOPT_XFERINFOFUNCTION, Transfer::poll);
    option(CURLOPT_XFERINFODATA, download);
  }
  option(CURLOPT_NOSIGNAL, 1L);
  option(CURLOPT_TIMEOUT_MS, long(timeout));
  option(CURLOPT_FOLLOWLOCATION, 0L);
  option(CURLOPT_PATH_AS_IS, 1L);
  option(CURLOPT_PROTOCOLS_STR, "http,https");
  option(CURLOPT_WRITEFUNCTION, Transfer::write);
  option(CURLOPT_WRITEDATA, &t);
  option(CURLOPT_HEADERFUNCTION, Transfer::header);
  option(CURLOPT_HEADERDATA, &t);
  if (method == "HEAD")
    option(CURLOPT_NOBODY, 1L);
  if (first != -1 || last != -1) {
    need(method == "GET" && first >= 0 && last >= first && last - first < max,
         "E_HTTP_RANGE", "invalid closed range");
    option(CURLOPT_RANGE,
           (std::to_string(first) + "-" + std::to_string(last)).c_str());
  }
  if (method == "POST" || method == "PUT") {
    option(CURLOPT_POSTFIELDSIZE_LARGE, curl_off_t(body.second));
    option(CURLOPT_POSTFIELDS,
           body.second ? reinterpret_cast<const char *>(body.first) : "");
  }
  option(CURLOPT_CUSTOMREQUEST, method.c_str());
  std::unique_ptr<curl_slist, decltype(&curl_slist_free_all)> headers(
      nullptr, curl_slist_free_all);
  auto push = [&](const string &h) {
    auto head = curl_slist_append(headers.get(), h.c_str());
    if (!head)
      throw std::bad_alloc();
    headers.release();
    headers.reset(head);
  };
  string suffix = encode(key);
  if (profile == "S3") {
    auto region = setting("S3_REGION");
    option(CURLOPT_AWS_SIGV4, ("aws:amz:" + region + ":s3").c_str());
    option(CURLOPT_USERNAME, setting("S3_ACCESS_KEY").c_str());
    option(CURLOPT_PASSWORD, setting("S3_SECRET_KEY").c_str());
    auto session = setting("S3_SESSION_TOKEN", true);
    if (!session.empty())
      push("x-amz-security-token: " + session);
    if (method == "PUT")
      push("Content-Type: application/octet-stream");
  } else if (profile == "MILVUS") {
    static const std::array<string, 10> paths = {
        "collections/create", "collections/describe", "collections/load",
        "indexes/create",     "indexes/describe",     "entities/insert",
        "entities/upsert",    "entities/get",         "entities/query",
        "entities/search"};
    need(std::find(paths.begin(), paths.end(), key) != paths.end(),
         "E_MILVUS_METHOD", "unsupported Milvus operation");
    suffix = "v2/vectordb/" + key;
    push("Content-Type: application/json");
    push("Accept-Type-Allow-Int64: true");
    auto token = setting("MILVUS_TOKEN", true);
    if (!token.empty())
      push("Authorization: Bearer " + token);
  }
  if (headers)
    option(CURLOPT_HTTPHEADER, headers.get());
  option(CURLOPT_URL, (base + "/" + suffix).c_str());
  auto status = curl_easy_perform(curl.get());
  if (t.writer_error)
    std::rethrow_exception(t.writer_error);
  if (status == CURLE_OPERATION_TIMEDOUT && download)
    throw Error("E_HTTP_TIMEOUT", "stream deadline");
  if (t.limited)
    throw Error("E_HTTP_LIMIT", "transfer exceeds declared quota");
  if (status != CURLE_OK &&
      (method == "POST" || method == "PUT" || method == "DELETE"))
    throw Error("E_HTTP_UNKNOWN", "write outcome not confirmed");
  check(status);
  check(curl_easy_getinfo(curl.get(), CURLINFO_RESPONSE_CODE, &t.out.status));
  if (first >= 0 && t.out.status >= 200 && t.out.status < 300)
    need(t.out.status == 206 &&
             t.out.data->size() <= uint64_t(last - first + 1) &&
             t.out.headers["content-range"].starts_with(
                 "bytes " + std::to_string(first) + "-"),
         "E_HTTP_RANGE", "range not honored");
  if (profile == "MILVUS") {
    auto doc = nlohmann::json::parse(t.out.data->begin(), t.out.data->end(),
                                     nullptr, false);
    need(t.out.status == 200 && doc.is_object() && doc.contains("code") &&
             doc.at("code") == 0,
         "E_MILVUS_REPLY",
         "server rejected operation or returned an invalid envelope");
  }
  return t.out;
}
inline Download::Download(string profile, string key, int64_t max,
                          int64_t timeout) {
  need(max >= 0 && uint64_t(max) <= limits.io && timeout > 0 &&
           timeout <= 300000,
       "E_HTTP_LIMIT", "invalid transfer limit or deadline");
  deadline = Clock::now() + std::chrono::milliseconds(timeout);
  worker = std::thread(
      [this, profile = std::move(profile), key = std::move(key), max, timeout] {
        std::exception_ptr error;
        try {
          auto response =
              request(profile, "GET", key, {}, -1, -1, max, timeout, this);
          need(response.status >= 200 && response.status < 300, "E_HTTP_STATUS",
               "stream request failed");
        } catch (...) {
          error = std::current_exception();
        }
        std::lock_guard guard(lock);
        failure = error;
        finished = true;
        changed.notify_all();
      });
}
using Json = nlohmann::json;
struct Hits {
  Shape ids;
  std::vector<double> distances;
};
inline Json vector_request(const string &op, Json query, int64_t timeout) {
  auto encoded = query.dump();
  constexpr size_t cap = 4 << 20;
  need(encoded.size() <= cap && encoded.size() <= limits.io, "E_MILVUS_LIMIT",
       "request too large");
  auto response = request(
      "MILVUS", "POST", "entities/" + op,
      {reinterpret_cast<const uint8_t *>(encoded.data()), encoded.size()}, -1,
      -1, std::min<uint64_t>(limits.io, cap), timeout);
  auto result = Json::parse(response.data->begin(), response.data->end());
  need(result.contains("data"), "E_MILVUS_REPLY", "missing data");
  return std::move(result["data"]);
}
inline Hits search(const string &name, const std::vector<double> &query,
                   int64_t count, int64_t timeout) {
  need(count > 0 && count <= 1024, "E_MILVUS_LIMIT",
       "expected 1..1024 matches");
  auto data = vector_request("search",
                             {{"collectionName", name},
                              {"data", Json::array({query})},
                              {"limit", count},
                              {"consistencyLevel", "Strong"}},
                             timeout);
  need(data.is_array() && data.size() <= size_t(count), "E_MILVUS_REPLY",
       "expected ranked hits");
  Hits hits;
  for (auto &hit : data) {
    need(hit.is_object() && hit.contains("id") &&
             hit["id"].is_number_integer() &&
             (!hit["id"].is_number_unsigned() ||
              hit["id"].get<uint64_t>() <= INT64_MAX) &&
             hit.contains("distance") && hit["distance"].is_number(),
         "E_MILVUS_REPLY", "invalid hit");
    auto distance = hit["distance"].get<double>();
    need(std::isfinite(distance), "E_MILVUS_REPLY", "invalid distance");
    hits.ids.push_back(hit["id"].get<int64_t>());
    hits.distances.push_back(distance);
  }
  return hits;
}
} // namespace nx::http
