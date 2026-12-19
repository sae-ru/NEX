#pragma once
#include <cmath>
#include <deque>
#include <thread>
namespace nx::http {
// One curl transfer per open stream, with fixed high water and one deadline.
// The producer owns only copied settings. It has no access to a NEX call token.
struct Download {
  using Clock = std::chrono::steady_clock;
  static constexpr size_t window = 256 * 1024;
  std::mutex lock;
  std::condition_variable changed;
  std::deque<std::vector<uint8_t>> pending;
  size_t used = 0, offset = 0;
  bool finished = false;
  std::atomic<bool> stopped{false};
  std::exception_ptr failure;
  Clock::time_point deadline;
  std::thread worker;
  Download(string profile, string key, int64_t max, int64_t timeout);
  Download(const Download &) = delete;
  bool cancel() {
    std::lock_guard guard(lock);
    if (finished && !used)
      return false;
    bool first = !stopped.exchange(true);
    changed.notify_all();
    return first;
  }
  ~Download() {
    cancel();
    if (worker.joinable())
      worker.join();
  }
  bool push(const char *p, size_t n) {
    if (!n)
      return true;
    need(n <= window, "E_HTTP_LIMIT", "HTTP chunk larger than stream window");
    std::unique_lock guard(lock);
    if (!changed.wait_until(guard, deadline, [&] {
          return stopped || (used + n <= window && pending.size() < 64);
        }))
      throw Error("E_HTTP_TIMEOUT", "stream consumer missed deadline");
    if (stopped)
      return false;
    pending.emplace_back(p, p + n);
    used += n;
    changed.notify_all();
    return true;
  }
  template <class Poll> std::vector<uint8_t> read(int64_t cap, Poll poll) {
    need(cap >= 1 && cap <= 524288, "E_HTTP_LIMIT",
         "expected a chunk of 1..524288 bytes");
    std::unique_lock guard(lock);
    for (;;) {
      if (stopped)
        throw Error("E_HTTP_CANCELLED", "stream cancelled");
      if (failure)
        std::rethrow_exception(failure);
      if (used || finished)
        break;
      if (Clock::now() >= deadline)
        throw Error("E_HTTP_TIMEOUT", "stream deadline");
      changed.wait_for(guard, std::chrono::milliseconds(25));
      guard.unlock();
      poll();
      guard.lock();
    }
    std::vector<uint8_t> out;
    out.reserve(std::min<size_t>(used, cap));
    while (!pending.empty() && out.size() < size_t(cap)) {
      auto &part = pending.front();
      auto n = std::min<size_t>(cap - out.size(), part.size() - offset);
      out.insert(out.end(), part.data() + offset, part.data() + offset + n);
      used -= n;
      offset += n;
      if (offset == part.size()) {
        pending.pop_front();
        offset = 0;
      }
    }
    changed.notify_all();
    // A successful EOF is the only empty chunk.
    return out;
  }
};
} // namespace nx::http
