#include "standalone.h"
#include "llvm/Object/COFF.h"
#include "llvm/Object/ELFObjectFile.h"
#include "llvm/Object/MachO.h"
#include "llvm/TargetParser/Triple.h"
#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <set>

namespace nex {
namespace {
namespace fs = std::filesystem;

[[noreturn]] void fail(const std::string &message) {
  throw Error("E_STANDALONE", message);
}

std::string archive(const fs::path &selected, const std::string &name) {
  fs::path file = selected;
  if (file.extension() != ".a" || file.stem().extension() == ".dll")
    file = file.parent_path() / ("lib" + name + ".a");
  if (!fs::is_regular_file(file))
    fail("missing static " + name + " archive: " + file.string() +
         ". Install the target development libraries or select static archives with --toolchain.");
  file = fs::canonical(file);
  if (file.stem().extension() == ".dll" || file.extension() != ".a" ||
      fs::file_size(file) > 256ULL * 1048576)
    fail("expected a static archive for " + name + ": " + file.string());
  return file.string();
}

void verifyMachO(const llvm::object::MachOObjectFile &image) {
  using namespace llvm::MachO;
  for (const auto &load : image.load_commands()) {
    switch (load.C.cmd) {
    case LC_RPATH:
      fail("unexpected LC_RPATH in standalone executable");
    case LC_LOAD_DYLIB:
    case LC_LOAD_WEAK_DYLIB:
    case LC_LOAD_UPWARD_DYLIB:
    case LC_REEXPORT_DYLIB:
    case LC_LAZY_LOAD_DYLIB: {
      auto offset = image.getDylibIDLoadCommand(load).dylib.name;
      if (offset >= load.C.cmdsize) fail("invalid Mach-O dependency");
      auto name = llvm::StringRef(load.Ptr + offset, load.C.cmdsize - offset).split('\0').first;
      if (!(name.starts_with("/usr/lib/") || name.starts_with("/System/Library/")) ||
          name.contains("/../"))
        fail("non-system macOS dependency: " + name.str());
      break;
    }
    default: break;
    }
  }
}

void verifyPE(const llvm::object::COFFObjectFile &image) {
  static const std::set<std::string> system{
    "advapi32.dll","bcrypt.dll","crypt32.dll","gdi32.dll","iphlpapi.dll",
    "kernel32.dll","msvcrt.dll","ntdll.dll","ole32.dll","rpcrt4.dll",
    "secur32.dll","shell32.dll","ucrtbase.dll","user32.dll","userenv.dll",
    "version.dll","winmm.dll","ws2_32.dll"
  };
  auto check = [](const auto &imports) {
    for (const auto &entry : imports) {
      llvm::StringRef dll;
      if (auto error = entry.getName(dll))
        fail("invalid PE import: " + llvm::toString(std::move(error)));
      const auto name = dll.lower();
      if (!system.contains(name) &&
          !(name.starts_with("api-ms-win-") && name.ends_with(".dll") &&
            name.find_first_of("/\\:") == std::string::npos))
        fail("non-system Windows dependency: " + dll.str());
    }
  };
  check(image.import_directories());
  check(image.delay_import_directories());
}
} // namespace

std::string standaloneOpenSSLRoot(const NativeToolchain &tools) {
  if (!tools.windowsRuntime.empty()) return {};
  if (!tools.sdkManifest.empty()) {
    auto root = fs::path(tools.sdkManifest).parent_path().parent_path().parent_path();
    auto prefix = root / "lib/nex/standalone";
    return fs::is_directory(prefix) ? prefix.string() : std::string();
  }
  if (const char *configured = std::getenv("NEX_STANDALONE_OPENSSL_ROOT"))
    return configured;
#ifdef NEX_STANDALONE_OPENSSL_ROOT
  return NEX_STANDALONE_OPENSSL_ROOT;
#else
  return {};
#endif
}

void selectStandaloneLibraries(NativeToolchain &tools, const BuildOptions &options,
                               bool storage, bool server) {
  if (storage) tools.sqliteLibrary = archive(tools.sqliteLibrary, "sqlite3");
  // Keep portable OpenSSL headers and archives together. A toolchain file
  // always wins and never silently picks up libraries from the build host.
  fs::path prefix;
  if (server && options.toolchain.empty()) prefix = standaloneOpenSSLRoot(tools);
  if (!prefix.empty()) {
    if (!fs::is_regular_file(prefix / "include/openssl/ssl.h"))
      fail("missing standalone OpenSSL headers in " + prefix.string());
    tools.opensslInclude = fs::canonical(prefix / "include").string();
    tools.opensslSSL = (prefix / "lib/libssl.a").string();
    tools.opensslCrypto = (prefix / "lib/libcrypto.a").string();
  }
  if (server) {
    tools.opensslSSL = archive(tools.opensslSSL, "ssl");
    tools.opensslCrypto = archive(tools.opensslCrypto, "crypto");
  }
  auto identity = llvm::json::parse(tools.identity);
  if (!identity) fail(llvm::toString(identity.takeError()));
  auto &inputs = *identity->getAsObject();
  inputs["standalone"] = true;
  inputs["sqlite_library"] = tools.sqliteLibrary;
  inputs["openssl_include"] = tools.opensslInclude;
  inputs["openssl_ssl"] = tools.opensslSSL;
  inputs["openssl_crypto"] = tools.opensslCrypto;
  tools.identity = json(std::move(*identity), false);
}

void verifyStandalone(const std::string &path, const NativeToolchain &tools,
                      const std::string &source, const std::string &notices) {
  using namespace llvm::object;
  auto file = ObjectFile::createObjectFile(path);
  if (!file) fail("cannot inspect linked executable: " + llvm::toString(file.takeError()));
  auto *image = file->getBinary();
  const llvm::Triple target(tools.target);
  if (target.isMacOSX() && llvm::isa<MachOObjectFile>(image)) {
    verifyMachO(*llvm::cast<MachOObjectFile>(image));
  } else if (target.isWindowsGNUEnvironment() && llvm::isa<COFFObjectFile>(image)) {
    verifyPE(*llvm::cast<COFFObjectFile>(image));
  } else if (target.isOSLinux() && llvm::isa<ELF64LEObjectFile>(image)) {
    auto headers = llvm::cast<ELF64LEObjectFile>(image)->getELFFile().program_headers();
    if (!headers) fail("invalid executable headers: " + llvm::toString(headers.takeError()));
    for (const auto &header : *headers)
      if (header.p_type == llvm::ELF::PT_INTERP || header.p_type == llvm::ELF::PT_DYNAMIC)
        fail("Linux standalone executables require a fully static link");
  } else fail("unsupported standalone executable format");

  auto bytes = image->getData();
  if (notices.empty() || !bytes.contains(notices)) fail("linker discarded third-party notices");
  // Also check paths in constants, e.g. a library's baked-in build prefix.
  auto forbid = [&](const std::string &name) {
    if (bytes.contains(name)) fail("linked executable retains a build path: " + name +
      ". Use relocatable static dependencies (see docs/standalone.md).");
  };
  for (auto prefix : {"/opt/homebrew/", "/opt/local/", "/Users/", "/private/var/folders/",
                      "/Applications/Xcode", "/.nex/build/", "\\.nex\\build\\"})
    forbid(prefix);
  auto rejectRoot = [&](fs::path dir) {
    if (!dir.is_absolute() || dir == dir.root_path()) return;
    forbid(dir.generic_string() + "/");
    auto native = dir.make_preferred().string();
    if (native != dir.generic_string()) forbid(native + "\\");
  };
  rejectRoot(fs::absolute(path).parent_path().parent_path());
  if (!source.empty()) rejectRoot(fs::absolute(source).parent_path());
  if (!tools.sdkManifest.empty())
    rejectRoot(fs::path(tools.sdkManifest).parent_path().parent_path().parent_path());
}
} // namespace nex
