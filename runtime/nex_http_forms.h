#pragma once

namespace nexrt::http_files {

using Pairs = std::vector<std::pair<std::string, std::string>>;
inline constexpr auto sessionCookie = "nex_file_session";
inline constexpr auto guestCookie = "nex_file_guest";
inline constexpr auto manageCookie = "nex_file_manage";
inline constexpr auto collectionCookie = "nex_file_collection";

inline bool reservedCookie(std::string_view name) {
  return name == sessionCookie || name == guestCookie || name == manageCookie || name == collectionCookie;
}
inline constexpr auto linkHeader = "X-NEX-File-Link";
inline constexpr auto csrfField = "_csrf";
inline constexpr int sessionSeconds = 3600;
inline constexpr size_t maxFormBytes = 128 * 1024;
inline constexpr size_t maxFormFields = maxRemoval + 16;
inline const std::string guestOwner = "\x1f" "nex-file-guest";

inline bool secretHex(std::string_view value) {
  return value.size() == 64 && value.find_first_not_of("0123456789abcdef") == std::string_view::npos;
}

inline std::string linkPage(const std::string &nonce) {
  return "<!doctype html><meta charset=utf-8><title>File management link</title>"
    "<p id=status>Open the full file management link to continue.</p><script nonce=\"" + nonce +
    R"(">
const token = location.hash.slice(1);
if (/^[a-f0-9]{64}$/.test(token)) {
  history.replaceState(null, "", location.pathname);
  fetch(location.pathname, {method: "POST", headers: {"X-NEX-File-Link": token}})
    .then(response => {
      if (!response.ok) throw new Error();
      location.reload();
    })
    .catch(() => { document.getElementById("status").textContent = "The file management link is invalid."; });
}
</script>)";
}

inline bool cookieName(std::string_view name) {
  return !name.empty() && name.size() <= 64 &&
    name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789!#$%&'*+-.^_`|~") ==
      std::string_view::npos;
}

inline bool cookieValue(std::string_view value) {
  return value.size() <= 1024 &&
    std::all_of(value.begin(), value.end(), [](unsigned char c) {
      return c == 0x21 || (c >= 0x23 && c <= 0x2b) || (c >= 0x2d && c <= 0x3a) ||
             (c >= 0x3c && c <= 0x5b) || (c >= 0x5d && c <= 0x7e);
    });
}

inline std::string sessionHeader(const std::string &name, const std::string &value,
                                 const std::string &prefix, bool secure) {
  return name + "=" + value + "; Path=" + prefix + "; HttpOnly; SameSite=Lax" +
    (secure ? "; Secure" : "");
}

inline Pairs cookies(const httplib::Request &request) {
  Pairs values;
  size_t total = 0;
  for (size_t i = 0; i < request.get_header_value_count("Cookie"); ++i) {
    auto header = request.get_header_value("Cookie", "", i);
    total += header.size();
    if (total > 8192) throw Failure{400, "INVALID_COOKIE"};
    std::string_view remaining(header);
    while (!remaining.empty()) {
      const auto separator = remaining.find(';');
      auto pair = remaining.substr(0, separator);
      auto first = pair.find_first_not_of(" \t");
      if (first != std::string_view::npos) pair.remove_prefix(first);
      const auto equals = pair.find('=');
      if (equals != std::string_view::npos) {
        auto name = pair.substr(0, equals), value = pair.substr(equals + 1);
        if (value.size() >= 2 && value.front() == '"' && value.back() == '"') {
          value.remove_prefix(1);
          value.remove_suffix(1);
        }
        if (!cookieName(name) || !cookieValue(value) || values.size() == 32)
          throw Failure{400, "INVALID_COOKIE"};
        values.emplace_back(name, value);
      }
      if (separator == std::string_view::npos) break;
      remaining.remove_prefix(separator + 1);
    }
  }
  return values;
}

inline std::string singleValue(const Pairs &values, const std::string &name) {
  std::optional<std::string> found;
  for (const auto &[key, value] : values) {
    if (key != name) continue;
    if (found) throw Failure{400, "DUPLICATE_FORM_VALUE"};
    found = value;
  }
  return found.value_or("");
}

struct Session {
  std::string id, user, csrf;
  std::chrono::steady_clock::time_point expires;
};

class Sessions {
  std::mutex lock;
  std::map<std::string, Session> active;

  void purge(std::chrono::steady_clock::time_point now) {
    std::erase_if(active, [&](const auto &item) { return item.second.expires <= now; });
  }

public:
  std::optional<Session> get(const std::string &id) {
    const auto now = std::chrono::steady_clock::now();
    std::lock_guard guard(lock);
    auto entry = active.find(id);
    if (entry == active.end()) return {};
    if (entry->second.expires <= now) { active.erase(entry); return {}; }
    return entry->second;
  }

  Session start(const std::string &user) {
    const auto now = std::chrono::steady_clock::now();
    std::lock_guard guard(lock);
    purge(now);
    if (active.size() == 256) throw Failure{503, "SESSION_LIMIT"};
    Session session{randomId(), user, randomId(), now + std::chrono::seconds(sessionSeconds)};
    if (!active.emplace(session.id, session).second) throw Failure{503, "SESSION_LIMIT"};
    return session;
  }
};

inline std::string formText(std::string_view encoded) {
  std::string decoded;
  auto hex = [](char c) -> int {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
  };
  for (size_t i = 0; i < encoded.size(); ++i) {
    char c = encoded[i];
    if (c == '+') c = ' ';
    else if (c == '%') {
      if (encoded.size() - i < 3 || hex(encoded[i + 1]) < 0 || hex(encoded[i + 2]) < 0)
        throw Failure{400, "INVALID_FORM"};
      c = char(hex(encoded[i + 1]) * 16 + hex(encoded[i + 2]));
      i += 2;
    }
    if (!c) throw Failure{400, "INVALID_FORM"};
    decoded.push_back(c);
  }
  unicodeOffsets(decoded, false);
  return decoded;
}

inline Pairs urlencoded(std::string_view content) {
  Pairs fields;
  while (!content.empty()) {
    auto next = content.find('&');
    const auto pair = content.substr(0, next);
    const auto equals = pair.find('=');
    if (fields.size() == maxFormFields) throw Failure{413, "TOO_MANY_PARTS"};
    auto field = formText(pair.substr(0, equals));
    if (!safeName(field)) throw Failure{400, "INVALID_FORM"};
    fields.emplace_back(std::move(field), equals == std::string_view::npos ? "" :
                                                          formText(pair.substr(equals + 1)));
    if (next == std::string_view::npos) break;
    content.remove_prefix(next + 1);
  }
  return fields;
}

inline bool validLocation(const std::string &value, const std::string &prefix) {
  if (value.size() > 2048 || !std::all_of(value.begin(), value.end(), [](unsigned char c) {
        return c >= 33 && c < 127 && c != '\\';
      })) return false;
  const auto path = value.substr(0, value.find_first_of("?#"));
  if (path != prefix && !path.starts_with(prefix + "/")) return false;
  // Compare decoded path components too. Proxies or browsers may normalize them.
  const auto decoded = httplib::decode_path_component(path);
  if (decoded.find('\\') != std::string::npos || decoded.find("//") != std::string::npos ||
      decoded.find('\0') != std::string::npos) return false;
  size_t start = 1;
  for (;;) {
    const auto end = decoded.find('/', start);
    const auto part = decoded.substr(start, end - start);
    if (part == "." || part == "..") return false;
    if (end == std::string::npos) return true;
    start = end + 1;
  }
}

} // namespace nexrt::http_files
