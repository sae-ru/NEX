#pragma once

#include "nex_http_media_probe.h"
#include <condition_variable>
#include <deque>
#include <sys/resource.h>
#include <sys/wait.h>
#ifdef __APPLE__
#include <libproc.h>
#elif defined(__linux__)
#include <sys/syscall.h>
#endif

namespace nexrt::http_files {

enum class MediaKind { Thumbnail, Mp4, BrowserVideo, BrowserAudio };

struct MediaJob {
  std::string id, owner, state, output, error;
  std::string publicSource{};
  std::optional<PublicDerivative> derivative{};
};

class Media {
  struct Work {
    std::string id, owner, inputFormat, publicSource;
    OpenFile input;
    MediaKind kind;
    std::optional<PublicDerivative> derivative;
  };

  Store &store;
  const std::string executable;
  const unsigned timeout;
  std::mutex mutex;
  std::condition_variable_any ready;
  std::deque<Work> queue;
  std::map<std::string, MediaJob> jobs;
  std::jthread worker;

  static constexpr rlim_t memoryLimit = 512ULL * 1024 * 1024;
  static constexpr rlim_t outputLimit = 512ULL * 1024 * 1024;

  static std::string inputFormat(const std::string &name, MediaKind kind) {
    const auto dot = name.rfind('.');
    auto extension = dot == std::string::npos ? "" : name.substr(dot + 1);
    std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char c) {
      return char(std::tolower(c));
    });
    if (extension == "avi") return "avi";
    if (extension == "mkv" || extension == "webm") return "matroska";
    if (extension == "mp4" || extension == "mov") return "mov";
    if (kind == MediaKind::BrowserAudio) {
      if (extension == "m4a") return "mov";
      if (extension == "wav" || extension == "flac" || extension == "mp3" ||
          extension == "ogg" || extension == "aac") return extension;
      if (extension == "oga" || extension == "opus") return "ogg";
    }
    throw Failure{415, "UNSUPPORTED_MEDIA"};
  }

  static void closeExtraDescriptors(int upper) {
#if defined(__linux__) && defined(SYS_close_range)
    if (::syscall(SYS_close_range, 3u, ~0u, 0u) == 0) return;
    for (int fd = 3; fd < upper; ++fd) ::close(fd);
#else
    for (int fd = 3; fd < upper; ++fd) ::close(fd);
#endif
  }

  static bool memoryExceeded(pid_t child) {
#ifdef __APPLE__
    struct proc_taskinfo info{};
    return ::proc_pidinfo(child, PROC_PIDTASKINFO, 0, &info, sizeof(info)) == sizeof(info) &&
      info.pti_resident_size > memoryLimit;
#else
    (void)child;
    return false;
#endif
  }

  void run(const Work &work, const Store::Batch &staging, std::stop_token stop) const {
    const bool browser = work.kind == MediaKind::BrowserVideo || work.kind == MediaKind::BrowserAudio;
    const bool audio = work.kind == MediaKind::BrowserAudio;
    std::vector<std::string> arguments{executable, "-nostdin", "-hide_banner", "-loglevel", "error",
      "-y", "-max_alloc", "67108864", "-filter_threads", "1", "-protocol_whitelist", "fd",
      "-threads", "1", "-f", work.inputFormat, "-i", "fd:", "-map", audio ? "0:a:0" : "0:v:0",
      "-sn", "-dn", "-map_metadata", "-1", "-map_chapters", "-1", "-threads", "1"};
    if (work.kind == MediaKind::Thumbnail) {
      arguments.insert(arguments.end(), {"-an", "-frames:v", "1", "-vf", "scale=320:-2",
        "-c:v", "mjpeg", "-f", "mjpeg", "fd:"});
    } else if (browser) {
      if (audio) arguments.emplace_back("-vn");
      else arguments.insert(arguments.end(), {"-map", "0:a:0?", "-c:v", "libx264", "-preset", "veryfast",
        "-crf", "23", "-vf", "pad=ceil(iw/2)*2:ceil(ih/2)*2", "-pix_fmt", "yuv420p"});
      // faststart reopens the muxer's output for a second pass. Only this
      // output uses the file protocol, within the private staging directory.
      arguments.insert(arguments.end(), {"-c:a", "aac", "-movflags", "+faststart",
        "-protocol_whitelist", "file", "-f", "mp4", staging.outputName()});
    } else {
      arguments.insert(arguments.end(), {"-map", "0:a:0?", "-c:v", "mpeg4", "-q:v", "4",
        "-pix_fmt", "yuv420p", "-c:a", "aac", "-movflags", "frag_keyframe+empty_moov+default_base_moof",
        "-f", "mp4", "fd:"});
    }
    std::vector<char *> argv;
    for (auto &text : arguments) argv.push_back(text.data());
    argv.push_back(nullptr);
    char *const environment[]{nullptr};
    const auto bin = executable.c_str();
    const auto setup = argv.data();
    const int upper = ::getdtablesize();
    Descriptor inputFd(::fcntl(work.input.fd.get(), F_DUPFD_CLOEXEC, 3));
    Descriptor outputFd(::fcntl(staging.outputDescriptor(), F_DUPFD_CLOEXEC, 3));
    Descriptor nullFd(::open("/dev/null", O_WRONLY | O_CLOEXEC));
    if (inputFd.get() < 0 || outputFd.get() < 0 || nullFd.get() < 0)
      throw Failure{500, "MEDIA_LAUNCH"};
    const int in = inputFd.get(), out = outputFd.get(), errors = nullFd.get();
    const int directory = staging.outputDirectory();
    const rlimit cpu{timeout, timeout + 1}, bytes{outputLimit, outputLimit}, core{0, 0};
#ifdef __linux__
    const rlimit memory{memoryLimit, memoryLimit};
#endif
    const auto child = ::fork();
    if (child < 0) throw Failure{500, "MEDIA_LAUNCH"};
    if (!child) {
      if (::setpgid(0, 0) || (browser && ::fchdir(directory)) || ::dup2(in, STDIN_FILENO) < 0 ||
          ::dup2(out, STDOUT_FILENO) < 0 || ::dup2(errors, STDERR_FILENO) < 0 ||
          ::setrlimit(RLIMIT_CPU, &cpu) || ::setrlimit(RLIMIT_FSIZE, &bytes) ||
          ::setrlimit(RLIMIT_CORE, &core)
#ifdef __linux__
          || ::setrlimit(RLIMIT_AS, &memory)
#endif
          ) ::_exit(126);
      closeExtraDescriptors(upper);
      ::execve(bin, setup, environment);
      ::_exit(127);
    }
    ::setpgid(child, child);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(timeout);
    int status = 0;
    for (;;) {
      const auto result = ::waitpid(child, &status, WNOHANG);
      if (result == child) break;
      if (result < 0 && errno != EINTR) throw Failure{500, "MEDIA_LAUNCH"};
      const bool exceeded = memoryExceeded(child);
      if (stop.stop_requested() || exceeded || std::chrono::steady_clock::now() >= deadline) {
        ::kill(-child, SIGKILL);
        ::kill(child, SIGKILL);
        while (::waitpid(child, &status, 0) < 0 && errno == EINTR) {}
        throw Failure{503, exceeded ? "MEDIA_MEMORY" : stop.stop_requested() ?
                                      "MEDIA_CANCELLED" : "MEDIA_TIMEOUT"};
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) throw Failure{422, "MEDIA_FAILED"};
  }

  void loop(std::stop_token stop) {
    while (!stop.stop_requested()) {
      std::optional<Work> work;
      {
        std::unique_lock lock(mutex);
        if (!ready.wait(lock, stop, [&] { return !queue.empty(); }) || stop.stop_requested()) return;
        work.emplace(std::move(queue.front()));
        queue.pop_front();
        jobs.at(work->id).state = "running";
      }
      std::string output, code;
      try {
        Store::Batch staging(store);
        const bool thumbnail = work->kind == MediaKind::Thumbnail;
        const bool audio = work->kind == MediaKind::BrowserAudio;
        const auto extension = thumbnail ? ".jpg" : audio ? ".m4a" : ".mp4";
        auto name = work->input.name;
        const auto dot = name.rfind('.');
        if (dot != std::string::npos) name.resize(dot);
        // Output names are display metadata. Avoid cutting a UTF-8 scalar.
        if (name.size() > 230) name = "video";
        staging.part("", name + extension, thumbnail ? "image/jpeg" : audio ? "audio/mp4" : "video/mp4", true);
        run(*work, staging, stop);
        staging.sealOutput(!work->derivative);
        if (work->derivative) {
          staging.publishPublicDerivative(work->publicSource, *work->derivative);
        } else {
          output = staging.parts().front().id;
          staging.publish(work->owner);
        }
      } catch (const Failure &failure) { code = failure.code; }
      catch (const std::exception &) { code = "MEDIA_FAILED"; }
      std::lock_guard lock(mutex);
      auto &job = jobs.at(work->id);
      job.state = code.empty() ? "complete" : "failed";
      if (code.empty()) job.output = std::move(output);
      job.error = std::move(code);
    }
  }

  std::string enqueue(OpenFile input, std::string format, MediaKind kind,
                      const std::string &owner, const std::string &publicSource = "",
                      std::optional<PublicDerivative> derivative = std::nullopt) {
    if (queue.size() >= 8) throw Failure{503, "MEDIA_QUEUE_FULL"};
    if (jobs.size() >= 64) {
      auto retired = std::find_if(jobs.begin(), jobs.end(), [](const auto &item) {
        return item.second.state == "complete" || item.second.state == "failed";
      });
      if (retired != jobs.end()) jobs.erase(retired);
    }
    auto id = randomId();
    if (!jobs.emplace(id, MediaJob{id, owner, "queued", "", "", publicSource, derivative}).second)
      throw Failure{503, "MEDIA_QUEUE_FULL"};
    try { queue.push_back({id, owner, std::move(format), publicSource, std::move(input), kind, derivative}); }
    catch (...) { jobs.erase(id); throw; }
    ready.notify_one();
    return id;
  }

public:
  struct PublicMedia {
    std::optional<OpenFile> file;
    std::string job;
  };

  Media(Store &store, std::string executable, unsigned timeout)
      : store(store), executable(std::move(executable)), timeout(timeout),
        worker([this](std::stop_token stop) { loop(stop); }) {}

  std::string submit(const std::string &object, const std::string &owner, MediaKind kind) {
    auto input = store.open(object, &owner);
    auto format = inputFormat(input.name, kind);
    std::lock_guard lock(mutex);
    return enqueue(std::move(input), std::move(format), kind, owner);
  }

  PublicMedia preparePublic(const std::string &source, OpenFile input, const char *format,
                            PublicDerivative derivative, bool start) {
    std::lock_guard lock(mutex);
    if (auto file = store.openPublicDerivative(source, derivative)) return {std::move(file), {}};
    for (const auto &[id, job] : jobs) {
      if (job.publicSource != source || job.derivative != derivative) continue;
      if (job.state == "queued" || job.state == "running") return {{}, id};
      // Retain a failed attempt while it is in the bounded job history.
      // A publication that raced with unlisting is safe to retry.
      if (job.state == "failed" && job.error != "NOT_FOUND")
        throw Failure{422, "MEDIA_FAILED"};
    }
    if (!start) return {};
    const auto kind = derivative == PublicDerivative::Thumbnail ? MediaKind::Thumbnail : MediaKind::BrowserVideo;
    return {{}, enqueue(std::move(input), format, kind, "", source, derivative)};
  }

  std::vector<MediaJob> list(const std::string &owner) {
    std::lock_guard lock(mutex);
    std::vector<MediaJob> result;
    for (const auto &[id, job] : jobs) if (job.publicSource.empty() && job.owner == owner) result.push_back(job);
    return result;
  }
};

} // namespace nexrt::http_files
