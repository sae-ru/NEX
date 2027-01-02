#pragma once

// Native confidential-client profile for the ordinary NEX HTTP server.
// cpp-httplib handles transport. All cryptographic operations use OpenSSL EVP.
#include "nex_json.h"
#include "third_party/httplib.h"
#include "third_party/json.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <openssl/bn.h>
#include <openssl/core_names.h>
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/param_build.h>
#include <openssl/rand.h>
#include <openssl/rsa.h>
#include <optional>
#include <set>
#include <thread>
#ifdef NEX_OIDC_POSTGRES
#include "nex_sdk_sql.h"
#endif

namespace nex_oidc {
using Json = nlohmann::json;
using Request = httplib::Request;
using Response = httplib::Response;
using Clock = std::chrono::steady_clock;
namespace fs = std::filesystem;

inline void check(bool valid) {
  if (!valid)
    throw std::runtime_error("OIDC validation failed");
}

inline Json json(const std::string &text) {
  check(text.find('\0') == std::string::npos);
  nexrt::validateJSONText(text); // Depth, duplicate keys, size and UTF-8.
  auto value = Json::parse(text);
  check(value.is_object());
  return value;
}

inline std::string field(const Json &object, const char *name, size_t max = 1024) {
  auto s = object.at(name).get<std::string>();
  check(!s.empty() && s.size() <= max);
  for (unsigned char c : s)
    check(c >= 32 && c != 127);
  return s;
}

inline std::string fileText(const fs::path &path, size_t max) {
  check(fs::is_regular_file(path) && fs::file_size(path) <= max);
  std::ifstream f(path, std::ios::binary);
  std::string data{std::istreambuf_iterator<char>(f), {}};
  check(bool(f) && !data.empty() && data.size() <= max);
  return data;
}

inline std::string hex(const unsigned char *data, size_t count) {
  static constexpr char digits[] = "0123456789abcdef";
  std::string out;
  out.reserve(count * 2);
  for (size_t i = 0; i < count; ++i) {
    out += digits[data[i] >> 4];
    out += digits[data[i] & 15];
  }
  return out;
}

inline std::string randomId() {
  std::array<unsigned char, 32> bytes{};
  check(RAND_bytes(bytes.data(), int(bytes.size())) == 1);
  return hex(bytes.data(), bytes.size());
}

inline std::string sha256(std::string_view input) {
  std::array<unsigned char, 32> out{};
  unsigned count = 0;
  check(EVP_Digest(input.data(), input.size(), out.data(), &count, EVP_sha256(), nullptr) == 1 &&
        count == out.size());
  return {reinterpret_cast<const char *>(out.data()), count};
}

inline std::string principal(const std::string &issuer, const std::string &subject) {
  const auto key = sha256(Json::array({issuer, subject}).dump(-1, ' ', true));
  return "oidc-" + hex(reinterpret_cast<const unsigned char *>(key.data()), key.size());
}

inline bool equal(const std::string &a, const std::string &b) {
  return a.size() == b.size() && CRYPTO_memcmp(a.data(), b.data(), a.size()) == 0;
}

inline std::string encode(std::string_view input) {
  std::string out(4 * ((input.size() + 2) / 3) + 1, '\0');
  const auto count =
      EVP_EncodeBlock(reinterpret_cast<unsigned char *>(out.data()),
                      reinterpret_cast<const unsigned char *>(input.data()), int(input.size()));
  check(count >= 0);
  out.resize(count);
  while (out.ends_with('='))
    out.pop_back();
  for (auto &c : out) {
    if (c == '+')
      c = '-';
    else if (c == '/')
      c = '_';
  }
  return out;
}

inline std::string decode(std::string_view input) {
  check(!input.empty() && input.size() <= 65536 && input.size() % 4 != 1);
  std::string padded(input);
  for (auto &c : padded) {
    if (c == '-')
      c = '+';
    else if (c == '_')
      c = '/';
    else
      check((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'));
  }
  while (padded.size() % 4)
    padded += '=';
  std::string out(3 * (padded.size() / 4) + 1, '\0');
  const int count =
      EVP_DecodeBlock(reinterpret_cast<unsigned char *>(out.data()),
                      reinterpret_cast<const unsigned char *>(padded.data()), int(padded.size()));
  check(count > 0);
  out.resize(size_t(count) - (padded.size() - input.size()));
  check(encode(out) == input);
  return out;
}

inline std::string form(std::string_view text) {
  static constexpr char digits[] = "0123456789ABCDEF";
  std::string out;
  for (unsigned char c : text) {
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' ||
        c == '.' || c == '~')
      out += char(c);
    else if (c == ' ')
      out += '+';
    else {
      out += '%';
      out += digits[c >> 4];
      out += digits[c & 15];
    }
  }
  return out;
}

struct Settings {
  std::string origin, issuer, client, secret, writeRole, rolesClaim, caFile;
  std::string sessionDsn, sessionKey;
  int64_t sessionMax = 28800, refreshBefore = 30;
  bool autoRefresh = true;
  std::set<std::string> readPosts;
  bool loopback = false;
  std::string issuerOrigin() const { return issuer.substr(0, issuer.find('/', issuer.find("://") + 3)); }
  std::string callback() const { return origin + "/oidc/callback"; }
  bool secure() const { return origin.starts_with("https://"); }

  static void path(const std::string &s) {
    check(!s.empty() && s[0] == '/' && !s.starts_with("//") && s.find("..") == s.npos &&
          s.find_first_not_of("/0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ-._~") ==
              s.npos);
  }

  // Only configured HTTPS origins. Plain HTTP is an explicit loopback test profile.
  template <class IsOrigin, class IsInside>
  static Settings load(const fs::path &config, const std::string &assets, IsOrigin isOrigin,
                       IsInside inside) {
    auto privateFile = [&](const fs::path &input) {
      check(input.is_absolute());
      const auto resolved = fs::canonical(input);
      check(fs::is_regular_file(resolved) && (assets.empty() || !inside(resolved, fs::canonical(assets))));
      return resolved;
    };
    Settings s;
    const auto data = json(fileText(privateFile(config), 16384));
    static const std::set<std::string> keys = {"schema",
                                               "origin",
                                               "issuer",
                                               "client_id",
                                               "client_secret_file",
                                               "write_role",
                                               "roles_claim",
                                               "read_only_posts",
                                               "ca_file",
                                               "loopback_test",
                                               "session_store",
                                               "auto_refresh",
                                               "refresh_before_seconds",
                                               "session_max_seconds"};
    for (auto it = data.begin(); it != data.end(); ++it)
      check(keys.contains(it.key()));
    check(field(data, "schema") == "nex.oidc/1");
    s.loopback = data.value("loopback_test", false);
    s.origin = field(data, "origin");
    s.issuer = field(data, "issuer");
    auto allowed = [&](const std::string &value) {
      return isOrigin(value) &&
             (s.loopback ? value.starts_with("http://127.0.0.1:") : value.starts_with("https://"));
    };
    const auto idp = s.issuerOrigin();
    check(allowed(s.origin) && allowed(idp) && !s.issuer.ends_with('/'));
    if (s.issuer != idp)
      path(s.issuer.substr(idp.size()));
    s.client = field(data, "client_id", 256);
    s.writeRole = field(data, "write_role", 256);
    s.autoRefresh = data.value("auto_refresh", true);
    auto seconds = [&](const char *name, int64_t initial, int64_t maximum) {
      if (!data.contains(name))
        return initial;
      const auto &n = data.at(name);
      check(n.is_number_integer() && n > 0 && n <= maximum);
      return n.template get<int64_t>();
    };
    s.sessionMax = seconds("session_max_seconds", s.sessionMax, 86400);
    s.refreshBefore = seconds("refresh_before_seconds", s.refreshBefore, 300);
    if (data.contains("session_store")) {
      const auto &store = data.at("session_store");
      check(store.is_object() && store.size() == 3 && field(store, "driver") == "postgres");
      s.sessionDsn = fileText(privateFile(field(store, "dsn_file", 4096)), 8192);
      while (s.sessionDsn.ends_with('\n') || s.sessionDsn.ends_with('\r'))
        s.sessionDsn.pop_back();
      check(!s.sessionDsn.empty() && s.sessionDsn.find('\0') == std::string::npos);
      s.sessionKey = fileText(privateFile(field(store, "key_file", 4096)), 32);
      check(s.sessionKey.size() == 32);
    }
    s.rolesClaim = data.contains("roles_claim") ? field(data, "roles_claim", 128) : "nex_roles";
    if (data.contains("read_only_posts")) {
      const auto &list = data.at("read_only_posts");
      check(list.is_array() && list.size() <= 64);
      for (const auto &item : list) {
        auto route = item.template get<std::string>();
        path(route);
        check(route.starts_with("/api/") && s.readPosts.insert(route).second);
      }
    }
    if (data.contains("ca_file"))
      s.caFile = privateFile(field(data, "ca_file", 4096)).string();
    s.secret = fileText(privateFile(field(data, "client_secret_file", 4096)), 4096);
    if (s.secret.ends_with('\n'))
      s.secret.pop_back();
    if (s.secret.ends_with('\r'))
      s.secret.pop_back();
    check(!s.secret.empty());
    for (unsigned char c : s.secret)
      check(c >= 32 && c != 127);
    return s;
  }
};

using PublicKey = std::shared_ptr<EVP_PKEY>;
inline PublicKey rsaKey(const Json &jwk) {
  const auto n = decode(field(jwk, "n", 1400)), e = decode(field(jwk, "e", 12));
  check(n.size() >= 256 && n.size() <= 1024 && e.size() <= 8);
  auto integer = [](const std::string &bytes) {
    return std::unique_ptr<BIGNUM, decltype(&BN_free)>(
        BN_bin2bn(reinterpret_cast<const unsigned char *>(bytes.data()), int(bytes.size()), nullptr),
        BN_free);
  };
  auto modulus = integer(n), exponent = integer(e);
  std::unique_ptr<OSSL_PARAM_BLD, decltype(&OSSL_PARAM_BLD_free)> builder(OSSL_PARAM_BLD_new(),
                                                                          OSSL_PARAM_BLD_free);
  check(modulus && exponent && builder && BN_num_bits(modulus.get()) >= 2048 &&
        OSSL_PARAM_BLD_push_BN(builder.get(), OSSL_PKEY_PARAM_RSA_N, modulus.get()) == 1 &&
        OSSL_PARAM_BLD_push_BN(builder.get(), OSSL_PKEY_PARAM_RSA_E, exponent.get()) == 1);
  std::unique_ptr<OSSL_PARAM, decltype(&OSSL_PARAM_free)> parameters(OSSL_PARAM_BLD_to_param(builder.get()),
                                                                     OSSL_PARAM_free);
  std::unique_ptr<EVP_PKEY_CTX, decltype(&EVP_PKEY_CTX_free)> context(
      EVP_PKEY_CTX_new_from_name(nullptr, "RSA", nullptr), EVP_PKEY_CTX_free);
  EVP_PKEY *raw = nullptr;
  check(parameters && context && EVP_PKEY_fromdata_init(context.get()) == 1 &&
        EVP_PKEY_fromdata(context.get(), &raw, EVP_PKEY_PUBLIC_KEY, parameters.get()) == 1);
  PublicKey result(raw, EVP_PKEY_free);
  context.reset(EVP_PKEY_CTX_new_from_pkey(nullptr, raw, nullptr));
  check(context && EVP_PKEY_public_check(context.get()) == 1);
  return result;
}

inline void verify(EVP_PKEY *key, std::string_view signedText, const std::string &signature) {
  std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> ctx(EVP_MD_CTX_new(), EVP_MD_CTX_free);
  EVP_PKEY_CTX *rsa = nullptr;
  check(ctx && EVP_DigestVerifyInit(ctx.get(), &rsa, EVP_sha256(), nullptr, key) == 1 &&
        EVP_PKEY_CTX_set_rsa_padding(rsa, RSA_PKCS1_PADDING) == 1 &&
        EVP_DigestVerify(ctx.get(), reinterpret_cast<const unsigned char *>(signature.data()),
                         signature.size(), reinterpret_cast<const unsigned char *>(signedText.data()),
                         signedText.size()) == 1);
}

struct Identity {
  std::string actor, csrf, nonce, refresh;
  bool canWrite = false;
  int64_t tokenExpiry = 0, renewAt = 0, end = 0, limit = 0, authTime = 0;
};

inline int64_t nowSeconds() {
  return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch())
      .count();
}

class Provider {
  Settings settings;
  std::string authorizePath, tokenPath, keysPath;
  std::mutex keysMutex;
  std::map<std::string, PublicKey> keys;
  Clock::time_point refreshed{};

  std::string endpoint(const Json &discovery, const char *name) const {
    auto url = field(discovery, name);
    const auto root = settings.issuerOrigin();
    check(url.starts_with(root + "/"));
    auto path = url.substr(root.size());
    Settings::path(path);
    return path;
  }

  Json request(const std::string &path, const std::string &body = {}) const {
    httplib::Client client(settings.issuerOrigin());
    client.set_connection_timeout(3);
    client.set_read_timeout(5);
    client.set_write_timeout(5);
    client.set_max_timeout(8000);
    client.set_payload_max_length(512 * 1024);
    client.set_follow_location(false);
    if (!settings.loopback) {
      client.enable_server_certificate_verification(true);
      client.enable_server_hostname_verification(true);
      if (!settings.caFile.empty())
        client.set_ca_cert_path(settings.caFile);
    }
    if (!body.empty())
      client.set_basic_auth(form(settings.client), form(settings.secret));
    const httplib::Headers headers = {{"Accept", "application/json"}};
    auto response = body.empty() ? client.Get(path, headers)
                                 : client.Post(path, headers, body, "application/x-www-form-urlencoded");
    check(response && response->status == 200 && response->body.size() <= 512 * 1024);
    return json(response->body);
  }

  PublicKey lookup(const std::string &kid) {
    std::lock_guard lock(keysMutex);
    const auto age = Clock::now() - refreshed;
    if (!keys.empty() && age < std::chrono::minutes(5)) {
      auto found = keys.find(kid);
      if (found != keys.end())
        return found->second;
      // Bound refreshes when tokens present unfamiliar key identifiers.
      check(age > std::chrono::seconds(2));
    }
    const auto doc = request(keysPath);
    const auto &list = doc.at("keys");
    check(list.is_array() && list.size() <= 128);
    std::map<std::string, PublicKey> next;
    for (const auto &entry : list) {
      if (entry.value("kty", "") != "RSA" || entry.value("use", "sig") != "sig" ||
          entry.value("alg", "RS256") != "RS256" || !entry.contains("kid"))
        continue;
      if (entry.contains("key_ops")) {
        const auto &ops = entry.at("key_ops");
        if (!ops.is_array() || std::find(ops.begin(), ops.end(), "verify") == ops.end())
          continue;
      }
      check(next.emplace(field(entry, "kid", 256), rsaKey(entry)).second);
    }
    check(!next.empty());
    keys = std::move(next);
    refreshed = Clock::now();
    return keys.at(kid);
  }

  bool role(const Json &claims) const {
    const Json *value = &claims;
    if (settings.rolesClaim == "realm_access.roles") {
      if (!claims.contains("realm_access"))
        return false;
      value = &claims.at("realm_access");
    } else if (settings.rolesClaim == "resource_access.client.roles") {
      if (!claims.contains("resource_access") || !claims.at("resource_access").contains(settings.client))
        return false;
      value = &claims.at("resource_access").at(settings.client);
    }
    const auto name = value == &claims ? settings.rolesClaim : std::string("roles");
    if (!value->contains(name))
      return false;
    const auto &roles = value->at(name);
    return roles.is_array() && std::find(roles.begin(), roles.end(), settings.writeRole) != roles.end();
  }

  static int64_t timestamp(const Json &claims, const char *name) {
    const auto &v = claims.at(name);
    check(v.is_number_integer() && v >= 0 && v <= 253402300799LL);
    return v.get<int64_t>();
  }

public:
  explicit Provider(Settings config) : settings(std::move(config)) {
    const auto discovery =
        request(settings.issuer.substr(settings.issuerOrigin().size()) + "/.well-known/openid-configuration");
    check(field(discovery, "issuer") == settings.issuer);
    authorizePath = endpoint(discovery, "authorization_endpoint");
    tokenPath = endpoint(discovery, "token_endpoint");
    keysPath = endpoint(discovery, "jwks_uri");
    check(tokenPath != authorizePath && keysPath != tokenPath);
  }

  const Settings &config() const { return settings; }

  std::string authorize(const std::string &state, const std::string &nonce,
                        const std::string &verifier) const {
    return settings.issuerOrigin() + authorizePath + "?client_id=" + form(settings.client) +
           "&response_type=code&scope=openid&redirect_uri=" + form(settings.callback()) + "&state=" + state +
           "&nonce=" + nonce + "&code_challenge_method=S256&code_challenge=" + encode(sha256(verifier));
  }

  Identity validate(const Json &tokens, const std::string &nonce, const Identity *previous) {
    const auto jwt = field(tokens, "id_token", 65536);
    const auto first = jwt.find('.'), last = jwt.rfind('.');
    check(first != jwt.npos && first < last && first <= 4096);
    const auto header = json(decode(jwt.substr(0, first)));
    check(field(header, "alg") == "RS256" && !header.contains("crit") && !header.contains("b64"));
    auto key = lookup(field(header, "kid", 256));
    verify(key.get(), std::string_view(jwt).substr(0, last), decode(jwt.substr(last + 1)));
    const auto claims = json(decode(jwt.substr(first + 1, last - first - 1)));
    check(field(claims, "iss") == settings.issuer);
    // Core 1.0 §12.2 permits the original nonce to be omitted on renewal.
    if (!previous || claims.contains("nonce"))
      check(equal(field(claims, "nonce"), nonce));
    const auto &aud = claims.at("aud");
    // This profile trusts only its own audience, including singleton arrays.
    check(aud == settings.client || (aud.is_array() && aud.size() == 1 && aud.at(0) == settings.client));
    if (claims.contains("azp"))
      check(field(claims, "azp") == settings.client);
    const auto now = nowSeconds(), expires = timestamp(claims, "exp"), issued = timestamp(claims, "iat");
    check(expires > now && issued < expires && issued <= now + 60 && issued >= now - 360);
    if (claims.contains("nbf"))
      check(timestamp(claims, "nbf") <= now + 60);
    if (claims.contains("at_hash")) {
      const auto access = field(tokens, "access_token", 131072);
      check(equal(field(claims, "at_hash"), encode(sha256(access).substr(0, 16))));
    }
    Identity id;
    id.actor = principal(settings.issuer, field(claims, "sub", 255));
    if (previous)
      check(equal(previous->actor, id.actor) && now < previous->limit);
    id.authTime = claims.contains("auth_time") ? timestamp(claims, "auth_time") : 0;
    if (previous && previous->authTime) {
      check(!id.authTime || id.authTime == previous->authTime);
      id.authTime = previous->authTime;
    }
    id.csrf = previous ? previous->csrf : randomId();
    id.nonce = nonce;
    id.canWrite = role(claims);
    id.tokenExpiry = expires;
    if (tokens.contains("expires_in")) {
      const auto ttl = timestamp(tokens, "expires_in");
      check(ttl > 0);
      id.tokenExpiry = std::min(expires, now + ttl);
    }
    id.limit = previous ? previous->limit : now + settings.sessionMax;
    if (settings.autoRefresh) {
      if (tokens.contains("refresh_token"))
        id.refresh = field(tokens, "refresh_token", 24576);
      else if (previous)
        id.refresh = previous->refresh;
    }
    id.end = id.limit;
    if (id.refresh.empty())
      id.end = std::min({id.limit, id.tokenExpiry, now + 900});
    else if (tokens.contains("refresh_expires_in")) {
      const auto remaining = timestamp(tokens, "refresh_expires_in");
      if (remaining)
        id.end = std::min(id.limit, now + remaining);
    }
    id.renewAt = id.tokenExpiry - std::min(settings.refreshBefore, (id.tokenExpiry - now) / 3);
    return id;
  }

  Identity exchange(const std::string &code, const std::string &verifier, const std::string &nonce) {
    return validate(request(tokenPath, "grant_type=authorization_code&code=" + form(code) + "&redirect_uri=" +
                                           form(settings.callback()) + "&code_verifier=" + verifier),
                    nonce, nullptr);
  }

  Identity renew(const Identity &old) {
    check(!old.refresh.empty() && nowSeconds() < old.end);
    // This role-bearing profile requires a new verified ID token on every renewal.
    return validate(request(tokenPath, "grant_type=refresh_token&refresh_token=" + form(old.refresh)),
                    old.nonce, &old);
  }
};

} // namespace nex_oidc
#include "nex_oidc_store.h"

namespace nex_oidc {
// Only opaque random handles enter cookies. Provider tokens never enter NEX
// application state, browser storage or diagnostics.
class Sessions {
  Provider provider;
  SessionStore store;

  static Json serialize(const Identity &i) {
    return {{"actor", i.actor},    {"csrf", i.csrf},       {"nonce", i.nonce},   {"refresh", i.refresh},
            {"write", i.canWrite}, {"exp", i.tokenExpiry}, {"renew", i.renewAt}, {"end", i.end},
            {"limit", i.limit},    {"auth", i.authTime}};
  }
  static Identity identity(const Json &j) {
    return {j.at("actor"), j.at("csrf"),  j.at("nonce"), j.at("refresh"), j.at("write"),
            j.at("exp"),   j.at("renew"), j.at("end"),   j.at("limit"),   j.at("auth")};
  }

  std::string cookieName(bool login) const {
    return std::string(provider.config().secure() ? "__Host-nex-" : "nex-test-") +
           (login ? "login" : "session");
  }

  std::string cookie(const Request &r, bool login = false) const {
    if (r.get_header_value_count("Cookie") != 1)
      return {};
    const std::string prefix = cookieName(login) + "=";
    std::string value;
    auto raw = r.get_header_value("Cookie");
    std::string_view rest(raw);
    while (!rest.empty()) {
      auto pos = rest.find(';');
      auto part = rest.substr(0, pos);
      while (!part.empty() && (part.front() == ' ' || part.front() == '\t'))
        part.remove_prefix(1);
      if (part.starts_with(prefix)) {
        part.remove_prefix(prefix.size());
        if (!value.empty() || part.empty() ||
            (login ? part.size() > 512
                   : part.size() != 64 || part.find_first_not_of("0123456789abcdef") != part.npos))
          return {};
        value = std::string(part);
      }
      if (pos == rest.npos)
        break;
      rest.remove_prefix(pos + 1);
    }
    return value;
  }

  void setCookie(Response &response, bool login, const std::string &value, int64_t seconds) const {
    response.set_header("Set-Cookie",
                        cookieName(login) + "=" + value + "; Path=/; HttpOnly; SameSite=Lax; Max-Age=" +
                            std::to_string(seconds) + (provider.config().secure() ? "; Secure" : ""));
  }

  static void reject(Response &response, int status) {
    response.status = status;
    response.set_content(R"({"code":"OIDC_DENIED"})", "application/json");
  }

  bool host(const Request &request) const {
    const auto &origin = provider.config().origin;
    return request.get_header_value_count("Host") == 1 &&
           request.get_header_value("Host") == origin.substr(origin.find("://") + 3);
  }

  bool origin(const Request &request) const {
    return request.get_header_value_count("Origin") == 1 &&
           request.get_header_value("Origin") == provider.config().origin;
  }

  void login(Response &response) {
    const auto state = randomId(), nonce = randomId(), verifier = randomId();
    setCookie(response, true, store.loginProof(state, nonce, verifier), 300);
    response.set_redirect(provider.authorize(state, nonce, verifier), 302);
  }

  void callback(const Request &r, Response &response) {
    setCookie(response, true, "", 0);
    check(r.get_param_value_count("state") == 1 && r.get_param_value_count("code") == 1 &&
          !r.has_param("error") && r.get_param_value_count("iss") <= 1);
    if (r.has_param("iss"))
      check(r.get_param_value("iss") == provider.config().issuer);
    const auto state = r.get_param_value("state"), code = r.get_param_value("code");
    check(state.size() == 64 && !code.empty() && code.size() <= 1800);
    const auto proof = cookie(r, true);
    check(!proof.empty());
    const auto flow = store.openLogin(state, proof);
    // Only an accepted one-use authorization code and verified ID token
    // can create a server-side record.
    auto session = provider.exchange(code, field(flow, "verifier"), field(flow, "nonce"));
    const auto handle = randomId(), old = cookie(r);
    if (!old.empty())
      store.remove(SessionStore::session(old));
    if (!store.createAuthenticated(SessionStore::session(handle), serialize(session), session.end))
      return reject(response, 503);
    setCookie(response, false, handle,
              (session.refresh.empty() ? session.end : session.limit) - nowSeconds());
    response.set_redirect("/", 303);
  }

  void route(const Request &r, Response &response) {
    response.set_header("Cache-Control", "no-store");
    response.set_header("Referrer-Policy", "no-referrer");
    response.set_header("X-Frame-Options", "DENY");
    try {
      if (!host(r))
        return reject(response, 403);
      if (r.method == "GET" && r.path == "/oidc/login")
        return login(response);
      if (r.method == "GET" && r.path == "/oidc/callback")
        return callback(r, response);
      if (r.method == "GET" && r.path == "/oidc/session") {
        if (r.has_header("Origin") && !origin(r))
          return reject(response, 403);
        auto identity = resolve(r);
        if (!identity)
          return reject(response, 401);
        response.set_content(Json{{"csrf", identity->csrf}, {"can_write", identity->canWrite}}.dump(),
                             "application/json");
        return;
      }
      if (r.method == "POST" && r.path == "/oidc/logout") {
        const auto handle = cookie(r);
        if (handle.empty())
          return reject(response, 401);
        const auto key = SessionStore::session(handle);
        const auto current = store.read(key);
        if (!current)
          return reject(response, 401);
        if (!origin(r) || r.get_header_value_count("X-NEX-CSRF") != 1 ||
            !equal(field(current->data, "csrf"), r.get_header_value("X-NEX-CSRF")))
          return reject(response, 403);
        // Also revoke an in-flight renewal. Its final CAS cannot insert a row.
        store.remove(key);
        setCookie(response, false, "", 0);
        response.status = 204;
        return;
      }
      reject(response, 404);
    } catch (const nexrt::DataError &) {
      reject(response, 503);
    } catch (...) {
      reject(response, 401);
    }
  }

public:
  explicit Sessions(Settings config) : provider(std::move(config)), store(provider.config()) {}

  void attach(httplib::Server &server) {
    auto handler = [this](const Request &req, Response &res) { route(req, res); };
    server.Get("/oidc/.*", handler);
    server.Post("/oidc/logout", handler);
  }

  bool readOnlyPost(const Request &r) const {
    return r.method == "POST" && provider.config().readPosts.contains(r.path);
  }

  std::optional<Identity> resolve(const Request &r) {
    const auto handle = cookie(r);
    if (handle.empty())
      return {};
    const auto key = SessionStore::session(handle);
    const auto deadline = Clock::now() + std::chrono::seconds(12);
    for (;;) {
      auto entry = store.read(key);
      if (!entry)
        return {};
      const auto now = nowSeconds();
      if (entry->data.contains("busy")) {
        if (Clock::now() >= deadline)
          throw nexrt::DataError("E_OIDC_BUSY", "session renewal timed out");
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        continue;
      }
      auto old = identity(entry->data);
      if (now >= old.end)
        return {};
      if (old.refresh.empty() || now < old.renewAt) {
        if (now >= old.tokenExpiry)
          return {};
        return old;
      }
      // Claim the token exactly once, even if two replicas need to refresh.
      // A crash leaves a short-lived marker, never a reusable rotating token.
      auto claim = store.replace(key, entry->version, Json{{"busy", randomId()}, {"csrf", old.csrf}},
                                 std::min<int64_t>(old.end, now + 30));
      if (!claim)
        continue;
      Identity next;
      try {
        next = provider.renew(old);
      } catch (...) {
        store.remove(key, *claim);
        return {};
      }
      if (!store.replace(key, *claim, serialize(next), next.end))
        return {};
      return next;
    }
  }

  std::optional<std::string> authorize(const Request &r, int &status) {
    status = 401;
    if (cookie(r).empty())
      return {};
    const bool safe = r.method == "GET" || r.method == "HEAD" || r.method == "OPTIONS";
    status = 403;
    if (!host(r) || r.get_header_value_count("X-NEX-CSRF") != 1 ||
        ((!safe || r.has_header("Origin")) && !origin(r)))
      return {};
    try {
      auto id = resolve(r);
      if (!id) {
        status = 401;
        return {};
      }
      if (!equal(id->csrf, r.get_header_value("X-NEX-CSRF")) || (!safe && !id->canWrite && !readOnlyPost(r)))
        return {};
      return id->actor;
    } catch (...) {
      status = 503;
      return {};
    }
  }
};
} // namespace nex_oidc
