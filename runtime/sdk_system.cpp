#include "nex_sdk_system.h"
#include "nex_host.h"
#include "nex_platform.h"
#include <array>
#include <cstddef>
#include <chrono>
#include <cstdlib>
#if defined(_WIN32)
#include "nex_sdk_library.h"
#elif !defined(__wasm__)
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <sys/wait.h>
#include <sys/random.h>
#include <unistd.h>
#endif

namespace nexrt {
namespace {
Value asBytes(std::span<const uint8_t> data){return Value(bytes(ByteBuffer::copy(data)));}
Value asBytes(const std::string &text){
  return asBytes(std::span(reinterpret_cast<const uint8_t *>(text.data()),text.size()));
}

#if !defined(_WIN32) && !defined(__wasm__)
struct Pipe {
  int read=-1,write=-1;
  Pipe() {
    int ends[2];
#if defined(__linux__)
    if(::pipe2(ends,O_CLOEXEC)!=0)throw DataError("E_PROCESS","cannot open process output pipe");
#else
    if(::pipe(ends)!=0)throw DataError("E_PROCESS","cannot open process output pipe");
#endif
    for(int &end:ends) {
      const int replacement=::fcntl(end,F_DUPFD_CLOEXEC,3);
      if(replacement<0){::close(ends[0]);::close(ends[1]);throw DataError("E_PROCESS","cannot pin process pipe");}
      ::close(end);
      end=replacement;
    }
    read=ends[0];
    write=ends[1];
    const int flags=::fcntl(read,F_GETFL);
    if(flags<0||::fcntl(read,F_SETFL,flags|O_NONBLOCK)<0) {
      ::close(read);
      ::close(write);
      throw DataError("E_PROCESS","cannot configure process output pipe");
    }
  }
  Pipe(const Pipe &)=delete;
  ~Pipe(){closeFd(read);closeFd(write);}
  static void closeFd(int &fd){if(fd>=0){::close(fd);fd=-1;}}
};

struct Spawn {
  posix_spawn_file_actions_t files;
  posix_spawnattr_t attributes;
  pid_t child=-1;
  bool reaped=false;
  static void check(int code){if(code)throw DataError("E_PROCESS","cannot spawn configured executable");}
  Spawn() {
    check(posix_spawn_file_actions_init(&files));
    if(posix_spawnattr_init(&attributes)) {
      posix_spawn_file_actions_destroy(&files);
      throw DataError("E_PROCESS","cannot initialize process attributes");
    }
  }
  Spawn(const Spawn &)=delete;
  ~Spawn() {
    if(child>0){
      ::kill(-child,SIGKILL);
      if(!reaped)while(::waitpid(child,nullptr,0)<0&&errno==EINTR){}
    }
    posix_spawn_file_actions_destroy(&files);
    posix_spawnattr_destroy(&attributes);
  }
};

Value execute(const std::string &path,std::vector<std::string> args,int64_t timeout,size_t limit) {
  Pipe out,err;
  Spawn spawn;
  Spawn::check(posix_spawn_file_actions_addopen(&spawn.files,STDIN_FILENO,"/dev/null",O_RDONLY,0));
  Spawn::check(posix_spawn_file_actions_adddup2(&spawn.files,out.write,STDOUT_FILENO));
  Spawn::check(posix_spawn_file_actions_adddup2(&spawn.files,err.write,STDERR_FILENO));
  for(int fd:{out.read,err.read,out.write,err.write})Spawn::check(posix_spawn_file_actions_addclose(&spawn.files,fd));
  short flags=POSIX_SPAWN_SETPGROUP;
#ifdef POSIX_SPAWN_CLOEXEC_DEFAULT
  flags|=POSIX_SPAWN_CLOEXEC_DEFAULT;
#endif
#if defined(__GLIBC_PREREQ)
#if __GLIBC_PREREQ(2,34)
  Spawn::check(posix_spawn_file_actions_addclosefrom_np(&spawn.files,3));
#endif
#endif
  Spawn::check(posix_spawnattr_setflags(&spawn.attributes,flags));
  Spawn::check(posix_spawnattr_setpgroup(&spawn.attributes,0));
  std::vector<char *> argv;
  for(auto &argument:args)argv.push_back(argument.data());
  argv.push_back(nullptr);
  char *env[]={nullptr};
  pid_t child=0;
  Spawn::check(posix_spawn(&child,path.c_str(),&spawn.files,&spawn.attributes,argv.data(),env));
  spawn.child=child;
  Pipe::closeFd(out.write);
  Pipe::closeFd(err.write);

  const auto deadline=std::chrono::steady_clock::now()+std::chrono::milliseconds(timeout);
  std::array buffers{std::vector<uint8_t>{},std::vector<uint8_t>{}};
  std::array<int *,2> readers{&out.read,&err.read};
  int status=0;
  while(!spawn.reaped||out.read>=0||err.read>=0) {
    auto remaining=std::chrono::duration_cast<std::chrono::milliseconds>(deadline-std::chrono::steady_clock::now()).count();
    if(remaining<0)throw DataError("E_PROCESS_TIMEOUT","process exceeded its deadline");
    if(!spawn.reaped&&out.read<0&&err.read<0) {
      const auto result=::waitpid(child,&status,WNOHANG);
      if(result==child){spawn.reaped=true;spawn.child=-1;}
      else if(result<0&&errno!=EINTR)throw DataError("E_PROCESS","cannot wait for process");
    }
    if(spawn.reaped&&out.read<0&&err.read<0)break;
    pollfd descriptors[]{{out.read,POLLIN,0},{err.read,POLLIN,0}};
    const int ready=::poll(descriptors,2,int(std::clamp<int64_t>(remaining,1,20)));
    if(ready<0&&errno!=EINTR)throw DataError("E_PROCESS","cannot poll process output");
    for(size_t i=0;i<2;++i) {
      if(ready<=0||!(descriptors[i].revents&(POLLIN|POLLHUP|POLLERR)))continue;
      std::array<uint8_t,8192> chunk{};
      const auto count=::read(*readers[i],chunk.data(),chunk.size());
      if(count==0)Pipe::closeFd(*readers[i]);
      else if(count>0) {
        if(size_t(count)>limit-buffers[0].size()-buffers[1].size())
          throw DataError("E_PROCESS_OUTPUT","process output exceeds its limit");
        buffers[i].insert(buffers[i].end(),chunk.begin(),chunk.begin()+count);
      } else if(errno!=EAGAIN&&errno!=EWOULDBLOCK&&errno!=EINTR)throw DataError("E_PROCESS","cannot read process output");
    }
  }
  spawn.child=-1;
  auto fields=Data::make(Data::List);
  fields->values.push_back(asBytes(std::to_string(WIFEXITED(status)?WEXITSTATUS(status):128+WTERMSIG(status))));
  fields->values.push_back(asBytes(buffers[0]));
  fields->values.push_back(asBytes(buffers[1]));
  return Value(std::move(fields));
}
#elif defined(_WIN32)
struct WinHandle {
  HANDLE value=nullptr;
  WinHandle()=default;
  explicit WinHandle(HANDLE handle):value(handle){}
  WinHandle(const WinHandle &)=delete;
  ~WinHandle(){close();}
  void close(){if(value&&value!=INVALID_HANDLE_VALUE)CloseHandle(value);value=nullptr;}
  bool valid()const{return value&&value!=INVALID_HANDLE_VALUE;}
};
void winCheck(bool condition,const char *message){
  if(!condition)throw DataError("E_PROCESS",message);
}
struct WinPipe {
  WinHandle read,write;
  explicit WinPipe(SECURITY_ATTRIBUTES &security){
    winCheck(CreatePipe(&read.value,&write.value,&security,0),"cannot open process output pipe");
    winCheck(SetHandleInformation(read.value,HANDLE_FLAG_INHERIT,0),"cannot configure process output pipe");
  }
};
struct WinAttributes {
  std::vector<std::max_align_t> bytes;
  LPPROC_THREAD_ATTRIBUTE_LIST value=nullptr;
  WinAttributes() {
    SIZE_T size=0;
    InitializeProcThreadAttributeList(nullptr,1,0,&size);
    winCheck(size>0,"cannot size process handle list");
    bytes.resize((size+sizeof(std::max_align_t)-1)/sizeof(std::max_align_t));
    value=reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(bytes.data());
    winCheck(InitializeProcThreadAttributeList(value,1,0,&size),"cannot initialize process handle list");
  }
  ~WinAttributes(){if(value)DeleteProcThreadAttributeList(value);}
};

std::wstring quotedArgument(const std::wstring &argument) {
  std::wstring result=L"\"";
  size_t slashes=0;
  for(auto c:argument) {
    if(c==L'\\'){++slashes;continue;}
    if(c==L'"')result.append(slashes+1,L'\\');
    result.append(slashes,L'\\');
    result+=c;
    slashes=0;
  }
  result.append(slashes*2,L'\\');
  result+=L'"';
  return result;
}

Value execute(const std::string &path,std::vector<std::string> args,int64_t timeout,size_t limit) {
  SECURITY_ATTRIBUTES security{sizeof(security),nullptr,TRUE};
  WinPipe out(security),err(security);
  WinHandle input(CreateFileW(L"NUL",GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,&security,OPEN_EXISTING,0,nullptr));
  winCheck(input.valid(),"cannot open closed process input");
  WinHandle job(CreateJobObjectW(nullptr,nullptr));
  winCheck(job.valid(),"cannot create process job");
  JOBOBJECT_EXTENDED_LIMIT_INFORMATION info{};
  info.BasicLimitInformation.LimitFlags=JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
  winCheck(SetInformationJobObject(job.value,JobObjectExtendedLimitInformation,&info,sizeof(info)),"cannot initialize process job");
  WinAttributes attributes;
  HANDLE inherit[]{input.value,out.write.value,err.write.value};
  winCheck(UpdateProcThreadAttribute(attributes.value,0,PROC_THREAD_ATTRIBUTE_HANDLE_LIST,inherit,sizeof(inherit),nullptr,nullptr),
           "cannot restrict child handle inheritance");

  std::wstring line;
  for(const auto &arg:args){
    if(!line.empty())line+=L' ';
    line+=quotedArgument(platform::wide(arg));
  }
  if(line.size()>32766)throw DataError("E_PROCESS_LIMIT","UTF-16 command line exceeds Windows limit");
  STARTUPINFOEXW start{};
  start.StartupInfo.cb=sizeof(start);
  start.StartupInfo.dwFlags=STARTF_USESTDHANDLES;
  start.StartupInfo.hStdInput=input.value;
  start.StartupInfo.hStdOutput=out.write.value;
  start.StartupInfo.hStdError=err.write.value;
  start.lpAttributeList=attributes.value;
  wchar_t environment[2]{};
  PROCESS_INFORMATION child{};
  winCheck(CreateProcessW(platform::wide(path).c_str(),line.data(),nullptr,nullptr,TRUE,
    EXTENDED_STARTUPINFO_PRESENT|CREATE_UNICODE_ENVIRONMENT|CREATE_SUSPENDED|CREATE_NO_WINDOW,
    environment,nullptr,&start.StartupInfo,&child),"cannot start configured executable");
  WinHandle process(child.hProcess),thread(child.hThread);
  if(!AssignProcessToJobObject(job.value,process.value)) {
    TerminateProcess(process.value,1);
    WaitForSingleObject(process.value,INFINITE);
    throw DataError("E_PROCESS","cannot assign child process to its job");
  }
  winCheck(ResumeThread(thread.value)!=DWORD(-1),"cannot resume configured executable");
  out.write.close();
  err.write.close();

  const auto deadline=std::chrono::steady_clock::now()+std::chrono::milliseconds(timeout);
  std::array buffers{std::vector<uint8_t>{},std::vector<uint8_t>{}};
  std::array readers{&out.read,&err.read};
  bool finished=false;
  while(!finished||out.read.valid()||err.read.valid()) {
    const auto wait=WaitForSingleObject(process.value,0);
    winCheck(wait!=WAIT_FAILED,"cannot wait for process");
    finished=wait==WAIT_OBJECT_0;
    bool progressed=false;
    for(size_t i=0;i<readers.size();++i) {
      auto &reader=*readers[i];
      if(!reader.valid())continue;
      DWORD available=0;
      if(!PeekNamedPipe(reader.value,nullptr,0,nullptr,&available,nullptr)) {
        winCheck(GetLastError()==ERROR_BROKEN_PIPE,"cannot poll process output");
        reader.close();
        continue;
      }
      if(!available)continue;
      progressed=true;
      std::array<uint8_t,8192> chunk{};
      DWORD actual=0;
      winCheck(ReadFile(reader.value,chunk.data(),std::min(available,DWORD(chunk.size())),&actual,nullptr),"cannot read process output");
      if(actual>limit-buffers[0].size()-buffers[1].size())throw DataError("E_PROCESS_OUTPUT","process output exceeds its limit");
      buffers[i].insert(buffers[i].end(),chunk.begin(),chunk.begin()+actual);
    }
    if(finished&&!out.read.valid()&&!err.read.valid())break;
    if(std::chrono::steady_clock::now()>=deadline)throw DataError("E_PROCESS_TIMEOUT","process exceeded its deadline");
    if(!progressed)Sleep(2);
  }
  DWORD status=0;
  winCheck(GetExitCodeProcess(process.value,&status),"cannot read child exit status");
  auto fields=Data::make(Data::List);
  fields->values.push_back(asBytes(std::to_string(status)));
  fields->values.push_back(asBytes(buffers[0]));
  fields->values.push_back(asBytes(buffers[1]));
  return Value(std::move(fields));
}
#endif
}

Value sdkRandom(int64_t length) {
  if(length<0||length>1048576)return failure("E_RANDOM_LIMIT","random byte count must be 0..1048576");
  try {
    std::vector<uint8_t> data(length);
#if defined(_WIN32)
    static const SdkLibrary bcrypt{"bcrypt.dll"};
    auto random=bcrypt.load<LONG (*)(void *,unsigned char *,unsigned long,unsigned long)>("BCryptGenRandom");
    if(length&&random(nullptr,data.data(),data.size(),2)<0)return failure("E_RANDOM","system entropy unavailable");
#elif !defined(__wasm__)
    for(size_t i=0;i<data.size();i+=256)
      if(::getentropy(data.data()+i,std::min<size_t>(256,data.size()-i))!=0)
        return failure("E_RANDOM","system entropy unavailable");
#else
    if(length)return failure("E_RANDOM","no system entropy provider for this target");
#endif
    return success(asBytes(data));
  }catch(const DataError &error){return failure(error.code,error.message);}
}

Value sdkProcess(const std::string &tool,const Value &arguments,int64_t timeout,int64_t outputLimit,bool allowed) {
  try {
    if(!allowed)throw DataError("CAPABILITY","process calls require an operator grant outside HTTP handlers");
    if(tool.empty()||tool.size()>48||!std::all_of(tool.begin(),tool.end(),[](unsigned char c){
         return (c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_';
       }))throw DataError("E_PROCESS","tool ID must use uppercase ASCII, digits or underscores");
    if(timeout<1||timeout>60000||outputLimit<1||outputLimit>4194304)
      throw DataError("E_PROCESS_LIMIT","expected 1..60000 ms and 1..4194304 output bytes");
    const auto key="NEX_PROCESS_TOOL_"+tool;
    const auto grant=platform::environment(key);
    if(!grant||grant->empty())throw DataError("CAPABILITY","no operator grant for requested tool");
#if !defined(__wasm__)
    const auto &path=*grant;
#if defined(_WIN32)
    const bool drive=path.size()>=3&&((path[0]>='A'&&path[0]<='Z')||(path[0]>='a'&&path[0]<='z'))&&
                     path[1]==':'&&(path[2]=='\\'||path[2]=='/');
    if(!drive&&!path.starts_with("\\\\"))throw DataError("CAPABILITY","process grant must specify an absolute executable path");
#else
    if(path.front()!='/')throw DataError("CAPABILITY","process grant must specify an absolute executable path");
#endif
    const auto &source=arguments.object->values;
    if(source.size()>64)throw DataError("E_PROCESS_LIMIT","too many process arguments");
    std::vector<std::string> args{path};
    size_t total=path.size();
    for(const auto &value:source) {
      const auto &arg=value.object->text;
      if(arg.find('\0')!=std::string::npos||arg.size()>4096||total+arg.size()>32768)
        throw DataError("E_PROCESS_LIMIT","process arguments are invalid or too long");
      total+=arg.size();
      args.push_back(arg);
    }
    return success(execute(path,std::move(args),timeout,outputLimit));
#else
    (void)arguments;
    throw DataError("E_PROCESS_TARGET","process supervision is unavailable on this target");
#endif
  }catch(const DataError &error){return failure(error.code,error.message);}
}
}

extern "C" {
static nexrt::Handle *randomCall(int64_t length,nexrt::SourceLocation location) {
  return nexrt::hostValue(location,[&]{return nexrt::sdkRandom(length);});
}
static nexrt::Handle *processCall(nexrt::Handle *tool,nexrt::Handle *arguments,int64_t timeout,int64_t limit,
                                 nexrt::SourceLocation location) {
  return nexrt::hostValue(location,[&]{
    return nexrt::sdkProcess(nexrt::readHandle(tool).object->text,nexrt::readHandle(arguments),timeout,limit,!nexrt::inRequestScope());
  });
}
nexrt::Handle *nex_sdk_random(int64_t length,int64_t line){return randomCall(length,line);}
nexrt::Handle *nex_sdk_random_at(int64_t length,int64_t line,const nexrt::NativeSite *site){return randomCall(length,{line,site});}
nexrt::Handle *nex_sdk_process(nexrt::Handle *tool,nexrt::Handle *args,int64_t timeout,int64_t limit,int64_t line){
  return processCall(tool,args,timeout,limit,line);
}
nexrt::Handle *nex_sdk_process_at(nexrt::Handle *tool,nexrt::Handle *args,int64_t timeout,int64_t limit,int64_t line,
                                  const nexrt::NativeSite *site){return processCall(tool,args,timeout,limit,{line,site});}
}
