#pragma once
#include "video.hpp"
#include <deque>
#include <future>
#include <list>

namespace nx {
using VideoPtr = std::shared_ptr<Decoder>;

// Only idle, seekable instances are shared. Each lease has an independent
// cursor. A borrowed tensor may be a tiny slice of a much larger allocation.
struct VideoPool : std::enable_shared_from_this<VideoPool> {
  struct Item {
    string key;
    VideoPtr video;
    uint64_t charge;
  };
  std::mutex mutex;
  std::list<Item> idle;
  uint64_t capacity, budget, used = 0;
  int64_t hits = 0, misses = 0, evictions = 0;
  VideoPool(int64_t count, int64_t bytes) : capacity(count), budget(bytes) {
    need(count >= 1 && count <= 64 && bytes > 0 && budget <= limits.pool,
         "E_VIDEO_LIMIT",
         "expected 1..64 cached decoders and positive bytes within tensor pool "
         "limit");
  }
  void drop() {
    used -= idle.back().charge;
    idle.pop_back();
    ++evictions;
  }
  int64_t trim() {
    std::lock_guard guard(mutex);
    auto released = used;
    while (!idle.empty())
      drop();
    return int64_t(released);
  }
  Shape info() {
    std::lock_guard guard(mutex);
    return {hits, misses, evictions, int64_t(idle.size()), int64_t(used)};
  }
  void put(Item item) noexcept {
    try {
      if (item.charge > budget || item.video->cancelled)
        return;
      std::lock_guard guard(mutex);
      while (idle.size() >= capacity || used > budget - item.charge)
        drop();
      idle.push_front(std::move(item));
      used += idle.front().charge;
    } catch (...) {
    } // an idle entry can always be discarded
  }
  struct Lease {
    std::weak_ptr<VideoPool> pool;
    Item item;
    ~Lease() {
      if (item.video)
        if (auto p = pool.lock())
          p->put(std::move(item));
    }
  };
  template <class Open>
  VideoPtr take(const string &key, int64_t timeout, uint64_t retained,
                Open open) {
    need(timeout > 0 && timeout <= 300000, "E_VIDEO_TIMEOUT",
         "expected 1..300000 ms");
    auto lease = std::make_shared<Lease>();
    auto &item = lease->item;
    {
      std::lock_guard guard(mutex);
      auto found = std::find_if(idle.begin(), idle.end(),
                                [&](auto &entry) { return entry.key == key; });
      if (found != idle.end()) {
        ++hits;
        item = std::move(*found);
        used -= item.charge;
        idle.erase(found);
      } else
        ++misses;
    }
    if (item.video) {
      item.video->timeout = timeout;
      item.video->rewind();
    } else {
      auto video = open();
      auto &par = *video->codec;
      // Include the input and a conservative decoded working-set allowance.
      // Codec-private allocations and device-specific pools are not metered.
      auto pixels = mul(par.width, par.height);
      auto charge =
          add(std::max(retained, uint64_t(video->length)),
              add(32768, mul(pixels, 4 * (4 + std::max(1, par.thread_count)))));
      item = {key, std::move(video), charge};
    }
    lease->pool = weak_from_this();
    return VideoPtr(lease, item.video.get());
  }
};

struct VideoWork {
  std::atomic<bool> stopped{false};
  std::mutex lifecycle;
  bool done = false;
  std::promise<VideoBatch> promise;
};
struct VideoJob {
  std::shared_ptr<VideoWork> state = std::make_shared<VideoWork>();
  std::future<VideoBatch> answer = state->promise.get_future();
  std::mutex mutex;
  ~VideoJob() { state->stopped = true; }
  bool ready() {
    std::lock_guard guard(state->lifecycle);
    return state->done;
  }
  bool cancel() {
    std::lock_guard guard(state->lifecycle);
    return !state->done && !state->stopped.exchange(true);
  }
  VideoBatch collect(int64_t ms) {
    need(ms >= 0 && ms <= 300000, "E_VIDEO_TIMEOUT",
         "invalid collector deadline");
    std::unique_lock guard(mutex, std::try_to_lock);
    need(guard.owns_lock(), "E_VIDEO_BUSY", "another collector is waiting");
    need(answer.valid(), "E_VIDEO_JOB", "result already collected");
    if (answer.wait_for(std::chrono::milliseconds(ms)) !=
        std::future_status::ready) {
      ++stats.timeouts;
      throw Error("E_VIDEO_TIMEOUT", "video job still pending");
    }
    return answer.get();
  }
};

// A bounded executor, independent of the inference pool. No host FFI handles
// escape their call. Workers only hold C++ references and always join on exit.
struct VideoExecutor {
  struct Task {
    VideoPtr video;
    Shape offsets;
    int64_t count, q;
    std::shared_ptr<VideoWork> work;
    std::chrono::steady_clock::time_point enqueued;
  };
  std::deque<Task> queue;
  std::mutex mutex;
  std::condition_variable changed;
  bool stopping = false;
  std::vector<std::thread> workers;
  std::vector<std::shared_ptr<VideoWork>> active;
  VideoExecutor() : active(limits.workers) {
    try {
      for (size_t i = 0; i < limits.workers; ++i)
        workers.emplace_back([this, i] { loop(i); });
    } catch (...) {
      shutdown();
      throw;
    }
  }
  ~VideoExecutor() { shutdown(); }
  void shutdown() {
    {
      std::lock_guard guard(mutex);
      stopping = true;
      for (auto &s : active)
        if (s)
          s->stopped = true;
      for (auto &t : queue)
        t.work->stopped = true;
    }
    changed.notify_all();
    for (auto &w : workers)
      if (w.joinable())
        w.join();
  }
  void loop(size_t index) {
    for (;;) {
      Task t;
      {
        std::unique_lock lock(mutex);
        changed.wait(lock, [&] { return stopping || !queue.empty(); });
        if (queue.empty())
          return;
        t = std::move(queue.front());
        queue.pop_front();
        active[index] = t.work;
        --stats.queued;
        ++stats.running;
      }
      if (limits.timing)
        stats.queue_ns += std::chrono::duration_cast<std::chrono::nanoseconds>(
                              std::chrono::steady_clock::now() - t.enqueued)
                              .count();
      VideoBatch frames;
      std::exception_ptr failure;
      try {
        need(!t.work->stopped, "E_VIDEO_CANCELLED", "cancelled before decode");
        frames = t.video->batch(t.offsets, t.count, t.q, &t.work->stopped);
      } catch (...) {
        failure = std::current_exception();
      }
      t.video->scheduled = false;
      t.video.reset();
      {
        std::lock_guard guard(t.work->lifecycle);
        if (t.work->stopped && !failure)
          failure = std::make_exception_ptr(
              Error("E_VIDEO_CANCELLED", "video job cancelled"));
        t.work->done = true;
        if (failure)
          t.work->promise.set_exception(failure);
        else
          t.work->promise.set_value(std::move(frames));
      }
      {
        std::lock_guard guard(mutex);
        active[index].reset();
        --stats.running;
      }
    }
  }
  std::shared_ptr<VideoJob> submit(VideoPtr decoder, Shape offsets, int64_t n,
                                   int64_t q) {
    Decoder::validate_request(offsets, n, q);
    auto job = std::make_shared<VideoJob>();
    {
      std::lock_guard guard(mutex);
      if (queue.size() >= limits.queued || stopping) {
        ++stats.rejected;
        throw Error("E_VIDEO_QUEUE", "video queue full");
      }
      need(!decoder->scheduled.exchange(true), "E_VIDEO_BUSY",
           "decoder has an outstanding job");
      try {
        queue.push_back({decoder, std::move(offsets), n, q, job->state,
                         std::chrono::steady_clock::now()});
      } catch (...) {
        decoder->scheduled = false;
        throw;
      }
      Stats::observe(stats.peak, ++stats.queued);
    }
    changed.notify_one();
    return job;
  }
};
inline VideoExecutor &video_executor() {
  static VideoExecutor executor;
  return executor;
}
} // namespace nx
