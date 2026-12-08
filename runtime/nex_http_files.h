#pragma once

// Included by the native HTTP host after httplib declarations.
#include "nex_files.h"
#include "nex_http_catalog.h"
#include <dirent.h>
#include <sys/file.h>
#include <openssl/rand.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <span>
#include <set>

namespace nexrt::http_files {

inline constexpr std::string_view directoryName = ".nex-http-uploads";
inline constexpr size_t maxFiles = 32;
inline constexpr size_t maxMultipartFields = 64;
inline constexpr size_t maxParts = maxFiles + maxMultipartFields;
inline constexpr size_t maxRemoval = 100;
inline constexpr size_t chunkSize = 64 * 1024;

struct Failure : std::exception {
  int status;
  const char *code;
  Failure(int status, const char *code) : status(status), code(code) {}
  const char *what() const noexcept override { return code; }
};

class Descriptor {
  int fd = -1;
public:
  explicit Descriptor(int fd = -1) : fd(fd) {}
  ~Descriptor() { if (fd >= 0) ::close(fd); }
  Descriptor(const Descriptor &) = delete;
  Descriptor &operator=(const Descriptor &) = delete;
  Descriptor(Descriptor &&other) noexcept : fd(std::exchange(other.fd, -1)) {}
  Descriptor &operator=(Descriptor &&other) noexcept {
    std::swap(fd, other.fd);
    return *this;
  }
  int get() const { return fd; }
  int release() { return std::exchange(fd, -1); }
};

inline bool safeName(const std::string &name) {
  if (name.empty() || name.size() > 255 || name == "." || name == "..") return false;
  for (unsigned char c : name)
    if (c < 32 || c == 127 || c == '/' || c == '\\') return false;
  try { unicodeOffsets(name, false); }
  catch (const DataError &) { return false; }
  return true;
}

inline void writeAll(int fd, std::span<const char> data) {
  while (!data.empty()) {
    const auto n = ::write(fd, data.data(), data.size());
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) throw Failure{500, "E_UPLOAD_WRITE"};
    data = data.subspan(size_t(n));
  }
}

inline Descriptor openFresh(int dir, const std::string &name) {
  Descriptor fd(::openat(dir, name.c_str(), O_WRONLY | O_CREAT | O_EXCL |
                         O_NOFOLLOW | O_CLOEXEC, 0600));
  if (fd.get() < 0) throw Failure{500, "E_UPLOAD_CREATE"};
  return fd;
}

inline Descriptor openRegular(int dir, const std::string &name, size_t &size) {
  Descriptor fd(::openat(dir, name.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK));
  struct stat info{};
  if (fd.get() < 0 || ::fstat(fd.get(), &info) || !S_ISREG(info.st_mode) ||
      info.st_size < 0 || uintmax_t(info.st_size) > SIZE_MAX)
    throw Failure{404, "NOT_FOUND"};
  size = size_t(info.st_size);
  return fd;
}

inline size_t readAt(int fd, std::span<char> data, size_t offset) {
  ssize_t n;
  do { n = ::pread(fd, data.data(), data.size(), off_t(offset)); } while (n < 0 && errno == EINTR);
  return n > 0 ? size_t(n) : 0;
}

inline std::string randomId() {
  std::array<unsigned char, 16> bytes{};
  if (RAND_bytes(bytes.data(), int(bytes.size())) != 1) throw Failure{500, "E_UPLOAD_ID"};
  constexpr std::string_view hex = "0123456789abcdef";
  std::string result;
  result.reserve(32);
  for (auto byte : bytes) {
    result.push_back(hex[byte >> 4]);
    result.push_back(hex[byte & 15]);
  }
  return result;
}

struct Part {
  std::string field, filename, contentType, path, id;
  size_t size = 0;
  bool file = false;
  std::string sha256;
};

enum class PublicDerivative { BrowserVideo, Thumbnail };

struct OpenFile {
  Descriptor fd;
  size_t size;
  std::string name;
};

inline bool parseSize(std::string_view text, size_t &size) {
  const auto parsed = std::from_chars(text.data(), text.data() + text.size(), size);
  return parsed.ec == std::errc() && parsed.ptr == text.data() + text.size();
}

inline bool parseRangeOffset(std::string_view text, size_t &offset) {
  const auto parsed = std::from_chars(text.data(), text.data() + text.size(), offset);
  if (parsed.ptr != text.data() + text.size()) return false;
  if (parsed.ec == std::errc::result_out_of_range) {
    offset = SIZE_MAX;
    return true;
  }
  return parsed.ec == std::errc();
}

class Digest {
  std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> context{EVP_MD_CTX_new(), EVP_MD_CTX_free};
public:
  Digest() {
    if (!context || EVP_DigestInit_ex(context.get(), EVP_sha256(), nullptr) != 1)
      throw Failure{500, "E_UPLOAD_DIGEST"};
  }
  void append(std::span<const char> bytes) {
    if (EVP_DigestUpdate(context.get(), bytes.data(), bytes.size()) != 1)
      throw Failure{500, "E_UPLOAD_DIGEST"};
  }
  std::string finish() {
    std::array<unsigned char, 32> bytes{};
    unsigned int size = 0;
    if (EVP_DigestFinal_ex(context.get(), bytes.data(), &size) != 1 || size != bytes.size())
      throw Failure{500, "E_UPLOAD_DIGEST"};
    constexpr std::string_view hex = "0123456789abcdef";
    std::string hash;
    for (auto byte : bytes) { hash.push_back(hex[byte >> 4]); hash.push_back(hex[byte & 15]); }
    return hash;
  }
};

inline std::string fileDigest(int fd, size_t size) {
  Digest digest;
  std::array<char, chunkSize> buffer;
  for (size_t offset = 0; offset < size; ) {
    auto count = readAt(fd, std::span(buffer).first(std::min(size - offset, buffer.size())), offset);
    if (!count) throw Failure{500, "E_UPLOAD_DIGEST"};
    digest.append(std::span(buffer).first(count));
    offset += count;
  }
  return digest.finish();
}

class Store {
  Descriptor root, uploads;
  std::mutex objects;
  std::unique_ptr<Catalog> catalog;
  static constexpr auto ready = ".ready";

  static std::string partName(size_t index) { return std::to_string(index) + ".data"; }
  static std::string derivativeFile(size_t index, PublicDerivative kind) {
    return std::to_string(index) + (kind == PublicDerivative::Thumbnail ? ".preview.jpg" : ".browser-h264.mp4");
  }

  static void removeDerivatives(int directory, size_t index) {
    for (const auto kind : {PublicDerivative::BrowserVideo, PublicDerivative::Thumbnail})
      ::unlinkat(directory, derivativeFile(index, kind).c_str(), 0);
  }
  static std::string nameFile(size_t index) { return std::to_string(index) + ".name"; }
  static bool batchKey(std::string_view key) {
    return key.size() == 32 && key.find_first_not_of("0123456789abcdef") == std::string_view::npos;
  }

  std::string catalogKey() {
    constexpr auto keyFile = ".catalog-key";
    constexpr auto temporary = ".catalog-key.new";
    try {
      size_t size = 0;
      auto fd = openRegular(uploads.get(), keyFile, size);
      std::string key(32, '\0');
      if (size != key.size() || readAt(fd.get(), key, 0) != size || !batchKey(key))
        throw std::runtime_error("invalid file catalog identifier");
      return key;
    } catch (const Failure &) {
      struct stat info{};
      if (!::fstatat(uploads.get(), keyFile, &info, AT_SYMLINK_NOFOLLOW) || errno != ENOENT)
        throw std::runtime_error("invalid file catalog identifier");
    }
    ::unlinkat(uploads.get(), temporary, 0);
    auto fd = openFresh(uploads.get(), temporary);
    auto key = randomId();
    writeAll(fd.get(), key);
    if (::fsync(fd.get()) ||
        ::renameat(uploads.get(), temporary, uploads.get(), keyFile) || ::fsync(uploads.get()))
      throw std::runtime_error("cannot persist file catalog identifier");
    return key;
  }

  Descriptor openBatch(const std::string &batch) const {
    if (!batchKey(batch)) throw Failure{404, "NOT_FOUND"};
    Descriptor dir(::openat(uploads.get(), batch.c_str(), O_RDONLY | O_DIRECTORY |
                           O_NOFOLLOW | O_CLOEXEC));
    if (dir.get() < 0) throw Failure{404, "NOT_FOUND"};
    return dir;
  }

  Descriptor objectDirectory(const std::string &id, size_t &index, std::string &batch) const {
    if (id.size() < 34 || id.size() > 35 || id[32] != '-')
      throw Failure{404, "NOT_FOUND"};
    batch = id.substr(0, 32);
    if (!parseSize(std::string_view(id).substr(33), index) || index >= maxParts ||
        id.substr(33) != std::to_string(index)) throw Failure{404, "NOT_FOUND"};
    return openBatch(batch);
  }

  static std::optional<Object> previousObject(int dir, const std::string &id, size_t index) {
    try {
      size_t size = 0, metadata = 0;
      auto fd = openRegular(dir, partName(index), size);
      auto nameFd = openRegular(dir, nameFile(index), metadata);
      if (metadata > 255) return {};
      std::string name(metadata, '\0');
      if (readAt(nameFd.get(), name, 0) != metadata || !safeName(name)) return {};
      return Object{id, name, "application/octet-stream", fileDigest(fd.get(), size), "", int64_t(size)};
    } catch (const Failure &failure) {
      if (failure.status != 404) throw;
      return {};
    }
  }

  void recover() {
    // The process holds the root lock. No request can be staging concurrently.
    const bool migrate = !catalog->initialized();
    auto scan = Descriptor(::fcntl(uploads.get(), F_DUPFD_CLOEXEC, 0));
    auto *dir = ::fdopendir(scan.get());
    if (!dir) throw std::runtime_error("cannot scan file catalog");
    // fdopendir now owns the descriptor.
    scan.release();
    std::unique_ptr<DIR, decltype(&::closedir)> listing(dir, ::closedir);
    for (;;) {
      errno = 0;
      auto *entry = ::readdir(dir);
      if (!entry) {
        if (errno) throw std::runtime_error("cannot scan file catalog");
        break;
      }
      std::string batch = entry->d_name;
      if (!batchKey(batch)) continue;
      Descriptor batchDir;
      try { batchDir = openBatch(batch); }
      catch (const Failure &) { continue; }
      struct stat info{};
      const bool previous = migrate &&
        !::fstatat(batchDir.get(), ready, &info, AT_SYMLINK_NOFOLLOW) && S_ISREG(info.st_mode);
      size_t retained = 0;
      for (size_t i = 0; i < maxParts; ++i) {
        const auto id = batch + "-" + std::to_string(i);
        auto metadata = catalog->get(id);
        if (!metadata && previous) {
          metadata = previousObject(batchDir.get(), id, i);
          if (metadata) catalog->insert({*metadata}, true);
        }
        if (metadata &&
            !::fstatat(batchDir.get(), partName(i).c_str(), &info, AT_SYMLINK_NOFOLLOW) &&
            S_ISREG(info.st_mode) && info.st_size == metadata->size) {
          ++retained;
        } else {
          if (metadata) catalog->erase(id);
          ::unlinkat(batchDir.get(), partName(i).c_str(), 0);
          ::unlinkat(batchDir.get(), nameFile(i).c_str(), 0);
          removeDerivatives(batchDir.get(), i);
        }
      }
      if (!retained) {
        ::unlinkat(batchDir.get(), ready, 0);
        ::unlinkat(uploads.get(), batch.c_str(), AT_REMOVEDIR);
      }
    }
    std::string after;
    for (;;) {
      const auto ids = catalog->idsAfter(after);
      if (ids.empty()) break;
      for (const auto &id : ids) {
        size_t index = 0, size = 0;
        std::string batch;
        try {
          auto dir = objectDirectory(id, index, batch);
          auto fd = openRegular(dir.get(), partName(index), size);
        } catch (const Failure &) { catalog->erase(id); }
      }
      after = ids.back();
    }
    catalog->finishMigration();
  }

public:
  Store(const TextFiles &files, const std::string &database) : root(files.duplicateRoot()) {
    if (::mkdirat(root.get(), directoryName.data(), 0700) && errno != EEXIST)
      throw std::runtime_error("cannot create native HTTP upload directory");
    uploads = Descriptor(::openat(root.get(), directoryName.data(), O_RDONLY |
                                  O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
    struct stat info{};
    if (uploads.get() < 0 || ::fstat(uploads.get(), &info) ||
        info.st_uid != ::geteuid() || (info.st_mode & 0077))
      throw std::runtime_error("native HTTP upload directory must be private and owned by the server user");
    if (::flock(uploads.get(), LOCK_EX | LOCK_NB))
      throw std::runtime_error("native HTTP upload directory is already in use");
    catalog = std::make_unique<Catalog>(database, catalogKey());
    struct stat binding{};
    const bool bound = !::fstatat(uploads.get(), ".catalog-bound", &binding, AT_SYMLINK_NOFOLLOW);
    if ((bound && (!S_ISREG(binding.st_mode) || !catalog->initialized())) ||
        (!bound && errno != ENOENT))
      throw std::runtime_error("the file root must use its original SQLite catalog");
    recover();
    if (!bound) {
      auto marker = openFresh(uploads.get(), ".catalog-bound");
      if (::fsync(marker.get()) || ::fsync(uploads.get()))
        throw std::runtime_error("cannot persist file catalog binding");
    }
  }

  std::vector<Object> list(const std::string &owner, const std::string &after) {
    if (owner.empty()) return {};
    std::lock_guard lock(objects);
    return catalog->list(owner, after);
  }

  std::vector<PublicObject> listPublic(const std::string &after) {
    std::lock_guard lock(objects);
    return catalog->listPublic(after);
  }

  std::optional<PublicObject> findPublic(const std::string &key, bool byName) {
    std::lock_guard lock(objects);
    return catalog->findPublic(key, byName);
  }

  std::optional<OpenFile> openPublicDerivative(const std::string &id, PublicDerivative kind) {
    std::lock_guard lock(objects);
    const auto metadata = catalog->get(id);
    if (!metadata || !catalog->isPublic(id)) throw Failure{404, "NOT_FOUND"};
    std::string batch;
    size_t index = 0, size = 0;
    auto dir = objectDirectory(id, index, batch);
    auto source = openRegular(dir.get(), partName(index), size);
    if (int64_t(size) != metadata->size) throw Failure{404, "NOT_FOUND"};

    Descriptor output;
    try { output = openRegular(dir.get(), derivativeFile(index, kind), size); }
    catch (const Failure &) { return std::nullopt; }
    if (!size) return std::nullopt;
    auto name = metadata->name.substr(0, metadata->name.rfind('.'));
    if (name.empty() || name.size() > 230) name = "preview";
    return OpenFile{std::move(output), size, name + (kind == PublicDerivative::Thumbnail ? ".jpg" : ".mp4")};
  }

  void setPublic(const std::string &id, const std::string &owner, bool visible) {
    std::lock_guard lock(objects);
    const auto metadata = catalog->get(id);
    if (!metadata || metadata->owner != owner) throw Failure{404, "NOT_FOUND"};
    catalog->setPublic(id, visible);
  }

  class Batch {
    Store &store;
    std::string key;
    Descriptor directory, writer;
    bool retained = false;
    std::unique_ptr<Digest> digest;
    std::vector<Part> entries;
    size_t fileCount = 0, fieldCount = 0, fieldBytes = 0;

    void finishPart() {
      if (writer.get() < 0) return;
      auto &part = entries.back();
      if (part.file) {
        if (::fsync(writer.get())) throw Failure{500, "E_UPLOAD_WRITE"};
        if (digest) part.sha256 = digest->finish();
      }
      digest.reset();
      writer = Descriptor{};
    }

  public:
    explicit Batch(Store &store) : store(store) { entries.reserve(maxParts); }
    Batch(const Batch &) = delete;
    Batch &operator=(const Batch &) = delete;
    ~Batch() {
      if (key.empty() || retained) return;
      writer = Descriptor{};
      for (size_t i = 0; i < entries.size(); ++i) {
        ::unlinkat(directory.get(), partName(i).c_str(), 0);
        ::unlinkat(directory.get(), nameFile(i).c_str(), 0);
      }
      ::unlinkat(store.uploads.get(), key.c_str(), AT_REMOVEDIR);
    }

    const std::vector<Part> &parts() const { return entries; }

    std::vector<std::pair<std::string, std::string>> fields(size_t limit) const {
      std::vector<std::pair<std::string, std::string>> result;
      for (size_t i = 0; i < entries.size(); ++i) {
        const auto &part = entries[i];
        if (part.file) continue;
        size_t size = 0;
        auto input = openRegular(directory.get(), partName(i), size);
        if (size > limit) throw Failure{413, "FORM_FIELDS_TOO_LARGE"};
        limit -= size;
        std::string value(size, '\0');
        if (readAt(input.get(), value, 0) != size) throw Failure{400, "INVALID_FORM"};
        unicodeOffsets(value, false);
        if (value.find('\0') != std::string::npos) throw Failure{400, "INVALID_FORM"};
        result.emplace_back(part.field, std::move(value));
      }
      return result;
    }

    void part(std::string field, std::string filename, std::string type, bool file) {
      auto &count = file ? fileCount : fieldCount;
      if (count == (file ? maxFiles : maxMultipartFields)) throw Failure{413, "TOO_MANY_PARTS"};
      if ((!field.empty() && !safeName(field)) ||
          (!filename.empty() && !safeName(filename)) || type.size() > 255 ||
          !std::ranges::all_of(type, [](unsigned char c) { return c >= 32 && c < 127; }))
        throw Failure{400, "INVALID_PART"};
      finishPart();
      if (key.empty()) {
        for (unsigned attempt = 0; attempt < 8; ++attempt) {
          auto candidate = randomId();
          if (!::mkdirat(store.uploads.get(), candidate.c_str(), 0700)) {
            key = std::move(candidate);
            break;
          }
          if (errno != EEXIST) break;
        }
        if (key.empty()) throw Failure{500, "E_UPLOAD_CREATE"};
        directory = Descriptor(::openat(store.uploads.get(), key.c_str(),
                                         O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW));
        if (directory.get() < 0) throw Failure{500, "E_UPLOAD_CREATE"};
      }
      auto index = entries.size();
      auto name = partName(index);
      entries.push_back({std::move(field), std::move(filename), std::move(type),
                         std::string(directoryName) + "/" + key + "/" + name,
                         file ? key + "-" + std::to_string(index) : std::string(), 0, file, {}});
      writer = openFresh(directory.get(), name);
      if (file) digest = std::make_unique<Digest>();
      ++count;
    }

    void append(std::span<const char> data) {
      if (writer.get() < 0) throw Failure{400, "INVALID_PART"};
      auto &part = entries.back();
      if (!part.file && data.size() > chunkSize - part.size)
        throw Failure{413, "FORM_FIELD_TOO_LARGE"};
      if (!part.file) {
        if (data.size() > 2 * chunkSize - fieldBytes)
          throw Failure{413, "FORM_FIELDS_TOO_LARGE"};
        fieldBytes += data.size();
      }
      writeAll(writer.get(), data);
      if (digest) digest->append(data);
      part.size += data.size();
    }

    void seal() { finishPart(); }

    int outputDescriptor() const { return writer.get(); }
    int outputDirectory() const { return directory.get(); }
    std::string outputName() const { return partName(entries.size() - 1); }
    void sealOutput(bool hash = true) {
      auto &part = entries.back();
      auto input = openRegular(directory.get(), partName(entries.size() - 1), part.size);
      if (!part.size) throw Failure{422, "EMPTY_MEDIA_OUTPUT"};
      digest.reset();
      if (hash) part.sha256 = fileDigest(input.get(), part.size);
      seal();
    }

    void publishPublicDerivative(const std::string &source, PublicDerivative kind) {
      std::lock_guard lock(store.objects);
      const auto metadata = store.catalog->get(source);
      if (!metadata || !store.catalog->isPublic(source)) throw Failure{404, "NOT_FOUND"};
      std::string batch;
      size_t index = 0, size = 0;
      auto destination = store.objectDirectory(source, index, batch);
      auto original = openRegular(destination.get(), partName(index), size);
      if (int64_t(size) != metadata->size) throw Failure{404, "NOT_FOUND"};
      if (::renameat(directory.get(), outputName().c_str(),
                     destination.get(), derivativeFile(index, kind).c_str()) ||
          ::fsync(destination.get()) || ::fsync(directory.get()))
        throw Failure{500, "E_UPLOAD_WRITE"};
    }

    void publish(const std::string &owner, bool visible = false) {
      std::vector<Object> completed;
      for (size_t i = 0; i < entries.size(); ++i) {
        const auto &part = entries[i];
        if (!part.file) {
          if (::unlinkat(directory.get(), partName(i).c_str(), 0))
            throw Failure{500, "E_UPLOAD_WRITE"};
          continue;
        }
        completed.push_back({part.id, part.filename.empty() ? "download" : part.filename,
                             part.contentType.empty() ? "application/octet-stream" : part.contentType,
                             part.sha256, owner, int64_t(part.size)});
      }
      if (completed.empty()) throw Failure{400, "NO_FILES"};
      if (::fsync(directory.get()) || ::fsync(store.uploads.get()) || ::fsync(store.root.get()))
        throw Failure{500, "E_UPLOAD_WRITE"};
      std::lock_guard lock(store.objects);
      // Preserve the files on an uncertain SQLite commit. Startup recovery
      // uses the committed catalog to decide whether they are visible.
      retained = true;
      store.catalog->insert(completed, false, visible);
    }
  };

  OpenFile legacy(const std::string &name) const {
    if (!safeName(name) || name.front() == '.') throw Failure{404, "NOT_FOUND"};
    size_t size = 0;
    auto fd = openRegular(root.get(), name, size);
    return {std::move(fd), size, name};
  }

  OpenFile open(const std::string &id, const std::string *owner = nullptr,
                bool publiclyListed = false, std::string *type = nullptr) {
    std::lock_guard lock(objects);
    const auto metadata = catalog->get(id);
    if (!metadata || (owner && metadata->owner != *owner) ||
        (publiclyListed && !catalog->isPublic(id))) throw Failure{404, "NOT_FOUND"};
    std::string batch;
    size_t index = 0, size = 0;
    auto dir = objectDirectory(id, index, batch);
    auto fd = openRegular(dir.get(), partName(index), size);
    if (int64_t(size) != metadata->size) throw Failure{404, "NOT_FOUND"};
    if (type) *type = metadata->mediaType;
    return {std::move(fd), size, metadata->name};
  }

  void removeMany(const std::set<std::string> &ids, const std::string &owner) {
    if (ids.empty() || ids.size() > maxRemoval) throw Failure{400, "INVALID_FILE_SELECTION"};
    struct Selected {
      Descriptor directory;
      std::string batch;
      size_t index = 0;
    };
    std::vector<Selected> selected;
    selected.reserve(ids.size());
    std::lock_guard lock(objects);
    for (const auto &id : ids) {
      const auto metadata = catalog->get(id);
      if (!metadata || metadata->owner != owner) throw Failure{404, "NOT_FOUND"};
      Selected item;
      item.directory = objectDirectory(id, item.index, item.batch);
      selected.push_back(std::move(item));
    }
    catalog->eraseMany(ids);
    for (const auto &item : selected) {
      ::unlinkat(item.directory.get(), partName(item.index).c_str(), 0);
      ::unlinkat(item.directory.get(), nameFile(item.index).c_str(), 0);
      removeDerivatives(item.directory.get(), item.index);
    }
    std::set<std::string> checked;
    for (const auto &item : selected) {
      if (!checked.insert(item.batch).second || catalog->hasBatch(item.batch + "-")) continue;
      ::unlinkat(item.directory.get(), ready, 0);
      ::unlinkat(uploads.get(), item.batch.c_str(), AT_REMOVEDIR);
    }
  }

  void remove(const std::string &id, const std::string &owner) { removeMany({id}, owner); }
};

inline std::string disposition(const std::string &name, bool inlineMedia = false) {
  constexpr std::string_view hex = "0123456789ABCDEF";
  std::string fallback, encoded;
  for (unsigned char ch : name) {
    const bool plain = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                       (ch >= '0' && ch <= '9') || ch == '.' || ch == '_' || ch == '-';
    fallback.push_back(plain ? char(ch) : '_');
    if (plain) encoded.push_back(char(ch));
    else {
      encoded.push_back('%');
      encoded.push_back(hex[ch >> 4]);
      encoded.push_back(hex[ch & 15]);
    }
  }
  return std::string(inlineMedia ? "inline" : "attachment") +
    "; filename=\"" + fallback + "\"; filename*=UTF-8''" + encoded;
}

inline void sendFile(const httplib::Request &request, httplib::Response &response,
                     OpenFile file, const std::string &type, bool inlineMedia = false) {
  const size_t size = file.size;
  size_t start = 0, length = size;
  response.set_header("Accept-Ranges", "bytes");
  if (request.method == "GET" && request.get_header_value_count("Range") == 1 &&
      !request.has_header("If-Range")) {
    const auto header = request.get_header_value("Range");
    const auto dash = header.find('-');
    // Ignore other range units and multiple ranges. A single valid range
    // with no overlap receives a length-bearing 416.
    const auto unit = header.substr(0, 6);
    if (unit.size() == 6 && std::equal(unit.begin(), unit.end(), "bytes=", [](unsigned char a, char b){
          return std::tolower(a) == b;
        }) && dash != std::string::npos &&
        header.find(',') == std::string::npos) {
      const auto first = std::string_view(header).substr(6, dash - 6);
      const auto last = std::string_view(header).substr(dash + 1);
      size_t begin = 0, end = 0;
      bool syntax = (!first.empty() || !last.empty()) &&
        (first.empty() || parseRangeOffset(first, begin)) &&
        (last.empty() || parseRangeOffset(last, end));
      if (syntax && (first.empty() || last.empty() || begin <= end)) {
        if (!size || (first.empty() ? end == 0 : begin >= size)) {
          response.set_header("Content-Range", "bytes */" + std::to_string(size));
          throw Failure{416, "RANGE_NOT_SATISFIABLE"};
        }
        start = first.empty() ? size - std::min(size, end) : begin;
        length = first.empty() || last.empty() ? size - start : std::min(size - 1, end) - start + 1;
        response.status = 206;
        response.set_header("Content-Range", "bytes " + std::to_string(start) + "-" +
                            std::to_string(start + length - 1) + "/" + std::to_string(size));
      }
    }
  }
  response.set_header("Content-Disposition", disposition(file.name, inlineMedia));
  if (!length) {
    response.set_content("", type);
    return;
  }
  auto open = std::make_shared<Descriptor>(std::move(file.fd));
  response.set_content_provider(length, type, [open, start](size_t offset, size_t remaining,
                                                          httplib::DataSink &sink) {
    std::array<char, chunkSize> buffer;
    const auto n = readAt(open->get(), std::span(buffer).first(std::min(remaining, buffer.size())),
                          start + offset);
    return n > 0 && sink.write(buffer.data(), n);
  });
}

} // namespace nexrt::http_files
