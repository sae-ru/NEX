#pragma once
#include "third_party/httplib.h"
#include "nex_incident.h"
#include <chrono>
#include <memory>
#include <thread>

namespace nexrt::http_queue {
using Clock = std::chrono::steady_clock;
inline thread_local uint64_t queueMicros = 0;

struct Stats {
  std::atomic<size_t> open{}, idle{}, ready{}, active{};
  std::atomic<uint64_t> refused{}, overflow{}, expired{};
  void append(std::string &body) const {
    auto metric = [&](const char *name, uint64_t value, const char *kind="gauge") {
      auto key = std::string("nex_http_") + name;
      body += "# TYPE " + key + " " + kind + "\n" + key + " " + std::to_string(value) + "\n";
    };
    metric("connections_open", open);
    metric("connections_idle", idle);
    metric("requests_ready", ready);
    metric("workers_active", active);
    metric("connections_refused_total", refused, "counter");
    metric("queue_overflows_total", overflow, "counter");
    metric("idle_timeouts_total", expired, "counter");
  }
};

// The stream (including read-ahead and TLS state) moves between the poller
// and one worker at a time. No request or capability survives process_request.
struct Connection {
  socket_t socket;
  Stats &stats;
  Clock::time_point deadline;
  std::string remote, local;
  int remotePort{}, localPort{};
  size_t served{};
  httplib::tls::session_t session{};
  std::unique_ptr<httplib::Stream> stream;
  bool handedOff{}, handshakeDone{};

  Connection(socket_t s, Stats &c) : socket(s), stats(c) { ++stats.open; }
  ~Connection() {
    stream.reset();
    if (session) {
      httplib::tls::shutdown(session, handshakeDone);
      httplib::tls::free_session(session);
    }
    if (!handedOff) {
      httplib::detail::shutdown_socket(socket);
      httplib::detail::close_socket(socket);
    }
    --stats.open;
  }
};

class Queue final : public httplib::TaskQueue {
  using Peer = std::shared_ptr<Connection>;
  using Handler = std::function<bool(Connection &)>;
  Stats &stats;
  const size_t limit;
  const std::chrono::seconds keepAlive;
  Handler process;
  std::mutex mutex;
  std::vector<Peer> incoming;
  std::atomic<bool> stopped{false};
#ifdef _WIN32
  std::condition_variable wake;
#else
  int wake[2]{-1,-1};
#endif
  httplib::ThreadPool pool;
  std::thread poller;

  void notify() {
#ifdef _WIN32
    wake.notify_one();
#else
    // A full pipe already signals that the poll set needs refreshing.
    while (::write(wake[1], "!", 1) < 0 && errno == EINTR) {}
#endif
  }
  void park(Peer peer) {
    peer->deadline = Clock::now() + (peer->served ? keepAlive : std::chrono::seconds(5));
    {
      std::lock_guard lock(mutex);
      if (stopped) return;
      incoming.push_back(std::move(peer));
      ++stats.idle;
    }
    notify();
  }
  void dispatch(Peer peer) {
    const auto start = IncidentClock::now();
    ++stats.ready;
    if (!pool.enqueue([this, peer=std::move(peer), start]() mutable {
      --stats.ready;
      if (stopped) return;
      ++stats.active;
      queueMicros = incidentMicros(IncidentClock::now() - start);
      const bool reuse = process(*peer);
      queueMicros = 0;
      --stats.active;
      if (reuse && !stopped) park(std::move(peer));
    })) {
      --stats.ready;
      ++stats.overflow;
    }
  }

  void monitor() {
    std::vector<Peer> waiting;
    std::vector<pollfd> fds;
    waiting.reserve(limit);
    fds.reserve(limit + 1);
    while (!stopped) {
      {
        std::unique_lock lock(mutex);
#ifdef _WIN32
        if (waiting.empty()) wake.wait(lock, [&]{ return stopped || !incoming.empty(); });
#endif
        if (stopped) break;
        for (auto &peer : incoming) waiting.push_back(std::move(peer));
        incoming.clear();
      }
      fds.clear();
#ifdef _WIN32
      // WSAPoll cannot wait on a pipe. Bound wake latency while sockets exist.
      int timeout = 4;
#else
      fds.push_back({wake[0], POLLIN, 0});
      int timeout = -1;
#endif
      const auto offset = fds.size();
      const auto now = Clock::now();
      for (const auto &peer : waiting) {
        fds.push_back({peer->socket, POLLIN, 0});
        const auto ms = std::chrono::ceil<std::chrono::milliseconds>(peer->deadline - now).count();
        if (timeout < 0 || ms < timeout) timeout = ms > 0 ? int(ms) : 0;
        if (peer->stream && peer->stream->is_readable()) timeout = 0;
      }
      if (httplib::detail::poll_wrapper(fds.data(), fds.size(), timeout) < 0) {
        if (errno != EINTR) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        continue;
      }
      if (stopped) break;
#ifndef _WIN32
      if (fds.front().revents) {
        char buffer[512];
        while (::read(wake[0], buffer, sizeof(buffer)) > 0) {}
      }
#endif
      const auto checked = Clock::now();
      size_t retained = 0;
      for (size_t i=0; i<waiting.size(); ++i) {
        auto peer = std::move(waiting[i]);
        const auto events = fds[offset+i].revents;
        if (checked >= peer->deadline) {
          ++stats.expired;
        } else if ((events & POLLIN) || (peer->stream && peer->stream->is_readable())) {
          --stats.idle;
          dispatch(std::move(peer));
          continue;
        } else if (!events) {
          waiting[retained++] = std::move(peer);
          continue;
        }
        --stats.idle;
      }
      waiting.resize(retained);
    }
  }

public:
  Queue(Stats &c, size_t sockets, size_t workers, size_t backlog, int seconds, Handler handler)
      : stats(c), limit(sockets), keepAlive(seconds), process(std::move(handler)),
        pool(workers, workers, backlog) {
    try {
#ifndef _WIN32
      if (::pipe(wake) != 0) throw std::runtime_error("HTTP poll wake pipe unavailable");
      for (int fd : wake)
        if (fcntl(fd,F_SETFD,FD_CLOEXEC)<0 || fcntl(fd,F_SETFL,O_NONBLOCK)<0)
          throw std::runtime_error("HTTP poll wake pipe configuration failed");
#endif
      poller = std::thread([this]{ monitor(); });
    } catch (...) {
      shutdown();
      throw;
    }
  }
  ~Queue() override { shutdown(); }
  bool enqueue(std::function<void()> job) override { return pool.enqueue(std::move(job)); }
  bool enqueue_socket(socket_t sock, std::function<void()>) override {
    // listen_internal is the sole producer of new sockets.
    if (stopped || stats.open >= limit) {
      ++stats.refused;
      return false;
    }
    park(std::make_shared<Connection>(sock, stats));
    return true;
  }
  void shutdown() override {
    {
      std::lock_guard lock(mutex);
      if (stopped.exchange(true)) return;
    }
    if (poller.joinable()) { notify(); poller.join(); }
    pool.shutdown();
    incoming.clear();
    stats.idle = 0;
#ifndef _WIN32
    for (int fd : wake) if (fd >= 0) ::close(fd);
#endif
  }
};

template<class Base>
class Server final : public Base {
  static constexpr bool secure = std::is_same_v<Base, httplib::SSLServer>;
  bool serve(Connection &peer) {
    return this->serve_guarded([&] {
      if (!peer.stream) {
        httplib::detail::get_remote_ip_and_port(peer.socket, peer.remote, peer.remotePort);
        httplib::detail::get_local_ip_and_port(peer.socket, peer.local, peer.localPort);
        if constexpr (secure) {
          peer.session = httplib::tls::create_session(this->tls_context(), peer.socket);
          httplib::tls::TlsError error;
          if (!peer.session || !httplib::tls::accept_nonblocking(
              peer.session, peer.socket, this->read_timeout_sec_, this->read_timeout_usec_, &error))
            return false;
          peer.handshakeDone = true;
          peer.stream = std::make_unique<httplib::detail::SSLSocketStream>(
              peer.socket, peer.session, this->read_timeout_sec_, this->read_timeout_usec_,
              this->write_timeout_sec_, this->write_timeout_usec_);
          // The handshake alone is not a request.
          return true;
        } else {
          peer.stream = std::make_unique<httplib::detail::SocketStream>(
              peer.socket, this->read_timeout_sec_, this->read_timeout_usec_,
              this->write_timeout_sec_, this->write_timeout_usec_);
        }
      }
      const bool last = ++peer.served >= this->keep_alive_max_count_;
      bool closed = false, upgraded = false;
      const bool ok = this->process_request(*peer.stream,peer.remote,peer.remotePort,
          peer.local,peer.localPort,last,closed,
          [&](httplib::Request &req){ if constexpr (secure) req.ssl = peer.session; },
          &upgraded, secure ? nullptr : &peer.handedOff);
      return ok && !closed && !last && !upgraded && !peer.handedOff;
    });
  }
public:
  template<class... Args>
  Server(Stats &stats, size_t limit, size_t workers, size_t backlog, int seconds, Args... args)
      : Base(args...) {
    this->new_task_queue = [this, &stats, limit, workers, backlog, seconds] {
      return new Queue(stats, limit, workers, backlog, seconds,
                       [this](Connection &peer){ return serve(peer); });
    };
  }
};
} // namespace nexrt::http_queue
