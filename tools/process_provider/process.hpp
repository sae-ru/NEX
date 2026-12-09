#pragma once

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <fcntl.h>
#include <mutex>
#include <optional>
#include <poll.h>
#include <span>
#include <spawn.h>
#include <string>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
#include <utility>
#include <vector>

namespace nexprocess {

struct Error {
  const char *code;
  const char *message;
};

class Descriptor {
  int fd = -1;
public:
  explicit Descriptor(int value = -1) : fd(value) {}
  ~Descriptor() { reset(); }
  Descriptor(Descriptor &&other) noexcept : fd(std::exchange(other.fd, -1)) {}
  Descriptor &operator=(Descriptor &&other) noexcept {
    std::swap(fd, other.fd);
    return *this;
  }
  int get() const { return fd; }
  void reset() { if (fd >= 0) ::close(std::exchange(fd, -1)); }
};

inline std::array<Descriptor, 2> channel() {
  int descriptors[2];
#ifdef __linux__
  constexpr auto socketType = SOCK_STREAM | SOCK_CLOEXEC;
#else
  constexpr auto socketType = SOCK_STREAM;
#endif
  if (::socketpair(AF_UNIX, socketType, 0, descriptors))
    throw Error{"E_PROCESS_START", "cannot allocate a process stream"};
  std::array<Descriptor, 2> original{Descriptor(descriptors[0]), Descriptor(descriptors[1])};
  std::array<Descriptor, 2> result{
    Descriptor(::fcntl(original[0].get(), F_DUPFD_CLOEXEC, 3)),
    Descriptor(::fcntl(original[1].get(), F_DUPFD_CLOEXEC, 3))
  };
  if (result[0].get() < 0 || result[1].get() < 0 ||
      ::fcntl(result[0].get(), F_SETFL, O_NONBLOCK) < 0)
    throw Error{"E_PROCESS_START", "cannot configure a process stream"};
#ifdef __APPLE__
  const int yes = 1;
  if (::setsockopt(result[0].get(), SOL_SOCKET, SO_NOSIGPIPE, &yes, sizeof(yes)))
    throw Error{"E_PROCESS_START", "cannot configure process stream writes"};
#endif
  return result;
}

struct OutputChunk {
  std::vector<uint8_t> data;
  bool stderrStream = false;
  bool done = false;
};

struct Deadline {
  using Clock = std::chrono::steady_clock;
  Clock::time_point end;
  explicit Deadline(int64_t milliseconds) {
    if (milliseconds < 1 || milliseconds > 60000)
      throw Error{"E_PROCESS_LIMIT", "timeout must be in 1..60000 milliseconds"};
    end = Clock::now() + std::chrono::milliseconds(milliseconds);
  }
  int interval() const {
    const auto left = std::chrono::ceil<std::chrono::milliseconds>(end - Clock::now()).count();
    if (left <= 0) throw Error{"E_PROCESS_TIMEOUT", "process operation exceeded its deadline"};
    return int(std::min<int64_t>(left, 20));
  }
};

class Child {
  struct Endpoint { Descriptor fd; std::timed_mutex mutex; };
  std::array<Endpoint, 3> streams;
  bool preferError = false;
  std::mutex lifecycle;
  pid_t pid = -1;
  std::optional<int64_t> status;

  void finish(bool stop) {
    if (status) return;
    // Observe exit without reaping, so the process-group ID remains reserved
    // until every remaining member has received the stop signal.
    if (!stop) {
      siginfo_t info{};
      int found;
      do found = ::waitid(P_PID, id_t(pid), &info, WEXITED | WNOHANG | WNOWAIT);
      while (found < 0 && errno == EINTR);
      if (found < 0) throw Error{"E_PROCESS_WAIT", "cannot observe child exit"};
      if (!info.si_pid) return;
    }
    ::kill(-pid, SIGKILL);
    if (stop) ::kill(pid, SIGKILL);
    int result = 0;
    pid_t found;
    do found = ::waitpid(pid, &result, 0); while (found < 0 && errno == EINTR);
    if (found != pid) throw Error{"E_PROCESS_WAIT", "cannot reap child process"};
    status = WIFEXITED(result) ? WEXITSTATUS(result) : 128 + WTERMSIG(result);
  }

  template<class Check>
  static std::unique_lock<std::timed_mutex> acquire(Endpoint &stream, Deadline &deadline, Check check) {
    std::unique_lock lock(stream.mutex, std::defer_lock);
    do check(); while (!lock.try_lock_for(std::chrono::milliseconds(deadline.interval())));
    return lock;
  }

  template<class Check>
  static void ready(std::span<pollfd> items, Deadline &deadline, Check check) {
    for (;;) {
      check();
      const int count = ::poll(items.data(), items.size(), deadline.interval());
      if (count > 0) {
        for (const auto &item : items)
          if (item.revents & POLLNVAL) throw Error{"E_PROCESS_IO", "process stream is unavailable"};
        return;
      }
      if (count < 0 && errno != EINTR) throw Error{"E_PROCESS_IO", "cannot poll a process stream"};
    }
  }

  static bool receive(Endpoint &stream, std::vector<uint8_t> &data) {
    const auto count = ::recv(stream.fd.get(), data.data(), data.size(), 0);
    if (count < 0 && (errno == EINTR || errno == EAGAIN)) return false;
    if (count < 0) throw Error{"E_PROCESS_IO", "cannot read child output"};
    data.resize(size_t(count));
    if (!count) stream.fd.reset();
    return true;
  }

public:
  Child(const std::string &path, std::vector<std::string> arguments) {
    auto input = channel(), output = channel(), errors = channel();
    struct Attributes {
      posix_spawnattr_t attr;
      Attributes() { if (posix_spawnattr_init(&attr)) throw Error{"E_PROCESS_START", "cannot configure child"}; }
      ~Attributes() { posix_spawnattr_destroy(&attr); }
    } attributes;
    struct Actions {
      posix_spawn_file_actions_t actions;
      Actions() { if (posix_spawn_file_actions_init(&actions)) throw Error{"E_PROCESS_START", "cannot configure child streams"}; }
      ~Actions() { posix_spawn_file_actions_destroy(&actions); }
    } actions;
    short flags = POSIX_SPAWN_SETPGROUP;
#ifdef POSIX_SPAWN_CLOEXEC_DEFAULT
    flags |= POSIX_SPAWN_CLOEXEC_DEFAULT;
#endif
    if (posix_spawnattr_setpgroup(&attributes.attr, 0) ||
        posix_spawnattr_setflags(&attributes.attr, flags) ||
        posix_spawn_file_actions_adddup2(&actions.actions, input[1].get(), STDIN_FILENO) ||
        posix_spawn_file_actions_adddup2(&actions.actions, output[1].get(), STDOUT_FILENO) ||
        posix_spawn_file_actions_adddup2(&actions.actions, errors[1].get(), STDERR_FILENO))
      throw Error{"E_PROCESS_START", "cannot configure child streams or process group"};
    std::vector<char *> argv;
    argv.push_back(const_cast<char *>(path.c_str()));
    for (auto &arg : arguments) argv.push_back(arg.data());
    argv.push_back(nullptr);
    char *environment[]{nullptr};
    if (const auto failed = ::posix_spawn(&pid, path.c_str(), &actions.actions,
                                          &attributes.attr, argv.data(), environment); failed)
      throw Error{"E_PROCESS_START", "cannot start the granted executable"};
    streams[0].fd = std::move(input[0]);
    streams[1].fd = std::move(output[0]);
    streams[2].fd = std::move(errors[0]);
  }
  ~Child() {
    try { finish(true); } catch (const Error &) {}
  }

  template<class Check>
  std::vector<uint8_t> read(bool stderrStream, size_t maximum, Deadline deadline, Check check) {
    auto &stream = streams[stderrStream ? 2 : 1];
    auto lock = acquire(stream, deadline, check);
    if (stream.fd.get() < 0) return {};
    std::vector<uint8_t> data(maximum);
    pollfd item{stream.fd.get(), POLLIN, 0};
    do ready({&item, 1}, deadline, check); while (!receive(stream, data));
    return data;
  }

  template<class Check>
  OutputChunk readOutput(size_t maximum, Deadline deadline, Check check) {
    auto stdoutLock = acquire(streams[1], deadline, check);
    auto stderrLock = acquire(streams[2], deadline, check);
    std::vector<uint8_t> data(maximum);
    while (streams[1].fd.get() >= 0 || streams[2].fd.get() >= 0) {
      std::array<pollfd, 2> items{{{streams[1].fd.get(), POLLIN, 0}, {streams[2].fd.get(), POLLIN, 0}}};
      ready(items, deadline, check);
      const bool stderrStream = items[1].revents && (preferError || !items[0].revents);
      if (!receive(streams[stderrStream ? 2 : 1], data)) continue;
      if (!data.empty()) {
        preferError = !stderrStream;
        return {std::move(data), stderrStream, false};
      }
      data.resize(maximum);
    }
    return {{}, false, true};
  }

  template<class Check>
  int64_t write(std::span<const uint8_t> data, Deadline deadline, Check check) {
    auto &stream = streams[0];
    auto lock = acquire(stream, deadline, check);
    if (stream.fd.get() < 0) throw Error{"E_PROCESS_CLOSED", "child input is closed"};
    for (;;) {
      pollfd item{stream.fd.get(), POLLOUT, 0};
      ready({&item, 1}, deadline, check);
#ifdef MSG_NOSIGNAL
      constexpr int flags = MSG_NOSIGNAL;
#else
      constexpr int flags = 0;
#endif
      const auto count = ::send(stream.fd.get(), data.data(), data.size(), flags);
      if (count >= 0) return count;
      if (errno == EPIPE || errno == ECONNRESET) throw Error{"E_PROCESS_CLOSED", "child input is closed"};
      if (errno != EINTR && errno != EAGAIN) throw Error{"E_PROCESS_IO", "cannot write child input"};
    }
  }

  template<class Check>
  bool closeInput(Deadline deadline, Check check) {
    auto &stream = streams[0];
    auto lock = acquire(stream, deadline, check);
    const bool open = stream.fd.get() >= 0;
    stream.fd.reset();
    return open;
  }

  template<class Check>
  int64_t wait(bool stop, Deadline deadline, Check check) {
    for (;;) {
      check();
      {
        std::lock_guard lock(lifecycle);
        finish(stop);
        if (status) return *status;
      }
      ::poll(nullptr, 0, deadline.interval());
    }
  }
};

} // namespace nexprocess
