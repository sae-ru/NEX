#pragma once
// Included by nex_oidc.h after Settings and the OpenSSL helpers.
namespace nex_oidc {

// The ciphertext is also the compare-and-swap version. Binding each record to
// its scope and handle prevents moving a login or a grant between identities.
class SessionStore {
  struct Local {
    std::string data;
    Clock::time_point expires;
  };
  std::map<std::string, Local> entries;
  std::mutex mutex;
  std::string scope, key;
#ifdef NEX_OIDC_POSTGRES
  std::unique_ptr<nexrt::SessionSql> db;
#endif

  std::string crypt(const std::string &handle, const std::string &input, bool seal) const {
    // AES-256-GCM with a fresh 96-bit IV and 128-bit authentication tag.
    constexpr size_t ivSize = 12, tagSize = 16;
    std::string data = seal ? std::string(ivSize, '\0') + input : decode(input);
    check(data.size() > ivSize + (seal ? 0 : tagSize) && data.size() <= 48000);
    auto *bytes = reinterpret_cast<unsigned char *>(data.data());
    if (seal)
      check(RAND_bytes(bytes, ivSize) == 1);
    std::unique_ptr<EVP_CIPHER_CTX, decltype(&EVP_CIPHER_CTX_free)> owner(EVP_CIPHER_CTX_new(),
                                                                          EVP_CIPHER_CTX_free);
    auto ctx = owner.get();
    check(ctx && EVP_CipherInit_ex(ctx, EVP_aes_256_gcm(), nullptr,
                                   reinterpret_cast<const unsigned char *>(key.data()), bytes, seal) == 1);
    const auto aad = scope + "/" + handle;
    int written = 0;
    check(EVP_CipherUpdate(ctx, nullptr, &written, reinterpret_cast<const unsigned char *>(aad.data()),
                           int(aad.size())) == 1);
    const auto n = data.size() - ivSize - (seal ? 0 : tagSize);
    std::string output(n + EVP_MAX_BLOCK_LENGTH, '\0');
    auto *out = reinterpret_cast<unsigned char *>(output.data());
    check(EVP_CipherUpdate(ctx, out, &written, bytes + ivSize, int(n)) == 1);
    if (!seal)
      check(EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_TAG, tagSize, bytes + ivSize + n) == 1);
    int tail = 0;
    check(EVP_CipherFinal_ex(ctx, out + written, &tail) == 1);
    output.resize(size_t(written + tail));
    if (!seal)
      return output;
    std::array<unsigned char, tagSize> tag{};
    check(EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_GET_TAG, tagSize, tag.data()) == 1);
    return encode(data.substr(0, ivSize) + output +
                  std::string(reinterpret_cast<const char *>(tag.data()), tag.size()));
  }

  static Clock::time_point deadline(int64_t end) {
    return Clock::now() + std::chrono::seconds(end - nowSeconds());
  }

public:
  struct Record {
    std::string version;
    Json data;
  };

  explicit SessionStore(const Settings &s) : key(s.sessionKey.empty() ? sha256(randomId()) : s.sessionKey) {
    scope = digest(Json::array({"nex.oidc/1", s.issuer, s.client, s.origin, s.writeRole, s.rolesClaim,
                                s.readPosts, s.autoRefresh, s.sessionMax, s.refreshBefore})
                       .dump());
    if (s.sessionDsn.empty())
      return;
#ifdef NEX_OIDC_POSTGRES
    db = std::make_unique<nexrt::SessionSql>(s.sessionDsn);
    db->one("SELECT payload FROM public.nex_oidc_sessions_v1 WHERE false");
#else
    throw std::runtime_error("PostgreSQL sessions require a regular NEX server build");
#endif
  }

  static std::string digest(std::string_view s) {
    const auto d = sha256(s);
    return hex(reinterpret_cast<const unsigned char *>(d.data()), d.size());
  }
  static std::string session(const std::string &handle) { return "s" + digest(handle); }
  // No guest record. Only the browser keeps this short-lived transaction
  // proof. Bind it to the OAuth state and a distinct AEAD domain.
  std::string loginProof(const std::string &state, const std::string &nonce,
                         const std::string &verifier) const {
    return crypt("login/" + state,
                 Json{{"nonce", nonce}, {"verifier", verifier}, {"exp", nowSeconds() + 300}}.dump(), true);
  }
  Json openLogin(const std::string &state, const std::string &proof) const {
    auto flow = json(crypt("login/" + state, proof, false));
    check(flow.at("exp").get<int64_t>() > nowSeconds());
    return flow;
  }

  bool createAuthenticated(const std::string &id, const Json &value, int64_t end) {
    check(id.size() == 65 && id.front() == 's' && field(value, "actor").starts_with("oidc-") &&
          end > nowSeconds());
    const auto data = crypt(id, value.dump(), true);
    constexpr size_t limit = 4096;
#ifdef NEX_OIDC_POSTGRES
    if (db) {
      db->execute("DELETE FROM public.nex_oidc_sessions_v1 WHERE scope=$1 AND "
                  "expires_at<=floor(extract(epoch FROM clock_timestamp()))::bigint",
                  {scope});
      return db->execute("INSERT INTO public.nex_oidc_sessions_v1(scope,handle,payload,expires_at) "
                         "SELECT $1,$2,$3,$4::bigint WHERE (SELECT count(*) FROM public.nex_oidc_sessions_v1 "
                         "WHERE scope=$1)<$5::int ON CONFLICT DO NOTHING",
                         {scope, id, data, std::to_string(end), std::to_string(limit)}) == 1;
    }
#endif
    std::lock_guard lock(mutex);
    const auto now = Clock::now();
    std::erase_if(entries, [&](const auto &e) { return e.second.expires <= now; });
    if (entries.size() >= limit)
      return false;
    return entries.emplace(id, Local{data, deadline(end)}).second;
  }

  std::optional<Record> read(const std::string &id) {
    std::optional<std::string> data;
#ifdef NEX_OIDC_POSTGRES
    if (db) {
      data = db->one("SELECT payload FROM public.nex_oidc_sessions_v1 WHERE scope=$1 AND handle=$2 "
                     "AND expires_at>floor(extract(epoch FROM clock_timestamp()))::bigint",
                     {scope, id});
    } else
#endif
    {
      std::lock_guard lock(mutex);
      const auto it = entries.find(id);
      if (it == entries.end() || it->second.expires <= Clock::now())
        return {};
      data = it->second.data;
    }
    if (!data)
      return {};
    return Record{*data, json(crypt(id, *data, false))};
  }

  bool remove(const std::string &id, const std::string &version = {}) {
#ifdef NEX_OIDC_POSTGRES
    if (db) {
      if (version.empty())
        return db->execute("DELETE FROM public.nex_oidc_sessions_v1 WHERE scope=$1 AND handle=$2",
                           {scope, id}) == 1;
      return db->execute(
                 "DELETE FROM public.nex_oidc_sessions_v1 WHERE scope=$1 AND handle=$2 AND payload=$3 "
                 "AND expires_at>floor(extract(epoch FROM clock_timestamp()))::bigint",
                 {scope, id, version}) == 1;
    }
#endif
    std::lock_guard lock(mutex);
    auto it = entries.find(id);
    if (it == entries.end() ||
        (!version.empty() && (it->second.data != version || it->second.expires <= Clock::now())))
      return false;
    entries.erase(it);
    return true;
  }

  // No database lease or process-wide mutex spans a network call to the issuer.
  std::optional<std::string> replace(const std::string &id, const std::string &version, const Json &value,
                                     int64_t end) {
    const auto data = crypt(id, value.dump(), true);
#ifdef NEX_OIDC_POSTGRES
    if (db) {
      if (db->execute(
              "UPDATE public.nex_oidc_sessions_v1 SET payload=$4, expires_at=$5::bigint, revision=revision+1 "
              "WHERE scope=$1 AND handle=$2 AND payload=$3 AND expires_at>floor(extract(epoch FROM "
              "clock_timestamp()))::bigint",
              {scope, id, version, data, std::to_string(end)}) != 1)
        return {};
      return data;
    }
#endif
    std::lock_guard lock(mutex);
    auto it = entries.find(id);
    if (it == entries.end() || it->second.data != version || it->second.expires <= Clock::now())
      return {};
    it->second = Local{data, deadline(end)};
    return data;
  }
};

} // namespace nex_oidc
