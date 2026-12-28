#pragma once
#include "nex_source_error.h"
#include "nex_value.h"
#include <memory>
#include <new>
#include <functional>
#include <chrono>
#include <optional>
#include <string_view>

namespace nexrt {
struct Handle;
// Only the HTTP host binds this interface, for the lifetime of a single
// handler on its owner thread. Worker and standalone contexts have no grant.
struct HttpOperationControl {
  static inline thread_local HttpOperationControl *current=nullptr;
  virtual Value apply(int64_t action,const std::string &owner,const std::string &key,
                      const std::string &group)=0;
};
// One invocation may keep two reusable output blocks. The only time a block
// is writable is when no published immutable value (including a slice) owns it.
class ByteWorkspace {
  struct Block {
    std::shared_ptr<uint8_t[]> memory;
    size_t size=0;
  };
  std::array<Block,2> spare;
public:
  using Memory=std::shared_ptr<uint8_t[]>;
  static constexpr size_t maximumBlock=4u<<20;
  // Only direct, single-field dense results use these envelopes.
  // An observed record or slice never becomes a writable destination.
  std::array<ValueOwner<Data>,2> envelopes;
  ValueOwner<Data> acquireEnvelope(const Data &model){
    if(model.kind!=Data::Record || model.values.size()!=1)return Data::make(model);
    for(auto &entry:envelopes){
      if(!entry)entry=Data::make(model);
      if(entry.unique() && entry->names==model.names && entry->text==model.text &&
         entry->ordinal==model.ordinal && entry->code==model.code && entry->taskCode==model.taskCode){
        return entry;
      }
    }
    return Data::make(model);
  }
  uint8_t *recycle(Value &payload,size_t count){
    if(!payload.object || !payload.object.unique() || payload.object->kind!=Data::Bytes)return nullptr;
    const auto &view=byteBuffer(payload.object);
    // Exactly the pool and this unobserved whole-buffer view. A slice,
    // a retained byte value or a different allocation prevents reuse.
    if(view.offset || view.count!=count || view.storage.use_count()!=2)return nullptr;
    for(auto &b:spare)
      if(b.size==count && b.memory.get()==view.storage.get() && b.memory.use_count()==2)
        return b.memory.get();
    return nullptr;
  }
  Memory acquire(size_t count){
    if(!count)return {};
    if(count<=maximumBlock){
      Block *candidate=nullptr;
      for(auto &block:spare){
        if(block.memory && block.memory.use_count()!=1)continue;
        if(block.size==count)return block.memory;
        if(!candidate || !block.memory)candidate=&block;
      }
      if(candidate){
        // Cache-line alignment avoids split loads/stores in wide kernels.
        constexpr auto alignment=std::align_val_t(64);
        auto *data=static_cast<uint8_t*>(::operator new[](count,alignment));
        candidate->memory=Memory(data,[](uint8_t *p)noexcept{
          ::operator delete[](p,std::align_val_t(64));
        });
        candidate->size=count;
        return candidate->memory;
      }
    }
#if defined(__cpp_lib_smart_ptr_for_overwrite) && __cpp_lib_smart_ptr_for_overwrite >= 202002L
    return std::make_shared_for_overwrite<uint8_t[]>(count);
#else
    // C++20 compilers using libstdc++ 11 still lack the shared array overload.
    return Memory(new uint8_t[count]);
#endif
  }
  static ByteBuffer publish(Memory &&block,size_t count){
    if(!count)return {};
    const auto *base=block.get();
    return ByteBuffer(std::shared_ptr<const uint8_t>(std::move(block),base),0,count);
  }
};
bool hasNumericFrame()noexcept;
ByteWorkspace *numericWorkspace();
struct Trap : std::runtime_error {
  std::string code; int64_t line;
  Trap(std::string code,std::string message,int64_t line):std::runtime_error(std::move(message)),code(std::move(code)),line(line){}
};
// Rich locations are an additive internal runtime ABI. Legacy exported helpers
// and the original Trap layout remain available to trusted C/C++ hosts.
// Compiler-private 64-bit descriptor layout, mirrored by MLIR constant globals.
// Function hashes are shared by all sites in that function. Serialization is cold.
struct NativeFunctionSite {const char *functionHash,*sourceHash,*compilerBuild;};
struct NativeSite {const NativeFunctionSite *function;const char *site,*kind;int64_t begin,end;};
static_assert(sizeof(NativeFunctionSite)==24&&sizeof(NativeSite)==40);
struct SourceLocation {
  int64_t line=0;const NativeSite *site=nullptr;
  SourceLocation(int64_t line=0,const NativeSite *site=nullptr):line(line),site(site){}
  operator int64_t()const{return line;}
};
struct LocatedTrap : Trap {
  std::string source;
  LocatedTrap(const Trap &trap,std::string source);
};
// New runtime failures carry their explicit message length in a derived type.
// The layouts and C-string entry points of Trap/LocatedTrap remain unchanged.
struct MessageTrap : Trap {
  std::string message;
  MessageTrap(std::string code,std::string message,int64_t line)
      :Trap(std::move(code),"",line),message(std::move(message)){}
  const char *what()const noexcept override{return message.c_str();}
};
struct LocatedMessageTrap : LocatedTrap {
  std::string message;
  LocatedMessageTrap(std::string code,std::string message,int64_t line,std::string source)
      :LocatedTrap(Trap(std::move(code),"",line),std::move(source)),message(std::move(message)){}
  const char *what()const noexcept override{return message.c_str();}
};
inline std::string_view trapMessage(const Trap &trap)noexcept{
  if(auto value=dynamic_cast<const MessageTrap*>(&trap))return value->message;
  if(auto value=dynamic_cast<const LocatedMessageTrap*>(&trap))return value->message;
  return trap.what();
}
[[noreturn]] void propagateTrap(const Trap &trap,SourceLocation location);
void printNativeTrap(const char *code,const char *message,int64_t line,const std::string &source,const char *request=nullptr)noexcept;
void printNativeTrapText(std::string_view code,std::string_view message,int64_t line,const std::string &source,const char *request=nullptr)noexcept;
void printNativeSourceException(const NativeSourceException &,const char *request=nullptr)noexcept;
// Trusted runtime boundary. Resource/handle pointers are never NEX source values.
class RequestScope;
// Matching-runtime host owner. Invocation controls and temporary handles end at
// each RequestScope; references and resource bindings live until explicit close.
// Construction, activation and close are thread-affine; cancel() is thread-safe.
class PersistentRequestContext {
  friend class RequestScope;
  struct Impl;std::shared_ptr<Impl> impl;
public:
  explicit PersistentRequestContext(size_t resourceLimit=4096);
  ~PersistentRequestContext();
  PersistentRequestContext(const PersistentRequestContext&)=delete;
  PersistentRequestContext &operator=(const PersistentRequestContext&)=delete;
  void close();
  bool cancel()noexcept;
  bool closed()const noexcept;
};
class RequestScope {
  friend class PersistentRequestContext;
  friend struct ParallelAccess;
  friend struct TaskAccess;
  friend void *managedReferenceContext(void *(*)(void *),void *,void (*)(void *)noexcept,bool);
  struct Control;
  struct Impl;std::shared_ptr<Impl> impl;
  std::shared_ptr<PersistentRequestContext::Impl> persistent;
  RequestScope(std::shared_ptr<Control> control,const std::atomic<bool> *workerStop);
  uint64_t checkExecution(int64_t line,bool forceCancellation,bool consumeStep,
                          bool scalarBlock=false,uint64_t requested=1);
  void *referenceContext(void *(*create)(void *),void *,void (*destroy)(void *)noexcept,bool exclusive);
public:
  explicit RequestScope(uint64_t budget=1000000,uint64_t timeoutMs=5000);
  RequestScope(PersistentRequestContext &,uint64_t budget,uint64_t timeoutMs);
  ~RequestScope();
  RequestScope(const RequestScope&)=delete;
  RequestScope &operator=(const RequestScope&)=delete;
  void cancel();
  void setCancellation(std::function<bool()> check);
  // Optional host poll for strictly bounded arithmetic blocks. A normal
  // forced poll is always performed at host and transaction boundaries.
  void setLoopCancellation(std::function<bool()> check);
  void poll(int64_t line=0,bool forceCancellation=true);
  enum class Loop { Ordinary, Scalar, Compact, Reduction };
  void chargeReduction(int64_t count,int64_t line);
  void computationStep(int64_t line){checkExecution(line,false,true,true);}
  int64_t loopLimit(int64_t begin,int64_t end,int64_t line,Loop kind=Loop::Ordinary);
  std::chrono::steady_clock::time_point deadline() const noexcept;
  void track(Handle*);
  void untrack(Handle*);
  ResourceDomain &bindResources(const ResourceDomain &capability);
};
Handle *makeHandle(const Value &value);
MappedWindow *spareLocalWindow()noexcept;
const uint8_t *pinLocalWindow(MappedWindow window);
void dropLocalWindow(const uint8_t *address)noexcept;
Value readHandle(const Handle *handle);
// Matching-runtime internal source-error transport; no authority is promoted.
Handle *makeSourceErrorHandle(const NativeSourceException &error);
NativeSourceException readSourceErrorHandle(const Handle *handle);
[[noreturn]] void runtimeFail(const char *code,const char *message,int64_t line);
[[noreturn]] void runtimeFail(const char *code,const char *message,SourceLocation location);
[[noreturn]] void runtimeFailText(std::string_view code,std::string_view message,SourceLocation location);
bool inRequestScope();
std::optional<std::chrono::steady_clock::time_point> currentRequestDeadline() noexcept;
void pollHostOperation(int64_t line);
void registerRuntimeCleanup(void (*cleanup)() noexcept);
void cleanupRuntimeResources();
// Private application/request-owned reference attachment. Creation is synchronous;
// its no-throw destructor runs after source handles retire on every exit.
// Creation cannot reenter; reuse requires the same factory/destructor pair;
// a closed attachment cannot be revived, including during its destructor.
// Request owners take precedence over their enclosing application and retire
// their heap after source handles. Task transfer/module reference returns remain
// separate contracts; native request entries return only scalar status/diagnostics.
void *managedReferenceContext(void *(*create)(void *),void *argument,
    void (*destroy)(void *)noexcept,bool exclusive=false);
template<class F> auto hostOperation(SourceLocation line,F operation)->decltype(operation()){
  try{return operation();}
  catch(const NativeSourceException &){throw;}
  catch(const Trap &trap){propagateTrap(trap,line);}
  catch(const DataError &e){runtimeFailText(e.code,e.message,line);}
  catch(const std::bad_alloc &){runtimeFail("E_MEMORY","allocation failed",line);}
  catch(const std::exception &){runtimeFail("E_RUNTIME","host value operation failed",line);}
}
template<class F> Handle *hostValue(SourceLocation line,F operation){
  return hostOperation(line,[&]{return makeHandle(operation());});
}
}
extern "C" {
// Compiler-private owned-function boundary. It preserves caller values, moves
// the kept result to the parent owner and cleans all other function temporaries.
// A trusted application or RequestScope must enclose every boundary.
int64_t nex_owned_enter();
int64_t nex_owned_enter_at(const nexrt::NativeSite *site);
void nex_owned_leave(int64_t token,nexrt::Handle *kept);
void nex_owned_leave_at(int64_t token,nexrt::Handle *kept,const nexrt::NativeSite *site);
// Private lexical owner transfer, used only by the exception experiment.
void nex_owned_promote(nexrt::Handle *handle,int64_t token);
void nex_owned_promote_at(nexrt::Handle *handle,int64_t token,const nexrt::NativeSite *site);
void nex_release(nexrt::Handle *handle);
void nex_runtime_finish();
// Compiler-generated application thunk: i64(argc, argv), returning process code.
int64_t nex_application_run(void *entry,int64_t argc,const char *const *argv);
void nex_poll(int64_t line);
}
