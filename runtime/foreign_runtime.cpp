#include "nex_foreign_abi.h"
#include "nex_foreign.h"
#include "nex_host.h"
#include <cstring>
namespace {
thread_local std::unique_ptr<nexrt::ForeignScope> standaloneForeign;
void resetStandaloneForeign()noexcept{standaloneForeign.reset();nexrt::resetForeignScopes();}
}
static void impl_nex_foreign_configure(int64_t argc,const char *const *argv, nexrt::SourceLocation location){
  return nexrt::hostOperation(location,[&]() -> void {
  nexrt::hostOperation(location,[&]{
    if(argc<0||argc>65536||(!argv&&argc))throw nexrt::DataError("E_FFI_GRANT","invalid native argument vector");
    std::string path;
    for(int64_t i=1;i<argc;++i){if(!argv[i])throw nexrt::DataError("E_FFI_GRANT","invalid native argument vector");
      if(std::strcmp(argv[i],"--nex-foreign")!=0)continue;
      if(!path.empty()||i+1>=argc||!argv[i+1])throw nexrt::DataError("E_FFI_GRANT","--nex-foreign requires one operator catalogue");
      auto size=::strnlen(argv[++i],4097);if(!size||size>4096)throw nexrt::DataError("E_FFI_GRANT","invalid operator catalogue path");path.assign(argv[i],size);
    }
    if(path.empty())path=nexrt::packagedForeignCatalogue();
    if(!path.empty()){
      nexrt::registerRuntimeCleanup(resetStandaloneForeign);
      if(standaloneForeign)throw nexrt::DataError("E_FFI_SCOPE","native foreign configuration is already initialized");
      standaloneForeign=std::make_unique<nexrt::ForeignScope>(nexrt::loadForeignLibraries(path));
    }
  });
});
}
extern "C" void nex_foreign_configure(int64_t argc,const char *const *argv){return impl_nex_foreign_configure(argc, argv, nexrt::SourceLocation{});}
extern "C" void nex_foreign_configure_at(int64_t argc,const char *const *argv, const nexrt::NativeSite *nex_site){return impl_nex_foreign_configure(argc, argv, nexrt::SourceLocation{0,nex_site});}
// The caller retains its argument for the entire synchronous operation.
// Keeping a Value here also pins it across cancellation callbacks.
static nexrt::Handle *invokeUnaryHeap(const char *binding,int64_t size,nexrt::Handle *arg,
                                       nexrt::SourceLocation location){
  return nexrt::hostValue(location,[&]{
    if(!binding||size<=0||size>1048576)throw nexrt::DataError("E_FFI_BINDING","invalid native foreign binding length");
    if(!arg)throw nexrt::DataError("E_FFI_TYPE","missing native foreign argument");
    auto value=nexrt::readHandle(arg);
    std::function<void()> poll;
    if(nexrt::inRequestScope())poll=[location]{nexrt::pollHostOperation(location);};
    else nexrt::registerRuntimeCleanup(nexrt::resetForeignScopes);
    auto result=nexrt::invokeScopedForeign(std::string_view(binding,size_t(size)),
        std::span<const nexrt::Value>(&value,1),std::move(poll));
    if(result.tag!=nexrt::Value::Object || !result.object)
      throw nexrt::DataError("E_FFI_TYPE","foreign result must be an owned value");
    return result;
  });
}
extern "C" nexrt::Handle *nex_foreign_unary_heap_at(const char *binding,int64_t size,
    nexrt::Handle *arg,int64_t line,const nexrt::NativeSite *site){
  return invokeUnaryHeap(binding,size,arg,{line,site});
}
extern "C" nexrt::Handle *nex_foreign_unary_heap(const char *binding,int64_t size,
    nexrt::Handle *arg,int64_t line){
  return invokeUnaryHeap(binding,size,arg,line);
}
static nexrt::Handle * impl_nex_foreign_invoke(const char *binding,int64_t size,
                                            nexrt::Handle *arguments,nexrt::SourceLocation line){
  return nexrt::hostOperation(line,[&]() -> nexrt::Handle * {
  return nexrt::hostValue(line,[&]{
    if(!nexrt::inRequestScope())nexrt::registerRuntimeCleanup(nexrt::resetForeignScopes);
    if(!binding||size<=0||size>1048576)throw nexrt::DataError("E_FFI_BINDING","invalid native foreign binding length");
    if(!arguments)throw nexrt::DataError("E_FFI_TYPE","native foreign argument pack is absent");
    auto values=nexrt::readHandle(arguments);
    if(!values.object||values.object->kind!=nexrt::Data::List)throw nexrt::DataError("E_FFI_TYPE","native foreign argument pack must be a list");
    std::function<void()> poll;
    if(nexrt::inRequestScope())poll=[line]{nexrt::pollHostOperation(line);};
    auto result=nexrt::invokeScopedForeign(std::string_view(binding,size_t(size)),values.object->values,std::move(poll));
    // The generated adapter extracts its checked scalar/heap result and releases
    // this internal box. Even unit results never become a source value.
    auto box=nexrt::Data::make(nexrt::Data::List);box->values.push_back(std::move(result));return nexrt::Value(std::move(box));
  });
});
}
extern "C" nexrt::Handle * nex_foreign_invoke(const char *binding,int64_t size,
                                            nexrt::Handle *arguments,int64_t line){return impl_nex_foreign_invoke(binding, size, arguments, line);}
extern "C" nexrt::Handle * nex_foreign_invoke_at(const char *binding,int64_t size,
                                            nexrt::Handle *arguments,int64_t line, const nexrt::NativeSite *nex_site){return impl_nex_foreign_invoke(binding, size, arguments, nexrt::SourceLocation{line,nex_site});}
static int64_t resourceOperation(nexrt::Handle *handle,nexrt::SourceLocation line,bool close){
  return nexrt::hostOperation(line,[&]() -> int64_t {
    auto value=nexrt::readHandle(handle);auto resource=nexrt::externalResource(value.object);
    nexrt::pollHostOperation(line);return close?resource.close():resource.isOpen();
  });
}
extern "C" int64_t nex_resource_close(nexrt::Handle *handle,int64_t line){return resourceOperation(handle,line,true);}
extern "C" int64_t nex_resource_close_at(nexrt::Handle *handle,int64_t line,const nexrt::NativeSite *site){return resourceOperation(handle,nexrt::SourceLocation{line,site},true);}
extern "C" int64_t nex_resource_is_open(nexrt::Handle *handle,int64_t line){return resourceOperation(handle,line,false);}
extern "C" int64_t nex_resource_is_open_at(nexrt::Handle *handle,int64_t line,const nexrt::NativeSite *site){return resourceOperation(handle,nexrt::SourceLocation{line,site},false);}
