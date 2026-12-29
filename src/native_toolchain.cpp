#include "nex/native_toolchain.h"
#include "nex/executable_path.h"
#include "llvm/TargetParser/Host.h"
#include "llvm/TargetParser/Triple.h"
#include "llvm/Support/Program.h"
#include "llvm/Support/FileSystem.h"
#include "llvm/Support/SHA256.h"
#include "llvm/ADT/StringExtras.h"
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <algorithm>

namespace nex {
namespace {
std::vector<std::filesystem::path> compilerConfigurations(const std::string &compiler,bool windows){
  std::vector<std::filesystem::path> result;if(!windows)return result;
  for(const auto &entry:std::filesystem::directory_iterator(std::filesystem::path(compiler).parent_path())){
    if(entry.path().extension()!=".cfg")continue;
    if(!entry.is_regular_file()||entry.file_size()>65536||result.size()>=64)throw Error("E_TOOLCHAIN","invalid/bounded Windows compiler configuration");
    result.push_back(entry.path());
  }
  std::sort(result.begin(),result.end());return result;
}
void keys(const llvm::json::Object &object, const std::set<std::string> &allowed) {
  for (const auto &[key,value] : object)
    if (!allowed.contains(key.str())) throw Error("E_TOOLCHAIN", "unknown toolchain field: " + key.str());
}
std::string text(const llvm::json::Object &object, const std::string &key, bool required=false) {
  auto value=object.get(key);if(!value){if(required)throw Error("E_TOOLCHAIN","missing toolchain field: "+key);return "";}
  auto string=value->getAsString();if(!string||string->empty()||string->contains('\0'))throw Error("E_TOOLCHAIN","toolchain field must be a nonempty string: "+key);
  return string->str();
}
NativeToolchain hostDefaults() {
  namespace fs=std::filesystem;
  NativeToolchain result;
  result.compiler=NEX_CLANG;
  result.wasmLinker=NEX_WASM_LD;
  result.archiver=(fs::path(NEX_LLVM_TOOLS)/"llvm-ar").string();
  llvm::Triple host(llvm::sys::getDefaultTargetTriple());
  if(host.isOSLinux())result.linker=(fs::path(NEX_LLVM_TOOLS)/"ld.lld").string();
  if(host.isOSDarwin())result.debugPackager=(fs::path(NEX_LLVM_TOOLS)/"dsymutil").string();
  result.sqliteInclude=NEX_SQLITE_INCLUDE;result.sqliteLibrary=NEX_SQLITE_LIBRARY;
  result.opensslInclude=NEX_OPENSSL_INCLUDE;result.opensslSSL=NEX_OPENSSL_SSL;result.opensslCrypto=NEX_OPENSSL_CRYPTO;
  auto executable=executablePath();
  if(executable.empty())return result;
  auto root=fs::weakly_canonical(fs::path(executable).parent_path().parent_path());
  auto manifest=root/"share/nex/sdk-host.json";
  if(fs::symlink_status(manifest).type()==fs::file_type::not_found)return result;
  try {
    if(!fs::is_regular_file(manifest)||fs::file_size(manifest)>65536)throw Error("E_TOOLCHAIN","SDK descriptor requires a JSON file of at most 64 KiB");
    auto parsed=llvm::json::parse(readFile(manifest.string()));
    if(!parsed){llvm::consumeError(parsed.takeError());throw Error("E_TOOLCHAIN","invalid SDK descriptor JSON");}
    auto object=parsed->getAsObject();if(!object)throw Error("E_TOOLCHAIN","SDK descriptor must be an object");
    keys(*object,{"schema","tools","sqlite","openssl","windows"});
    if(text(*object,"schema",true)!="nex.sdk-host/1")throw Error("E_TOOLCHAIN","expected nex.sdk-host/1");
    auto group=[&](const std::string &name,const std::set<std::string> &fields)->const llvm::json::Object&{
      auto value=object->getObject(name);if(!value)throw Error("E_TOOLCHAIN","SDK descriptor requires object: "+name);
      keys(*value,fields);return *value;
    };
    auto path=[&](const llvm::json::Object &from,const std::string &key,bool directory){
      fs::path relative(text(from,key,true));
      if(relative.is_absolute()||relative.has_root_path())throw Error("E_TOOLCHAIN","SDK path must be relative: "+key);
      for(const auto &part:relative)if(part=="..")throw Error("E_TOOLCHAIN","SDK path cannot contain '..': "+key);
      auto candidate=(root/relative).lexically_normal(),real=fs::weakly_canonical(candidate);
      auto remainder=real.lexically_relative(root);
      if(remainder.empty()||*remainder.begin()==".."||(directory?!fs::is_directory(real):!fs::is_regular_file(real)))
        throw Error("E_TOOLCHAIN","missing or escaping SDK path: "+key);
      // Preserve the final name: clang++ and ld.lld dispatch through argv[0].
      return candidate.string();
    };
    const auto &tools=group("tools",{"compiler","archiver","linker","debug_packager","wasm_linker","wasm_compiler"});
    result.compiler=path(tools,"compiler",false);result.archiver=path(tools,"archiver",false);
    if(host.isOSLinux()||tools.get("linker"))result.linker=path(tools,"linker",false);
    if(host.isOSDarwin()||tools.get("debug_packager"))result.debugPackager=path(tools,"debug_packager",false);
    result.wasmLinker=tools.get("wasm_linker")?path(tools,"wasm_linker",false):"";
    if(tools.get("wasm_compiler"))result.wasmCompiler=path(tools,"wasm_compiler",false);
    const auto &sqlite=group("sqlite",{"include","library"});
    result.sqliteInclude=path(sqlite,"include",true);result.sqliteLibrary=path(sqlite,"library",false);
    const auto &ssl=group("openssl",{"include","ssl","crypto"});
    result.opensslInclude=path(ssl,"include",true);result.opensslSSL=path(ssl,"ssl",false);result.opensslCrypto=path(ssl,"crypto",false);
    if(object->get("windows")){
      if(!host.isOSWindows())throw Error("E_TOOLCHAIN","Windows SDK selection requires a Windows host");
      const auto &windows=group("windows",{"sysroot","runtime","notices"});
      result.sysroot=path(windows,"sysroot",true);result.windowsNotices=path(windows,"notices",false);
      result.windowsRuntime=text(windows,"runtime",true);
      if(result.windowsRuntime!="ucrt-static")throw Error("E_TOOLCHAIN","Windows SDK requires ucrt-static runtime");
    }
    result.sdkManifest=manifest.string();
  }catch(const Error &error){throw Error("E_SDK",error.message+"; descriptor: "+manifest.string());}
  return result;
}
}
NativeToolchain configureWasm(){
  auto result=hostDefaults();
  if(!result.wasmCompiler.empty())result.compiler=result.wasmCompiler;
  const char *compiler=std::getenv("NEX_WASM_CLANG");if(!compiler)compiler=std::getenv("NEX_CLANG");
  if(compiler)result.compiler=compiler;
  return result;
}
std::string pythonProgram(){
  if(auto selected=std::getenv("NEX_PYTHON"))return selected;
#ifdef _WIN32
  return "python";
#else
  return "python3";
#endif
}
NativeToolchain configureNative(const BuildOptions &options) {
  NativeToolchain result;
  auto host=llvm::sys::getDefaultTargetTriple();llvm::Triple hostABI(host);
  auto defaults=hostDefaults();
  result.wasmLinker=defaults.wasmLinker;
  auto override=std::getenv("NEX_CLANG");result.compiler=override?override:defaults.compiler;
  result.archiver=defaults.archiver;result.debugPackager=defaults.debugPackager;result.sdkManifest=defaults.sdkManifest;
  if(options.toolchain.empty()&&!defaults.sdkManifest.empty()){
    result.sysroot=defaults.sysroot;result.linker=defaults.linker;
    result.windowsRuntime=defaults.windowsRuntime;result.windowsNotices=defaults.windowsNotices;
  }
  bool triple=!options.target.empty()&&options.target!="server"&&options.target!="native";
  result.target=triple?llvm::Triple::normalize(options.target):host;
  if(triple){llvm::Triple requested(result.target);
    if(hostABI.isOSWindows()&&!requested.isWindowsGNUEnvironment())throw Error("E_TARGET","Windows host requires an explicit supported Windows GNU/UCRT target: "+result.target);
    if(!requested.isArch64Bit()||(requested.getArch()!=llvm::Triple::x86_64&&requested.getArch()!=llvm::Triple::aarch64)||
       (!requested.isMacOSX()&&!requested.isOSLinux()&&requested.getOS()!=llvm::Triple::IOS&&!requested.isWindowsGNUEnvironment()))
      throw Error("E_TARGET","unsupported native target: "+result.target);
  }
  std::string manifest;
  auto configuration=options.toolchain;
#ifdef NEX_DEFAULT_TOOLCHAIN
  if(configuration.empty()&&defaults.sdkManifest.empty())configuration=NEX_DEFAULT_TOOLCHAIN;
#endif
  if(!configuration.empty()) {
    auto file=std::filesystem::absolute(configuration);
    if(!std::filesystem::is_regular_file(file)||std::filesystem::file_size(file)>65536)throw Error("E_TOOLCHAIN","toolchain requires a JSON file of at most 64 KiB");
    manifest=readFile(file.string());auto parsed=llvm::json::parse(manifest);
    if(!parsed){llvm::consumeError(parsed.takeError());throw Error("E_TOOLCHAIN","invalid toolchain JSON");}
    auto object=parsed->getAsObject();if(!object)throw Error("E_TOOLCHAIN","toolchain must be an object");
    keys(*object,{"schema","target","compiler","linker","archiver","debug_packager","sysroot","sqlite","openssl","windows"});
    if(text(*object,"schema",true)!="nex.toolchain/1")throw Error("E_TOOLCHAIN","expected nex.toolchain/1");
    auto target=llvm::Triple::normalize(text(*object,"target",true));
    if(triple&&result.target!=target)throw Error("E_TOOLCHAIN","--target conflicts with toolchain target");
    result.target=target;
    auto path=[&](const llvm::json::Object &from,const std::string &key,bool directory){
      auto value=text(from,key);if(value.empty())return value;
      auto path=std::filesystem::path(value);if(path.is_relative())path=file.parent_path()/path;
      // Executable dispatch can depend on argv[0]. Keep the final alias for
      // every selected tool, including llvm-ar and debug packagers.
      bool tool=key=="compiler"||key=="linker"||key=="archiver"||key=="debug_packager";
      path=tool?std::filesystem::weakly_canonical(path.parent_path())/path.filename():std::filesystem::weakly_canonical(path);
      if(directory?!std::filesystem::is_directory(path):!std::filesystem::is_regular_file(path))throw Error("E_TOOLCHAIN","missing toolchain path: "+path.string());
      return path.string();
    };
    if(object->get("compiler"))result.compiler=path(*object,"compiler",false);
    if(object->get("archiver"))result.archiver=path(*object,"archiver",false);
    if(object->get("debug_packager"))result.debugPackager=path(*object,"debug_packager",false);
    result.linker=path(*object,"linker",false);
    result.sysroot=path(*object,"sysroot",true);
    auto dependency=[&](const std::string &name,const std::set<std::string> &fields){
      const auto *v=object->get(name);const auto *dep=v?v->getAsObject():nullptr;
      if(v&&!dep)throw Error("E_TOOLCHAIN",name+" must be an object");
      if(dep){keys(*dep,fields);for(const auto &key:fields)text(*dep,key,true);}return dep;
    };
    if(auto sqlite=dependency("sqlite",{"include","library"})){result.sqliteInclude=path(*sqlite,"include",true);result.sqliteLibrary=path(*sqlite,"library",false);}
    if(auto ssl=dependency("openssl",{"include","ssl","crypto"})){result.opensslInclude=path(*ssl,"include",true);result.opensslSSL=path(*ssl,"ssl",false);result.opensslCrypto=path(*ssl,"crypto",false);}
    if(auto windows=dependency("windows",{"runtime","notices"})){
      result.windowsRuntime=text(*windows,"runtime",true);result.windowsNotices=path(*windows,"notices",false);
      // Cross toolchains must not inherit host tools, SDKs or component terms.
      for(const auto &key:{"compiler","linker","archiver","sysroot"})text(*object,key,true);
    }
  }
  // An implicit development toolchain supplies the Windows SDK and libraries,
  // while the documented compiler override still selects the actual driver.
  // Explicit --toolchain manifests remain authoritative.
  if(options.toolchain.empty()&&override)result.compiler=override;
  llvm::Triple abi(result.target);
  auto supportedArch=[](const llvm::Triple &t){auto name=t.getArchName();return name=="arm64"||name=="aarch64"||name=="x86_64";};
  bool sameOS=abi.getOS()==hostABI.getOS()||(abi.isMacOSX()&&hostABI.isMacOSX());
  bool sameArch=abi.getArch()==hostABI.getArch()&&abi.getSubArch()==hostABI.getSubArch();
  bool crossMac=abi.isMacOSX()&&hostABI.isMacOSX()&&supportedArch(abi)&&supportedArch(hostABI)&&abi.getVendor()==llvm::Triple::Apple;
  bool ios=hostABI.isMacOSX()&&abi.getOS()==llvm::Triple::IOS&&abi.getVendor()==llvm::Triple::Apple&&supportedArch(abi)&&
    (abi.getEnvironment()==llvm::Triple::UnknownEnvironment||abi.isSimulatorEnvironment())&&
    (abi.isSimulatorEnvironment()||abi.getArch()==llvm::Triple::aarch64);
  // LLVM gives ordinary aarch64 the ARMv8 subarchitecture; its name filter
  // already excludes arm64e, arm64ec, x86_64h and other specialized ABIs.
  bool windows=abi.isWindowsGNUEnvironment()&&supportedArch(abi);
  if(!abi.isArch64Bit()||(!ios&&!windows&&(!sameOS||abi.getEnvironment()!=hostABI.getEnvironment()||(!crossMac&&!sameArch))))
    throw Error("E_TARGET","target is not configured: "+result.target+"; available: 64-bit host ABI, macOS arm64/x86_64, explicit iOS archive and Windows GNU/UCRT core toolchains");
  if(windows){
    if((configuration.empty()&&defaults.sdkManifest.empty())||result.windowsRuntime!="ucrt-static"||result.windowsNotices.empty())
      throw Error("E_TARGET","Windows core builds require --toolchain FILE with explicit compiler/linker/archiver/sysroot and windows runtime ucrt-static/notices");
    auto bytes=std::filesystem::file_size(result.windowsNotices);
    if(!bytes||bytes>1048576)throw Error("E_TOOLCHAIN","Windows component notices must contain 1..1048576 bytes");
    result.debugPackager.clear();
  }else if(!result.windowsRuntime.empty())throw Error("E_TOOLCHAIN","windows configuration requires a supported Windows GNU target");
  if(ios){
    // A device and an arm64 simulator share a CPU with this Mac but are not
    // host executables. Never inherit its SDK or dynamic dependencies.
    if(configuration.empty()||result.sysroot.empty()||!abi.getOSMajorVersion())
      throw Error("E_TARGET","iOS archives require --toolchain FILE with an explicit sysroot and versioned device/simulator target");
    auto settings=std::filesystem::path(result.sysroot)/"SDKSettings.json";
    if(!std::filesystem::is_regular_file(settings)||std::filesystem::file_size(settings)>65536)
      throw Error("E_TARGET","iOS sysroot requires SDKSettings.json of at most 64 KiB");
    auto parsed=llvm::json::parse(readFile(settings.string()));
    if(!parsed){llvm::consumeError(parsed.takeError());throw Error("E_TARGET","invalid iOS SDK settings");}
    auto object=parsed->getAsObject();auto defaults=object?object->getObject("DefaultProperties"):nullptr;
    auto platform=abi.isSimulatorEnvironment()?"iphonesimulator":"iphoneos";
    auto targets=object?object->getObject("SupportedTargets"):nullptr;auto target=targets?targets->getObject(platform):nullptr;
    auto architectures=target?target->getArray("Archs"):nullptr;
    auto architecture=abi.getArch()==llvm::Triple::aarch64?"arm64":"x86_64";
    bool archSupported=architectures&&std::any_of(architectures->begin(),architectures->end(),[&](const auto &value){return value.getAsString()==architecture;});
    llvm::VersionTuple minimum,maximum;
    auto minimumText=target?target->getString("MinimumDeploymentTarget"):std::nullopt;
    auto maximumText=target?target->getString("MaximumDeploymentTarget"):std::nullopt;
    if(!defaults||defaults->getString("PLATFORM_NAME")!=platform||!archSupported||!minimumText||!maximumText||
       minimum.tryParse(*minimumText)||maximum.tryParse(*maximumText)||abi.getOSVersion()<minimum||abi.getOSVersion()>maximum)
      throw Error("E_TARGET","iOS sysroot platform, architecture or deployment range does not match target: "+result.target);
  }
  result.hostCompatible=sameOS&&sameArch&&abi.getEnvironment()==hostABI.getEnvironment();
  if(result.linker.empty()&&abi.isOSLinux())result.linker=defaults.linker;
  if(!result.linker.empty()){
    auto linker=llvm::sys::findProgramByName(result.linker);if(!linker)throw Error("E_TOOLCHAIN","cannot find native linker: "+result.linker+"; Linux requires matching LLVM LLD or an explicit linker path");
    auto path=std::filesystem::absolute(*linker);result.linker=(std::filesystem::weakly_canonical(path.parent_path())/path.filename()).string();
  }
  if(result.hostCompatible){
    if(result.sqliteInclude.empty()){result.sqliteInclude=defaults.sqliteInclude;result.sqliteLibrary=defaults.sqliteLibrary;}
    if(result.opensslInclude.empty()){result.opensslInclude=defaults.opensslInclude;result.opensslSSL=defaults.opensslSSL;result.opensslCrypto=defaults.opensslCrypto;}
  }
#ifdef __APPLE__
  // A relocated clang invoked directly by a prompt or editor does not inherit
  // the SDK selection made by the user's shell launcher.
  const char *sdkRoot=std::getenv("SDKROOT");
  if(abi.isMacOSX()&&!result.sdkManifest.empty()&&configuration.empty()&&!override&&
     result.sysroot.empty()&&(!sdkRoot||!*sdkRoot)){
    static const std::string macOSSDK=[] {
      auto query=capture({"/usr/bin/xcrun","--sdk","macosx","--show-sdk-path"});
      auto path=llvm::StringRef(query.output).trim().str();
      if(query.code!=0||!std::filesystem::path(path).is_absolute()||!std::filesystem::is_directory(path))
        throw Error("E_TOOLCHAIN","cannot locate the macOS SDK with xcrun; set SDKROOT to the macOS SDK directory");
      return path;
    }();
    result.sysroot=macOSSDK;
  }
#endif
  // Defaults and explicit manifests must normalize to the same captured inputs.
  for(auto path:{&result.sqliteInclude,&result.sqliteLibrary,&result.opensslInclude,&result.opensslSSL,&result.opensslCrypto})if(!path->empty())*path=std::filesystem::weakly_canonical(*path).string();
  result.driver={result.compiler};
  if(triple||!options.toolchain.empty())result.driver.push_back("--target="+result.target);
  if(!result.sysroot.empty())result.driver.insert(result.driver.end(),{"--sysroot="+result.sysroot});
  std::string sdkIdentity;
  if(!result.sysroot.empty())for(const auto &name:{"SDKSettings.json","SDKSettings.plist"}){auto file=std::filesystem::path(result.sysroot)/name;if(std::filesystem::is_regular_file(file))sdkIdentity+=hash(readFile(file.string()));}
  if(windows)for(const auto &name:{"include/_mingw.h","include/_mingw_mac.h","lib/crt2.o","lib/libucrtbase.a","lib/libmingw32.a","lib/libmingwex.a","lib/libc++.a","lib/libc++abi.a","lib/libunwind.a"}){
    auto file=std::filesystem::path(result.sysroot)/name;
    if(!std::filesystem::is_regular_file(file)||std::filesystem::file_size(file)>256ULL*1048576)
      throw Error("E_TOOLCHAIN","missing/oversized Windows UCRT/libc++ input: "+file.string());
    sdkIdentity+=name+hash(readFile(file.string()));
  }
  llvm::json::Array arguments;for(const auto &argument:result.driver)arguments.push_back(argument);
  llvm::json::Array compilerConfigs;
  for(const auto &path:compilerConfigurations(result.compiler,windows))compilerConfigs.push_back(llvm::json::Object{{"path",path.string()},{"hash",hash(readFile(path.string()))}});
  result.identity=json(llvm::json::Object{{"schema","nex.toolchain-input/1"},{"target",result.target},{"driver",std::move(arguments)},{"sdk_identity",sdkIdentity},
    {"compiler_configs",std::move(compilerConfigs)},{"linker",result.linker},{"linker_hash",result.linker.empty()?"":hash(readFile(result.linker))},
    {"archiver",result.archiver},{"archiver_hash",hash(readFile(result.archiver))},
    {"debug_packager",result.debugPackager},{"debug_packager_hash",result.debugPackager.empty()?"":hash(readFile(result.debugPackager))},
    {"sqlite_include",result.sqliteInclude},{"sqlite_library",result.sqliteLibrary},{"openssl_include",result.opensslInclude},{"openssl_ssl",result.opensslSSL},{"openssl_crypto",result.opensslCrypto},
    {"windows_runtime",result.windowsRuntime},{"windows_notices",result.windowsNotices},{"windows_notices_hash",result.windowsNotices.empty()?"":hash(readFile(result.windowsNotices))}},false);
  return result;
}
llvm::json::Array nativeStaticLinkInputs(const NativeToolchain &tools,bool storage,bool foreign,bool server,bool standalone){
  llvm::json::Array result;if(!standalone&&!llvm::Triple(tools.target).isOSWindows())return result;
  std::set<std::filesystem::path> paths;
  if(storage)paths.insert(tools.sqliteLibrary);
  if(foreign||server)paths.insert(tools.opensslCrypto);
  if(server)paths.insert(tools.opensslSSL);
  for(const auto &input:paths){
    auto path=std::filesystem::canonical(input);
    if(path.extension()!=".a")continue;
    if(!std::filesystem::is_regular_file(path)||std::filesystem::file_size(path)>256ULL*1048576)throw Error("E_TOOLCHAIN","missing/oversized static link input: "+path.string());
    auto bytes=readFile(path.string());auto digest=llvm::SHA256::hash(llvm::ArrayRef<uint8_t>(reinterpret_cast<const uint8_t*>(bytes.data()),bytes.size()));
    result.push_back(llvm::json::Object{{"path",path.string()},{"sha256",llvm::toHex(digest,true)},{"bytes",int64_t(bytes.size())}});
  }
  return result;
}
NativeToolchainSnapshot inspectNativeToolchain(const BuildOptions &options) {
  namespace fs=std::filesystem;
  auto configured=configureNative(options);
  auto driver=llvm::sys::findProgramByName(configured.compiler);
  if(!driver)throw Error("E_TOOLCHAIN","cannot locate toolchain compiler: "+configured.compiler);
  auto driverPath=fs::absolute(*driver);auto compiler=(fs::weakly_canonical(driverPath.parent_path())/driverPath.filename()).string();
  llvm::json::Object manifest{{"schema","nex.toolchain/1"},{"target",configured.target},{"compiler",compiler}};
  auto toolPath=[](const std::string &selected){auto path=fs::absolute(selected);return (fs::weakly_canonical(path.parent_path())/path.filename()).string();};
  manifest["archiver"]=toolPath(configured.archiver);
  if(!configured.debugPackager.empty())manifest["debug_packager"]=toolPath(configured.debugPackager);
  if(!configured.linker.empty())manifest["linker"]=toolPath(configured.linker);
  if(!configured.sysroot.empty())manifest["sysroot"]=configured.sysroot;
  if(!configured.windowsRuntime.empty())manifest["windows"]=llvm::json::Object{{"runtime",configured.windowsRuntime},{"notices",configured.windowsNotices}};
  if(!configured.sqliteInclude.empty())manifest["sqlite"]=llvm::json::Object{{"include",configured.sqliteInclude},{"library",configured.sqliteLibrary}};
  if(!configured.opensslInclude.empty())manifest["openssl"]=llvm::json::Object{{"include",configured.opensslInclude},{"ssl",configured.opensslSSL},{"crypto",configured.opensslCrypto}};
  llvm::json::Object files;uint64_t bytes=0;
  auto file=[&](const fs::path &path){
    if(!fs::is_regular_file(path)||fs::file_size(path)>512ULL*1048576)throw Error("E_TOOLCHAIN","missing/oversized toolchain input: "+path.string());
    auto name=fs::canonical(path).string();if(files.find(name)!=files.end())return;
    if(files.size()>=4096)throw Error("E_TOOLCHAIN","toolchain fingerprint file count exceeded");
    bytes+=fs::file_size(path);if(bytes>1024ULL*1048576)throw Error("E_TOOLCHAIN","toolchain fingerprint exceeds 1 GiB");
    auto contents=readFile(name);files[name]=llvm::json::Object{{"hash",hash(contents)},{"bytes",int64_t(contents.size())}};
  };
  file(compiler);
  for(const auto &path:compilerConfigurations(compiler,llvm::Triple(configured.target).isOSWindows()))file(path);
  file(configured.archiver);
  if(!configured.debugPackager.empty())file(configured.debugPackager);
  if(!configured.linker.empty())file(configured.linker);
  if(!configured.sqliteInclude.empty()){file(fs::path(configured.sqliteInclude)/"sqlite3.h");file(configured.sqliteLibrary);}
  if(!configured.opensslInclude.empty()){
    file(configured.opensslSSL);file(configured.opensslCrypto);
    std::set<fs::path> seen;
    std::function<void(const fs::path&,unsigned)> headers=[&](const fs::path &directory,unsigned depth){
      if(depth>32)throw Error("E_TOOLCHAIN","toolchain header directory depth exceeded");
      if(!seen.insert(fs::canonical(directory)).second)return;
      for(const auto &entry:fs::directory_iterator(directory)){
        if(entry.is_directory())headers(entry.path(),depth+1);
        else if(entry.is_regular_file())file(entry.path());
      }
    };
    headers(fs::path(configured.opensslInclude)/"openssl",0);
  }
  if(!configured.sysroot.empty())for(const auto &name:{"SDKSettings.json","SDKSettings.plist"}){
    auto path=fs::path(configured.sysroot)/name;if(fs::is_regular_file(path))file(path);
  }
  if(!configured.windowsRuntime.empty()){
    file(configured.windowsNotices);
    for(const auto &name:{"include/_mingw.h","include/_mingw_mac.h","lib/crt2.o","lib/libucrtbase.a","lib/libmingw32.a","lib/libmingwex.a","lib/libc++.a","lib/libc++abi.a","lib/libunwind.a"})file(fs::path(configured.sysroot)/name);
  }
  llvm::json::Value inputs=llvm::json::Object{{"schema","nex.toolchain-snapshot/2"},{"configuration",llvm::json::Object(manifest)},{"files",std::move(files)},
    {"scope","compiler, archiver, debug packager and selected linker binaries, configured SQLite headers/library, OpenSSL headers/libraries, explicit SDK settings and selected Windows UCRT/libc++ inputs/notices; other SDK contents, compiler support files, default system libraries and environment are external"}};
  if(json(inputs).size()+1>4*1048576)throw Error("E_TOOLCHAIN","toolchain fingerprint metadata exceeds 4 MiB");
  NativeToolchainSnapshot result;result.hash=hash(json(inputs,false));result.target=configured.target;result.hostCompatible=configured.hostCompatible;result.manifest=std::move(manifest);result.inputs=std::move(inputs);return result;
}
void requireNativeHost(const BuildOptions &options) {
  if(!configureNative(options).hostCompatible)throw Error("E_TARGET_RUN","this command executes host code; build the selected target and run/test it on a matching machine; no emulator is configured");
}
void requireNativeHost(const BuildResult &result) {
  if(!result.hostCompatible)throw Error("E_TARGET_RUN","built artifact requires another OS/architecture ABI; run/test it on a matching machine; no emulator is configured");
}
}
