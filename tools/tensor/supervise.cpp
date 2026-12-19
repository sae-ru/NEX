// One bounded job per child. The parent never loads a native provider.
#include <algorithm>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
using Text = std::wstring;
#define LIT(x) L##x
#else
#include <cerrno>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char **environ;
using Text = std::string;
#define LIT(x) x
#endif
using namespace std::chrono_literals;
static volatile std::sig_atomic_t stopped = 0;
static void stop(int) { stopped = 1; }
using Clock = std::chrono::steady_clock;
struct Exit {
  int status;
  bool timed = false;
};
#ifdef _WIN32
// Inverse of the Microsoft CRT argv quoting rules, including trailing slashes.
static Text quote(const Text &s) {
  Text out = L"\"";
  size_t slashes = 0;
  for (auto c : s) {
    if (c == L'\\') {
      ++slashes;
      continue;
    }
    out.append(c == L'"' ? slashes * 2 + 1 : slashes, L'\\');
    slashes = 0;
    out += c;
  }
  out.append(slashes * 2, L'\\');
  return out + L"\"";
}
struct Handle {
  HANDLE value;
  ~Handle() {
    if (value)
      CloseHandle(value);
  }
};
static Exit run(wchar_t **args, int timeout) {
  Text command;
  for (auto p = args; *p; ++p) {
    if (!command.empty())
      command += L" ";
    command += quote(*p);
  }
  Handle job{CreateJobObjectW(nullptr, nullptr)};
  JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
  limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
  if (!job.value ||
      !SetInformationJobObject(job.value, JobObjectExtendedLimitInformation,
                               &limits, sizeof limits))
    return {125};
  STARTUPINFOW startup{};
  startup.cb = sizeof startup;
  PROCESS_INFORMATION info{};
  if (!CreateProcessW(args[0], command.data(), nullptr, nullptr, TRUE,
                      CREATE_SUSPENDED, nullptr, nullptr, &startup, &info))
    return {125};
  Handle process{info.hProcess}, thread{info.hThread};
  if (!AssignProcessToJobObject(job.value, process.value) ||
      ResumeThread(thread.value) == DWORD(-1)) {
    TerminateProcess(process.value, 125);
    WaitForSingleObject(process.value, INFINITE);
    return {125};
  }
  auto deadline = Clock::now() + std::chrono::milliseconds(timeout);
  while (!stopped) {
    auto left =
        std::chrono::ceil<std::chrono::milliseconds>(deadline - Clock::now());
    auto status = WaitForSingleObject(
        process.value, DWORD(std::clamp<long long>(left.count(), 0, 10)));
    if (status == WAIT_OBJECT_0) {
      DWORD result;
      if (!GetExitCodeProcess(process.value, &result))
        return {125};
      return {result < 256 ? int(result) : 1};
    }
    if (status != WAIT_TIMEOUT)
      return {125};
    if (Clock::now() >= deadline)
      break;
  }
  if (!TerminateJobObject(job.value, 124))
    return {125};
  WaitForSingleObject(process.value, INFINITE);
  return stopped ? Exit{130} : Exit{124, true};
}
int wmain(int argc, wchar_t **argv) {
#else
static Exit run(char **args, int timeout) {
  posix_spawnattr_t attr;
  if (posix_spawnattr_init(&attr))
    return {125};
  pid_t child;
  int fail = posix_spawnattr_setpgroup(&attr, 0) ||
             posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETPGROUP) ||
             posix_spawn(&child, args[0], nullptr, &attr, args, environ);
  posix_spawnattr_destroy(&attr);
  if (fail)
    return {125};
  auto deadline = Clock::now() + std::chrono::milliseconds(timeout);
  for (;;) {
    int status;
    auto rc = waitpid(child, &status, WNOHANG);
    if (rc == child) {
      // A job must not leave background subprocesses running.
      kill(-child, SIGKILL);
      return {WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status)};
    }
    if (rc < 0 && errno != EINTR)
      return {125};
    if (stopped || Clock::now() >= deadline) {
      kill(-child, SIGKILL);
      kill(child, SIGKILL);
      while (waitpid(child, &status, 0) < 0)
        if (errno != EINTR)
          return {125};
      return stopped ? Exit{130} : Exit{124, true};
    }
    std::this_thread::sleep_for(2ms);
  }
}
int main(int argc, char **argv) {
#endif
  int timeout = 0, restarts = 0, backoff = 100;
  int index = 1;
  while (index < argc && Text(argv[index]) != LIT("--")) {
    Text key = argv[index++];
    if (index == argc)
      return 2;
    Text number = argv[index++];
    if (number.empty() || number.size() > 8 ||
        number.find_first_not_of(LIT("0123456789")) != Text::npos)
      return 2;
    int n = std::stoi(number);
    if (key == LIT("--timeout-ms"))
      timeout = n;
    else if (key == LIT("--restarts"))
      restarts = n;
    else if (key == LIT("--backoff-ms"))
      backoff = n;
    else
      return 2;
  }
  if (++index >= argc || !timeout || timeout > 86400000 || restarts > 10 ||
      backoff > 60000) {
    std::fprintf(stderr, "nex-supervise --timeout-ms N [--restarts 0..10] "
                         "[--backoff-ms N] -- PATH [ARGS...]\n");
    return 2;
  }
  std::signal(SIGINT, stop);
  std::signal(SIGTERM, stop);
  for (int attempt = 0; !stopped; ++attempt) {
    auto result = run(argv + index, timeout);
    std::fprintf(stderr, "{\"attempt\":%d,\"exit\":%d,\"timeout\":%s}\n",
                 attempt + 1, result.status, result.timed ? "true" : "false");
    if (!result.status || attempt == restarts || result.status == 125 ||
        result.status == 130)
      return result.status;
    auto retry = Clock::now() + std::chrono::milliseconds(backoff);
    while (!stopped && Clock::now() < retry)
      std::this_thread::sleep_for(2ms);
  }
  return 130;
}
