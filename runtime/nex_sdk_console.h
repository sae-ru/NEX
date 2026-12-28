#pragma once
#include "nex_value.h"
#include <cstdio>
#include <cerrno>
#include <mutex>
#include <array>
#include <atomic>
#ifdef _WIN32
#include "nex_platform.h"
#include <io.h>
#else
#include <unistd.h>
#endif

namespace nexrt::sdk_console {
struct Invocation {
  int64_t count;
  const char *const *arguments;
  const Invocation *previous;
  static inline thread_local const Invocation *current=nullptr;
  Invocation(int64_t count,const char *const *arguments):count(count),arguments(arguments),previous(current){current=this;}
  Invocation(const Invocation &)=delete;
  ~Invocation(){current=previous;}
};

// One standalone service dispatches one event at a time. The dispatcher
// publishes before starting the group and clears only after all workers join.
using NotificationArguments = std::array<std::string,3>;
inline std::atomic<const NotificationArguments*> notificationArguments{nullptr};

inline Value args() {
  try {
    auto values=Data::make(Data::List);
    if(auto event=notificationArguments.load()){
      for(const auto &field:*event)values->values.emplace_back(string(field));
      return success(Value(std::move(values)));
    }
    if(!Invocation::current)return success(Value(std::move(values)));
    size_t total=0;
    bool leading=true;
    auto append=[&](std::string value,bool hasNext){
      if(leading&&value=="--nex-foreign")return hasNext?2:1;
      leading=false;
      if(values->values.size()>=4096||value.size()>1048576-total)
        throw DataError("E_CLI_LIMIT","command line exceeds its argument or byte budget");
      total+=value.size();
      values->values.emplace_back(string(std::move(value)));
      return 1;
    };
#ifdef _WIN32
    auto library=LoadLibraryExW(L"shell32.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    if(!library)throw DataError("E_CLI","cannot read Unicode command line");
    struct Module { HMODULE handle; ~Module(){FreeLibrary(handle);} } module{library};
    using Parse=LPWSTR *(WINAPI *)(LPCWSTR,int *);
    const auto parse=reinterpret_cast<Parse>(GetProcAddress(library,"CommandLineToArgvW"));
    int count=0;
    auto raw=parse?parse(GetCommandLineW(),&count):nullptr;
    if(!raw)throw DataError("E_CLI","cannot read Unicode command line");
    struct Arguments { LPWSTR *value; ~Arguments(){LocalFree(value);} } owned{raw};
    for(int i=1;i<count;)
      i+=int(append(platform::utf8(raw[i]),i+1<count));
#else
    const auto &scope=*Invocation::current;
    for(int64_t i=1;i<scope.count;)
      i+=int64_t(append(scope.arguments[i],i+1<scope.count));
#endif
    return success(Value(std::move(values)));
  }catch(const DataError &error){return failure(error.code,error.message);}
}

inline Value read(int64_t maximum) {
  if(maximum<1||maximum>1048576)return failure("E_CLI_LIMIT","stdin read size must be 1..1048576");
  std::vector<uint8_t> result(static_cast<size_t>(maximum));
  int64_t count;
  do {
#ifdef _WIN32
    count=::_read(::_fileno(stdin),result.data(),static_cast<unsigned>(result.size()));
#else
    count=::read(::fileno(stdin),result.data(),result.size());
#endif
  }while(count<0&&errno==EINTR);
  if(count<0)return failure("E_CLI_IO","cannot read stdin");
  return success(Value(bytes(ByteBuffer::copy(std::span(result).first(static_cast<size_t>(count))))));
}

inline Value write(FILE *stream,const ByteBuffer &data) {
  if(data.length()>1048576)return failure("E_CLI_LIMIT","stream write exceeds one MiB");
  static std::mutex output;
  std::lock_guard lock(output);
  const auto value=data.view();
  size_t written=0;
  while(written<value.size()) {
    const auto count=std::fwrite(value.data()+written,1,value.size()-written,stream);
    if(!count)return failure("E_CLI_IO","cannot write standard stream");
    written+=count;
  }
  if(std::fflush(stream))return failure("E_CLI_IO","cannot flush standard stream");
  return success(Value(int64_t(written)));
}
inline Value call(int64_t operation,int64_t number,const Value &data,bool application) {
  if(!application&&!(notificationArguments.load()&&operation!=1))return failure("CAPABILITY","standard streams belong to the CLI application");
  switch(operation){
    case 0:return args();
    case 1:return read(number);
    case 2:return write(stdout,byteBuffer(data.object));
    case 3:return write(stderr,byteBuffer(data.object));
    default:return failure("E_INTERNAL","unknown standard stream operation");
  }
}

}
