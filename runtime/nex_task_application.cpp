#include "nex_task_application.h"
#ifdef NEX_MANAGED_TASKS
#include "nex_cell_host.h"
#endif
#include <limits>
#ifdef NEX_ASYNC_SQL_ENABLED
#include "nex_sdk_sql.h"
#include "nex_sdk_console.h"
#endif

namespace nexrt {
namespace {
TaskBody applicationTask(TaskGroup &group,Value,Value closure,const void *context){
  if(closure.tag!=Value::Object||!closure.object||closure.object->kind!=Data::Closure||!closure.object->taskCode)
    throw DataError("E_TASK_STATE","application task descriptor is absent");
  auto &code=*static_cast<const TaskCodeDescriptor*>(closure.object->taskCode);
  if(!context)throw DataError("E_TASK_STATE","application task host context is absent");
  auto host=*static_cast<const std::shared_ptr<const TaskFrameHostContext>*>(context);
  return executeTaskFrame(group,NativeTaskFrame(code,{},closure,std::move(host)));
}
bool usesResourceRegions(const TaskCodeDescriptor &code){
#ifdef NEX_ASYNC_SQL_ENABLED
  if(managedReferenceTaskABI(code.abi))return true;
#endif
  return code.requirements&(taskCodeImageForeign|taskCodeImageFileStream);
}
struct ConfiguredTaskHost {
  std::unique_ptr<FileScope> files;
  std::shared_ptr<TaskFrameHostContext> context;
};
ConfiguredTaskHost configuredTaskHost(const TaskCodeDescriptor &code){
  ConfiguredTaskHost result;
  auto context=std::make_shared<TaskFrameHostContext>();

  if(code.requirements&(taskCodeImageFileRead|taskCodeImageFileWrite)){
    if(!inFileScope())result.files=std::make_unique<FileScope>(true);
    if(code.requirements&taskCodeImageFileRead)context->fileReads=captureFileReadGrant(true);
    if(code.requirements&taskCodeImageFileWrite)context->fileWrites=captureFileWriteGrant(true);
  }
  if(code.requirements&taskCodeImageForeign){
#ifdef NEX_FOREIGN_ENABLED
    context->foreign=captureForeignScope(true);
    context->foreignCleanup=std::make_shared<ResourceExecutor>(ResourceExecutorLimits{4096,64,8*1048576});
#else
    throw DataError("E_TASK_STATE","task foreign image has no linked foreign adapter");
#endif
  }
  if(code.requirements&taskCodeImageFileStream){
#ifdef NEX_FOREIGN_ENABLED
    context->fileCleanup=context->foreignCleanup;
#endif
    if(!context->fileCleanup)context->fileCleanup=std::make_shared<ResourceExecutor>(ResourceExecutorLimits{64,64,8*1048576});
  }
  result.context=std::move(context);return result;
}
struct HttpTaskInvocation {
  const TaskCodeDescriptor &code;
  std::shared_ptr<const TaskFrameHostContext> host;
};
TaskBody httpRequestTask(TaskGroup &group,Value request,Value,const void *context){
  if(!context)throw DataError("E_TASK_STATE","HTTP task invocation is absent");
  const auto &invocation=*static_cast<const HttpTaskInvocation*>(context);
  return executeTaskFrame(group,NativeTaskFrame(invocation.code,{std::move(request)},Value{},invocation.host));
}
bool httpString(const Value &value){return value.tag==Value::Object&&value.object&&value.object->kind==Data::String;}
bool httpRecord(const Value &value,std::string_view type,const std::vector<std::string> &names){
  return value.tag==Value::Object&&value.object&&value.object->kind==Data::Record&&
         value.object->text==type&&value.object->names==names&&value.object->values.size()==names.size();
}
bool httpHeaders(const Value &value){
  if(!value.object||value.object->kind!=Data::List)return false;
  for(const auto &field:value.object->values){
    if(!httpRecord(field,"std::http::Header",{"name","value"})||
       !httpString(field.object->values[0])||!httpString(field.object->values[1]))return false;
  }
  return true;
}
void httpRequestValue(const Value &value,bool fileHttp,bool api){
  if(api){
    if(!httpRecord(value,"std::http::ApiRequest",{"method","path","query","body","user","request_id","headers"}))
      throw DataError("E_TASK_HTTP_REQUEST","invalid API request");
    const auto &fields=value.object->values;
    for(size_t i:{0,1,2,4,5})if(!httpString(fields[i]))throw DataError("E_TASK_HTTP_REQUEST","invalid API text");
    if(!fields[3].object||fields[3].object->kind!=Data::Bytes||!httpHeaders(fields[6]))
      throw DataError("E_TASK_HTTP_REQUEST","invalid API body or headers");
    return;
  }
  static const std::vector<std::string> names={"method","path","query","body","user","request_id"};
  static const std::vector<std::string> fileNames={"method","path","query","user","request_id",
    "content_type","parts","headers","cookies","fields","csrf","objects","jobs","event"};
  if(!httpRecord(value,fileHttp?"std::http_files::Request":"std::http::Request",fileHttp?fileNames:names))
    throw DataError("E_TASK_HTTP_REQUEST","HTTP task requires the exact checked Request layout");
  for(size_t i=0;i<6;++i)if(!httpString(value.object->values[i]))
    throw DataError("E_TASK_HTTP_REQUEST","HTTP task Request requires string fields");
}
void httpResponseValue(const Value &value,bool fileHttp,bool api){
  if(api){
    if(!httpRecord(value,"std::http::ApiResponse",{"status","body","content_type","headers"}))
      throw DataError("E_TASK_HTTP_RESPONSE","invalid API response");
    const auto &fields=value.object->values;
    if(fields[0].tag!=Value::Integer||!fields[1].object||fields[1].object->kind!=Data::Bytes||
       !httpString(fields[2])||!httpHeaders(fields[3]))
      throw DataError("E_TASK_HTTP_RESPONSE","invalid API body or headers");
    return;
  }
  static const std::vector<std::string> names={"status","body","content_type"};
  static const std::vector<std::string> fileNames={"status","body","content_type",
    "action","object","location","cookies","data","job_key"};
  if(!httpRecord(value,fileHttp?"std::http_files::Response":"std::http::Response",fileHttp?fileNames:names)||
     value.object->values[0].tag!=Value::Integer||!httpString(value.object->values[1])||!httpString(value.object->values[2]))
    throw DataError("E_TASK_HTTP_RESPONSE","HTTP task must return the exact checked Response layout");
}
}
static Handle *executeTaskHttpRequestImpl(const TaskCodeDescriptor &code,Handle *request,
    std::shared_ptr<const TaskFrameHostContext> host,unsigned workers,bool sourceErrors,bool fileHttp=false){
  if(!inRequestScope())throw DataError("E_TASK_SCOPE","HTTP task requires its caller's active request scope");
  return hostValue({},[&]{
    if(workers<1||workers>maximumTaskExecutionWorkers)throw DataError("E_OPTION","HTTP task requires1..16 workers");
    if((sourceErrors?!sourceExceptionTaskABI(code.abi):code.abi!=taskCodeStreamABI)||!validTaskCodeRequirements(code.abi,code.requirements)||
       (code.requirements&(taskCodeDeclaredTask|taskCodeServer))!=(taskCodeDeclaredTask|taskCodeServer)||
       code.parameterCount!=1||code.captureCount||code.resultKind!=3)
      throw DataError("E_TASK_HTTP_ABI",sourceErrors?"private source HTTP task requires a private025 server/task Request-to-Response descriptor":"HTTP task requires a server/task ABI5 Request-to-Response descriptor");
    if(!request)throw DataError("E_TASK_HTTP_REQUEST","HTTP task Request handle is absent");
    auto input=readHandle(request);
    const bool api=!fileHttp&&input.object&&input.object->text=="std::http::ApiRequest";
    httpRequestValue(input,fileHttp,api);
    const auto operations=code.requirements&(taskCodeImageFileRead|taskCodeImageFileWrite|taskCodeImageForeign|taskCodeImageFileStream);
    if(operations&&!host)throw DataError("E_TASK_HOST","HTTP task IO requires an explicit captured host context");
#ifndef NEX_FOREIGN_ENABLED
    if(code.requirements&taskCodeImageForeign)throw DataError("E_TASK_HOST","HTTP task image has no linked foreign adapter");
#endif
    if(!host)host=std::make_shared<TaskFrameHostContext>();
    HttpTaskInvocation invocation{code,std::move(host)};
    auto ownedGroup=[&]() -> std::unique_ptr<TaskGroup>{
      if(managedReferenceTaskABI(code.abi)){
#ifdef NEX_MANAGED_TASKS
        return std::make_unique<TaskGroup>(managedTaskOwnerExecution(),4096,TaskExternalLimits{},bool(operations),sourceErrors);
#else
        throw DataError("E_TASK_STATE","managed HTTP tasks require their matching cell runtime");
#endif
      }
      return std::make_unique<TaskGroup>(workers,4096,TaskExternalLimits{},bool(operations),sourceErrors);
    }();
    auto &group=*ownedGroup;
    if(usesResourceRegions(code))
      group.enableResourceRegions({},true,bool(code.requirements&taskCodeImageFileStream));
    auto root=group.spawnWithContext(httpRequestTask,&invocation,std::move(input),{});
    auto result=group.join(root);group.finish();httpResponseValue(result,fileHttp,api);
    return result;
  });
}
Handle *executeTaskHttpRequest(const TaskCodeDescriptor &code,Handle *request,
    std::shared_ptr<const TaskFrameHostContext> host,unsigned workers){return executeTaskHttpRequestImpl(code,request,std::move(host),workers,publicSourceExceptionTaskABI(code.abi));}
Handle *executeSourceExceptionTaskHttpRequest(const TaskCodeDescriptor &code,Handle *request,
    std::shared_ptr<const TaskFrameHostContext> host,unsigned workers){return executeTaskHttpRequestImpl(code,request,std::move(host),workers,true);}
Handle *executeConfiguredSourceExceptionTaskHttpRequest(const TaskCodeDescriptor &code,Handle *request,unsigned workers){
  if(!inRequestScope())throw DataError("E_TASK_SCOPE","HTTP task requires its caller's active request scope");
  auto configured=configuredTaskHost(code);
  return executeSourceExceptionTaskHttpRequest(code,request,configured.context,workers);
}
Handle *executeConfiguredTaskHttpRequest(const TaskCodeDescriptor &code,Handle *request,unsigned workers){
  if(!inRequestScope())throw DataError("E_TASK_SCOPE","HTTP task requires its caller's active request scope");
  auto configured=configuredTaskHost(code);
  return executeTaskHttpRequest(code,request,configured.context,workers);
}
Handle *executeConfiguredTaskFileHttpRequest(const TaskCodeDescriptor &code,Handle *request,unsigned workers){
  if(!inRequestScope())throw DataError("E_TASK_SCOPE","HTTP task requires its caller's active request scope");
  auto configured=configuredTaskHost(code);
  return executeTaskHttpRequestImpl(code,request,configured.context,workers,publicSourceExceptionTaskABI(code.abi),true);
}
int64_t executeTaskApplication(const TaskCodeDescriptor &code,SourceLocation location){
  return executeTaskApplication(code,TaskExecutionLimits{},location);
}
static int64_t executeTaskApplicationImpl(const TaskCodeDescriptor &code,const TaskExecutionLimits &limits,SourceLocation location,bool sourceErrors){
  return hostOperation(location,[&]() -> int64_t {
    if(!validTaskExecutionLimits(limits))throw DataError("E_OPTION","invalid task execution limits");
    // NativeTaskFrame performs the full ABI/slot validation before scheduling.
    // The public process entry has the same no-argument i64/unit contract as an
    // ordinary executable, regardless of whether its entry suspends.
    if(code.parameterCount||code.captureCount||(code.resultKind!=0&&code.resultKind!=4))
      throw DataError("E_ENTRY","task application entry must take no arguments and return i64 or unit");
    if(!validTaskCodeRequirements(code.abi,code.requirements)||sourceExceptionTaskABI(code.abi)!=sourceErrors)
      throw DataError("E_TASK_STATE","invalid task application descriptor ABI/requirements");
#ifdef NEX_TASK_PROFILE_ENABLED
    taskProfileEffectiveLimits(limits);
#endif
    RequestScope request(limits.steps,limits.timeoutMs);
    auto configured=configuredTaskHost(code);auto context=configured.context;
    const bool managed=managedReferenceTaskABI(code.abi);
    const bool io=code.requirements&(taskCodeImageFileRead|taskCodeImageFileWrite|taskCodeImageForeign|taskCodeImageFileStream);
    auto ownedGroup=[&]() -> std::unique_ptr<TaskGroup>{
      if(managed){
#ifdef NEX_MANAGED_TASKS
        return std::make_unique<TaskGroup>(managedTaskOwnerExecution(),4096,TaskExternalLimits{},io,sourceErrors);
#else
        throw DataError("E_TASK_STATE","managed task application requires its matching cell runtime");
#endif
      }
      return std::make_unique<TaskGroup>(limits.workers,4096,TaskExternalLimits{},io,sourceErrors);
    }();
    auto &group=*ownedGroup;
    if(usesResourceRegions(code))group.enableResourceRegions({},true,bool(code.requirements&taskCodeImageFileStream));
    auto environment=Data::make(Data::Closure);
    environment->taskCode=&code;
    std::shared_ptr<const TaskFrameHostContext> retained=context;
    auto root=group.spawnWithContext(applicationTask,&retained,{},Value(std::move(environment)));
    auto result=group.join(root);
    group.finish();
    if(result.tag!=Value::Integer||(code.resultKind==4&&result.scalar!=0))
      throw DataError("E_TASK_STATE","task application returned an invalid process result");
    // Local Value, TaskGroup and RequestScope destruct in that order. Every
    // worker, parked frame and owned scope is gone before application_finish
    // checks the process-wide managed-value invariant.
    return result.scalar;
  });
}
int64_t executeTaskApplication(const TaskCodeDescriptor &code,const TaskExecutionLimits &limits,SourceLocation location){return executeTaskApplicationImpl(code,limits,location,publicSourceExceptionTaskABI(code.abi));}
int64_t executeSourceExceptionTaskApplication(const TaskCodeDescriptor &code,const TaskExecutionLimits &limits,SourceLocation location){return executeTaskApplicationImpl(code,limits,location,true);}
static int64_t standalone(const TaskCodeDescriptor &code,const TaskExecutionLimits &limits,
                          SourceLocation location,int argc,const char *const *argv){
  std::vector<std::string> channels;
  for(int i=1;i<argc;++i){
    std::string_view option(argv[i]);
    if(option=="--")break;
    if(option!="--nex-pg-listen")continue;
    if(++i==argc||channels.size()==32||
       std::find(channels.begin(),channels.end(),argv[i])!=channels.end())
      throw DataError("E_OPTION","--nex-pg-listen requires up to 32 distinct channel names");
    channels.emplace_back(argv[i]);
  }
  if(channels.empty())return executeTaskApplication(code,limits,location);
#ifdef NEX_ASYNC_SQL_ENABLED
  return runPostgresService(channels,[&](std::string channel,std::string payload,int pid){
    const sdk_console::NotificationArguments event{std::move(channel),std::move(payload),std::to_string(pid)};
    struct Reset { ~Reset(){sdk_console::notificationArguments.store(nullptr);} } reset;
    sdk_console::notificationArguments.store(&event);
    return executeTaskApplication(code,limits,location);
  });
#else
  throw DataError("E_OPTION","--nex-pg-listen requires a task application linked with std/sql");
#endif
}
}
extern "C" {
int64_t nex_task_source_exception_application_execute_limits_at(const nexrt::TaskCodeDescriptor *code,int64_t argc,const char *const *argv,int64_t steps,int64_t timeoutMs,int64_t workers,const nexrt::NativeSite *site){
  return nexrt::hostOperation({0,site},[&]() -> int64_t {
    if(!code||argc<0||argc>std::numeric_limits<int>::max()||steps<=0||timeoutMs<=0||workers<=0||workers>nexrt::maximumTaskExecutionWorkers)throw nexrt::DataError("E_OPTION","invalid private source-task application arguments");
    auto limits=nexrt::parseTaskExecutionArguments({uint64_t(steps),uint64_t(timeoutMs),unsigned(workers)},int(argc),argv);
    // Archived and experimental descriptors use the dedicated source-error
    // entry. Only public task descriptors participate in service dispatch.
    if(!nexrt::publicSourceExceptionTaskABI(code->abi))
      return nexrt::executeSourceExceptionTaskApplication(*code,limits,{0,site});
    return nexrt::standalone(*code,limits,{0,site},int(argc),argv);
  });
}
int64_t nex_task_application_execute_at(const nexrt::TaskCodeDescriptor *code,const nexrt::NativeSite *site){
  auto location=nexrt::SourceLocation{0,site};
  return nexrt::hostOperation(location,[&]() -> int64_t {
    if(!code)throw nexrt::DataError("E_ENTRY","task application descriptor is absent");
    return nexrt::executeTaskApplication(*code,location);
  });
}
int64_t nex_task_application_execute(const nexrt::TaskCodeDescriptor *code){return nex_task_application_execute_at(code,nullptr);}
int64_t nex_task_application_execute_limits_at(const nexrt::TaskCodeDescriptor *code,int64_t argc,const char *const *argv,int64_t steps,int64_t timeoutMs,int64_t workers,const nexrt::NativeSite *site){
  auto location=nexrt::SourceLocation{0,site};
  return nexrt::hostOperation(location,[&]() -> int64_t {
    if(steps<=0||timeoutMs<=0||workers<=0||workers>nexrt::maximumTaskExecutionWorkers||argc<0||argc>std::numeric_limits<int>::max())
      throw nexrt::DataError("E_OPTION","invalid compiled task limits or application argument count");
    const nexrt::TaskExecutionLimits configured{uint64_t(steps),uint64_t(timeoutMs),unsigned(workers)};
    auto limits=nexrt::parseTaskExecutionArguments(configured,int(argc),argv);
#ifdef NEX_TASK_PROFILE_ENABLED
    nexrt::taskProfileLimits(configured,limits);
#endif
    if(!code)throw nexrt::DataError("E_ENTRY","task application descriptor is absent");
    return nexrt::standalone(*code,limits,location,int(argc),argv);
  });
}
int64_t nex_task_application_execute_limits(const nexrt::TaskCodeDescriptor *code,int64_t argc,const char *const *argv,int64_t steps,int64_t timeoutMs,int64_t workers){
  return nex_task_application_execute_limits_at(code,argc,argv,steps,timeoutMs,workers,nullptr);
}
}
