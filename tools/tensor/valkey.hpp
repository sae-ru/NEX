#pragma once
#include <chrono>
#include <condition_variable>
#include <hiredis/hiredis.h>
namespace nx::kv {
using Connection = std::unique_ptr<redisContext, decltype(&redisFree)>;
using Reply = std::unique_ptr<redisReply, decltype(&freeReplyObject)>;
constexpr int64_t max_value = 16 * 1024 * 1024;
struct Pool {
  std::mutex lock;
  std::condition_variable signal;
  int active = 0;
  std::vector<Connection> idle;
};
inline Pool pool;
struct Lease {
  using Clock = std::chrono::steady_clock;
  Clock::time_point until;
  Connection db{nullptr, redisFree};
  bool reuse = false, pooled = false;
  timeval remaining() const {
    auto us = std::chrono::duration_cast<std::chrono::microseconds>(
                  until - Clock::now())
                  .count();
    need(us > 0, "E_VALKEY_TIMEOUT", "Valkey deadline");
    timeval t{};
    t.tv_sec = us / 1000000;
    t.tv_usec = us % 1000000;
    return t;
  }
  Reply query(std::initializer_list<std::string_view> args) {
    auto t = remaining();
    need(redisSetTimeout(db.get(), t) == REDIS_OK, "E_VALKEY_CONNECT",
         "cannot set socket deadline");
    std::vector<const char *> p;
    std::vector<size_t> sizes;
    for (auto arg : args) {
      p.push_back(arg.data());
      sizes.push_back(arg.size());
    }
    Reply r(static_cast<redisReply *>(redisCommandArgv(db.get(), int(p.size()),
                                                       p.data(), sizes.data())),
            freeReplyObject);
    need(bool(r) && !db->err, "E_VALKEY_IO", "incomplete Valkey reply");
    need(r->type != REDIS_REPLY_ERROR, "E_VALKEY_REPLY",
         "Valkey rejected operation");
    remaining();
    return r;
  }
  void release() {
    std::lock_guard guard(pool.lock);
    --pool.active;
    if (reuse && db && !db->err)
      pool.idle.push_back(std::move(db));
    pool.signal.notify_one();
  }
  explicit Lease(int64_t ms) {
    need(ms > 0 && ms <= 30000, "E_VALKEY_TIMEOUT", "expected 1..30000 ms");
    until = Clock::now() + std::chrono::milliseconds(ms);
    {
      std::unique_lock guard(pool.lock);
      need(pool.signal.wait_until(guard, until, [] { return pool.active < 4; }),
           "E_VALKEY_TIMEOUT", "Valkey pool busy");
      pool.idle.reserve(4);
      ++pool.active;
      if (!pool.idle.empty()) {
        db = std::move(pool.idle.back());
        pool.idle.pop_back();
        pooled = true;
        return;
      }
    }
    try {
      connect();
    } catch (...) {
      release();
      throw;
    }
  }
  void connect() {
    auto host = setting("VALKEY_HOST");
    db.reset(redisConnectWithTimeout(
        host.c_str(), int(numeric("VALKEY_PORT", 6379, 65535)), remaining()));
    need(db && !db->err, "E_VALKEY_CONNECT", "Valkey unavailable");
    auto user = setting("VALKEY_USER", true),
         password = setting("VALKEY_PASSWORD", true);
    if (!password.empty()) {
      if (user.empty())
        query({"AUTH", password});
      else
        query({"AUTH", user, password});
    }
    query({"SELECT", std::to_string(numeric("VALKEY_DB", 0, 65535))});
  }
  Reply read(std::initializer_list<std::string_view> args) {
    try {
      return query(args);
    } catch (const Error &e) {
      if (!pooled || (std::string_view(e.code) != "E_VALKEY_IO" &&
                      std::string_view(e.code) != "E_VALKEY_CONNECT"))
        throw;
      // A dropped idle connection may be replaced once. Retain the
      // original deadline. A write is never implicitly replayed.
      pooled = false;
      db.reset();
      connect();
      return query(args);
    }
  }
  ~Lease() { release(); }
};
inline Payload get(const string &key, int64_t max, int64_t timeout) {
  need(max >= 0 && max <= max_value, "E_VALKEY_LIMIT", "expected up to 16 MiB");
  Lease lease(timeout);
  // One atomic read. Never transfer the large value on a quota violation.
  auto r = lease.read(
      {"EVAL_RO",
       "local v=redis.call('GET',KEYS[1]);if not v then return false end;if "
       "#v>tonumber(ARGV[1]) then return 1 end;return v",
       "1", key, std::to_string(max)});
  lease.reuse = true;
  need(r->type != REDIS_REPLY_NIL, "E_VALKEY_MISSING", "key absent");
  need(r->type == REDIS_REPLY_STRING && r->len <= uint64_t(max),
       "E_VALKEY_LIMIT", "value exceeds quota");
  Payload out;
  if (r->len)
    out.data->assign(r->str, r->str + r->len);
  stats.host += r->len;
  return out;
}
inline void set(const string &key, const uint8_t *p, size_t n, int64_t ttl,
                int64_t timeout) {
  need(n <= max_value && ttl >= 0 && ttl <= 31536000000LL, "E_VALKEY_LIMIT",
       "invalid TTL or size");
  Lease lease(timeout);
  std::string_view payload(n ? reinterpret_cast<const char *>(p) : "", n);
  auto reply =
      ttl ? lease.query({"SET", key, payload, "PX", std::to_string(ttl)})
          : lease.query({"SET", key, payload});
  need(reply->type == REDIS_REPLY_STATUS &&
           std::string_view(reply->str, reply->len) == "OK",
       "E_VALKEY_REPLY", "SET not confirmed");
  lease.reuse = true;
}
} // namespace nx::kv
