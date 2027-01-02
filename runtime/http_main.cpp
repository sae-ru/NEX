#ifdef _WIN32
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#endif
#define CPPHTTPLIB_OPENSSL_SUPPORT
#define CPPHTTPLIB_REQUEST_URI_MAX_LENGTH 2048
#ifdef NEX_HTTP_FILE_HANDLER
#define CPPHTTPLIB_REGEX_ROUTE_PATH_MAX_LENGTH CPPHTTPLIB_REQUEST_URI_MAX_LENGTH
#endif
#include "third_party/httplib.h"
#include "nex_host.h"
#include "nex_io.h"
#include "nex_json.h"
#include "nex_auth.h"
#ifndef NEX_HTTP_FILE_HANDLER
#include "nex_oidc.h"
#endif
#include "nex_incident.h"
#include "nex_http_queue.h"
#ifdef _WIN32
#include "nex_host_windows.h"
#endif
#ifdef NEX_HTTP_FILES_ENABLED
#include "nex_files.h"
#endif
#if defined(NEX_HTTP_API_HANDLER) && !defined(_WIN32)
#include "nex_http_realtime.h"
#ifdef NEX_ASYNC_SQL_ENABLED
#include "nex_sdk_sql.h"
#endif
#endif
#ifdef NEX_HTTP_FILE_HANDLER
#include "nex_http_files.h"
#include "nex_http_forms.h"
#include "nex_http_media.h"
#include "nex_http_realtime.h"
#include "nex_http_jobs.h"
#endif
#if defined(NEX_PRIVATE_TASK_PROFILE_HTTP) || defined(NEX_TASK_PROFILE_ENABLED)
#include "nex_profile.h"
#endif
#ifdef NEX_ASYNC_TASKS
#include "nex_task_limits.h"
#endif
#ifdef NEX_FOREIGN_ENABLED
#include "nex_foreign.h"
#endif
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <array>
#include <csignal>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <regex>


#ifdef NEX_ASYNC_TASKS
extern "C" nexrt::Handle *nex_server_task_dispatch(nexrt::Handle *request,unsigned workers);
extern "C" const nexrt::TaskExecutionLimits *nex_server_task_limits();
#if defined(NEX_TASK_PROFILE_ENABLED) && !defined(NEX_PRIVATE_TASK_PROFILE_HTTP)
extern "C" void nex_server_task_profile_prepare();
#endif
#ifdef NEX_PUBLIC_HTTP_TASK_DEBUG
extern "C" void nex_server_task_debug_prepare();
#endif
#else
extern "C" nexrt::Handle *nex_server_dispatch(nexrt::Handle *request);
#endif
namespace {
namespace fs=std::filesystem;
std::atomic<bool> interrupted{false};
// A socket probe can cost more than thousands of register operations.
// Only coalesce probes inside compiler-proven scalar loops. All ordinary
// polls still check the live socket, including the poll before commit.
struct ArithmeticPoll {
  const httplib::Request &request;
  std::chrono::steady_clock::time_point next{};
  bool cancelled(){
    if(interrupted)return true;
    auto now=std::chrono::steady_clock::now();
    if(now<next)return false;
    if(request.is_connection_closed())return true;
    next=now+std::chrono::microseconds(500);
    return false;
  }
};
static_assert(std::atomic<bool>::is_always_lock_free);
void signal(int){interrupted=1;}
#ifndef NEX_HTTP_FILE_HANDLER
bool telemetryEnabled(const char *key){
  auto value=std::getenv(key);
  return value&&std::string_view(value)=="1";
}

uint64_t slowRequestMicros(){
  const auto raw=std::getenv("NEX_HTTP_SLOW_MS");
  if(!raw)return 0;
  std::string_view value(raw);
  unsigned milliseconds=0;
  const auto parsed=std::from_chars(value.data(),value.data()+value.size(),milliseconds);
  if(parsed.ec!=std::errc{}||parsed.ptr!=value.data()+value.size()||milliseconds>300000)
    throw std::runtime_error("NEX_HTTP_SLOW_MS must be in 0..300000");
  return uint64_t(milliseconds)*1000;
}

struct HttpLatency {
  static constexpr std::array<uint64_t,10> bounds{1000,5000,10000,25000,50000,100000,250000,500000,1000000,5000000};
  std::array<uint64_t,bounds.size()+1> buckets{};
  uint64_t count=0,sum=0;
  void observe(uint64_t micros){
    ++count;sum+=micros;
    ++buckets[size_t(std::lower_bound(bounds.begin(),bounds.end(),micros)-bounds.begin())];
  }
  void append(std::string &body,std::string_view phase) const {
    const auto label=std::string("{phase=\"")+std::string(phase)+"\"";
    uint64_t cumulative=0;
    for(size_t i=0;i<buckets.size();++i){
      cumulative+=buckets[i];
      const auto bound=i==bounds.size()?std::string("+Inf"):std::to_string(bounds[i]/1000000.0);
      body+="nex_request_duration_seconds_bucket"+label+",le=\""+bound+"\"} "+std::to_string(cumulative)+"\n";
    }
    body+="nex_request_duration_seconds_sum"+label+"} "+std::to_string(sum/1000000.0)+"\n";
    body+="nex_request_duration_seconds_count"+label+"} "+std::to_string(count)+"\n";
  }
};

struct HttpDiagnostics {
  using Context=std::shared_ptr<const nexrt::IncidentContext>;
  const bool metrics,traces;
  const uint64_t slow;
  std::mutex mutex;
  std::multimap<std::string,Context> active;
  std::array<HttpLatency,5> latency;
  uint64_t poolContentions=0;

  HttpDiagnostics():metrics(telemetryEnabled("NEX_HTTP_METRICS")),
    traces(telemetryEnabled("NEX_INCIDENT_TRACE")&&nex_application_identity()),slow(slowRequestMicros()){}
  bool enabled() const {return metrics||traces;}
  void append(std::string &body){
    static constexpr std::array<std::string_view,5> phases{"http.queue","http.handler","sql.queue","sql.pool","sql.execute"};
    std::lock_guard lock(mutex);
    body+="# TYPE nex_request_duration_seconds histogram\n";
    for(size_t i=0;i<phases.size();++i)latency[i].append(body,phases[i]);
    body+="# TYPE nex_sql_pool_contentions_total counter\nnex_sql_pool_contentions_total "+std::to_string(poolContentions)+"\n";
  }
  static std::string record(const nexrt::IncidentContext &request,const nexrt::IncidentSnapshot &timing,
                            uint64_t elapsed,std::string_view state){
    const auto *identity=nex_application_identity();
    if(!identity)return {};
    const auto &observed=timing.observed;
    auto stage="http.handler";
    if(state=="active"){
      if(timing.operation&&observed.phase!=nexrt::SqlPhase::Finished){
        if(observed.phase==nexrt::SqlPhase::Pool)stage="sql.pool";
        else if(observed.phase==nexrt::SqlPhase::Execute)stage="sql.execute";
        else stage="sql.queue";
      }
    }else{
      const uint64_t sql=timing.sqlQueued+timing.pool+timing.execution;
      const uint64_t other=elapsed-std::min(elapsed,sql);
      const std::array stages{request.httpQueue,other,timing.sqlQueued,timing.pool,timing.execution};
      static constexpr std::array names{"http.queue","http.handler","sql.queue","sql.pool","sql.execute"};
      stage=names[size_t(std::max_element(stages.begin(),stages.end())-stages.begin())];
    }
    std::string text="{\"schema\":\"nex.incident/1\",\"trace_id\":"+nexrt::quoted(request.trace)+
      ",\"request_id\":"+nexrt::quoted(request.request)+",\"application\":"+identity+
      ",\"state\":"+nexrt::quoted(std::string(state))+",\"stage\":"+nexrt::quoted(stage)+
      ",\"duration_ms\":"+std::to_string((request.httpQueue+elapsed)/1000)+
      ",\"timings_us\":{\"http.queue\":"+std::to_string(request.httpQueue)+
      ",\"http.handler\":"+std::to_string(elapsed)+",\"sql.queue\":"+std::to_string(timing.sqlQueued)+
      ",\"sql.pool\":"+std::to_string(timing.pool)+",\"sql.execute\":"+std::to_string(timing.execution)+
      "},\"pool_contentions\":"+std::to_string(timing.poolContentions);
    if(timing.operation&&timing.operation->site&&timing.operation->site->site){
      text+=",\"task_id\":"+std::to_string(timing.operation->task)+
        ",\"operation_site\":"+nexrt::quoted(timing.operation->site->site)+",\"caller_sites\":[";
      bool first=true;
      for(const auto *caller:timing.operation->callers){
        if(!caller||!caller->site)continue;
        if(!first)text+=',';
        first=false;text+=nexrt::quoted(caller->site);
      }
      text+=']';
    }
    return text+'}';
  }

  class Request {
    HttpDiagnostics &diagnostics;
  public:
    Context context;
    Request(HttpDiagnostics &diagnostics,Context selected):diagnostics(diagnostics),context(std::move(selected)){
      if(!context||context->trace.empty())return;
      std::lock_guard lock(diagnostics.mutex);
      diagnostics.active.emplace(context->trace,context);
    }
    ~Request() noexcept {
      if(!context)return;
      const auto elapsed=nexrt::incidentMicros(nexrt::IncidentClock::now()-context->started);
      try{
        {
          std::lock_guard lock(diagnostics.mutex);
          auto [first,last]=diagnostics.active.equal_range(context->trace);
          for(auto item=first;item!=last;++item)
            if(item->second==context){diagnostics.active.erase(item);break;}
        }
        const auto timing=context->sample();
        if(diagnostics.metrics){
          std::lock_guard lock(diagnostics.mutex);
          const std::array durations{context->httpQueue,elapsed,timing.sqlQueued,timing.pool,timing.execution};
          for(size_t i=0;i<durations.size();++i)diagnostics.latency[i].observe(durations[i]);
          diagnostics.poolContentions+=timing.poolContentions;
        }
        if(diagnostics.slow&&elapsed+context->httpQueue>=diagnostics.slow&&!context->trace.empty()){
          const auto line=record(*context,timing,elapsed,"slow")+'\n';
          std::fwrite(line.data(),1,line.size(),stderr);
        }
      }catch(...){/* Telemetry cannot affect the response. */}
    }
    Request(const Request &)=delete;
  };
};

std::string incidentTraceId(std::string_view parent){
  auto hex=[](char c){return (c>='0'&&c<='9')||(c>='a'&&c<='f');};
  if(parent.size()==55&&parent.starts_with("00-")&&parent[35]=='-'&&parent[52]=='-'){
    auto trace=parent.substr(3,32),span=parent.substr(36,16),flags=parent.substr(53,2);
    if(std::all_of(trace.begin(),trace.end(),hex)&&std::all_of(span.begin(),span.end(),hex)&&
       std::all_of(flags.begin(),flags.end(),hex)&&trace.find_first_not_of('0')!=std::string_view::npos&&
       span.find_first_not_of('0')!=std::string_view::npos)return std::string(trace);
  }
  std::array<unsigned char,16> random{};
  if(RAND_bytes(random.data(),int(random.size()))!=1)return {};
  const char digits[]="0123456789abcdef";std::string trace;
  for(auto value:random){trace+=digits[value>>4];trace+=digits[value&15];}
  return trace;
}
#endif
std::string read(const std::string &path){std::ifstream file(path,std::ios::binary);if(!file)throw std::runtime_error("cannot read configured file");return {std::istreambuf_iterator<char>(file),{}};}
std::array<unsigned char,32> digest(const std::string &token){
  std::array<unsigned char,32> out{};unsigned size=0;
  if(EVP_Digest(token.data(),token.size(),out.data(),&size,EVP_sha256(),nullptr)!=1||size!=out.size())throw std::runtime_error("token digest failed");return out;
}
struct Credential {std::string user;std::array<unsigned char,32> hash;};
std::vector<Credential> credentials(const std::string &path){
  auto result=nexrt::decodeJSON(read(path),nexrt::authenticationSchema);if(!nexrt::isSuccess(result))throw std::runtime_error("invalid authentication file");
  auto data=nexrt::unwrap(result).object;
  if(data->values[0].object->text!="nex.auth/1")throw std::runtime_error("unsupported authentication file version");
  std::vector<Credential> out;std::set<std::array<unsigned char,32>> seen;
  for(const auto &item:data->values[1].object->values){
    auto user=item.object->values[0].object->text,text=item.object->values[1].object->text;
    if(user.empty()||user.size()>256||user.find('\0')!=std::string::npos||text.size()!=64)throw std::runtime_error("invalid authentication entry");
#ifdef NEX_HTTP_FILE_HANDLER
    if(user==nexrt::http_files::guestOwner)throw std::runtime_error("reserved authentication entry");
#endif
    Credential entry;entry.user=std::move(user);
    auto hex=[](char c)->unsigned {if(c>='0'&&c<='9')return c-'0';if(c>='a'&&c<='f')return c-'a'+10;throw std::runtime_error("token hashes must be lowercase SHA256 hex");};
    for(size_t i=0;i<32;++i)entry.hash[i]=static_cast<unsigned char>((hex(text[i*2])<<4)|hex(text[i*2+1]));
    if(!seen.insert(entry.hash).second)throw std::runtime_error("duplicate authentication token hash");out.push_back(std::move(entry));
  }
  if(out.empty()||out.size()>1024)throw std::runtime_error("authentication requires 1..1024 token entries");return out;
}
std::optional<std::string> authenticateToken(const std::string &token,const std::vector<Credential> &entries){
  auto hash=digest(token);std::optional<std::string> user;
  for(const auto &entry:entries)if(CRYPTO_memcmp(hash.data(),entry.hash.data(),hash.size())==0)user=entry.user;
  return user;
}
std::optional<std::string> authenticate(const httplib::Request &request,const std::vector<Credential> &entries){
  if(request.get_header_value_count("Authorization")!=1)return {};
  auto text=request.get_header_value("Authorization");if(text.size()<8||text.size()>256)return {};
  auto scheme=text.substr(0,7);std::transform(scheme.begin(),scheme.end(),scheme.begin(),[](unsigned char c){return char(std::tolower(c));});
  return scheme=="bearer "?authenticateToken(text.substr(7),entries):std::nullopt;
}
void error(httplib::Response &response,int status,const std::string &code,const std::string &id=""){
  response.status=status;response.set_content("{\"error\":{\"code\":"+nexrt::quoted(code)+",\"message\":\"request failed\"},\"request_id\":"+nexrt::quoted(id)+"}","application/json; charset=utf-8");response.set_header("Cache-Control","no-store");
}
bool inside(const fs::path &path,const fs::path &root){auto relative=path.lexically_relative(root);for(const auto &part:relative)if(part=="..")return false;return !relative.is_absolute();}
bool corsOrigin(const std::string &value){
  if(value=="capacitor://localhost")return true;
  if(value.size()>300)return false;
  static const std::regex pattern(R"((https?)://([a-z0-9.-]+)(:([1-9][0-9]{0,4}))?)");
  std::smatch match;if(!std::regex_match(value,match,pattern))return false;
  auto host=match[2].str();if(host.size()>253)return false;
  size_t begin=0;do {auto end=host.find('.',begin);if(end==std::string::npos)end=host.size();auto label=host.substr(begin,end-begin);
    if(label.empty()||label.size()>63||label.front()=='-'||label.back()=='-')return false;
    begin=end+1;
  }while(begin<=host.size());
  if(match[4].matched){auto port=std::stoi(match[4].str());if(port>65535||(match[1]=="https"&&port==443)||(match[1]=="http"&&port==80))return false;}
  return true;
}
bool corsMethod(const std::string &method){return method=="GET"||method=="HEAD"||method=="POST"||method=="PUT"||method=="PATCH"||method=="DELETE"||method=="OPTIONS";}
bool corsHeaders(const httplib::Request &request){
  auto count=request.get_header_value_count("Access-Control-Request-Headers");if(count==0)return true;if(count!=1)return false;
  auto value=request.get_header_value("Access-Control-Request-Headers");if(value.empty()||value.size()>128)return false;
  size_t begin=0;std::set<std::string> seen;
  do {auto end=value.find(',',begin);if(end==std::string::npos)end=value.size();auto name=value.substr(begin,end-begin);
    auto first=name.find_first_not_of(" \t"),last=name.find_last_not_of(" \t");if(first==std::string::npos)return false;name=name.substr(first,last-first+1);
    std::transform(name.begin(),name.end(),name.begin(),[](unsigned char c){return char(std::tolower(c));});
    if((name!="authorization"&&name!="content-type")||!seen.insert(name).second)return false;
    begin=end+1;
  }while(begin<=value.size());return true;
}
#ifdef NEX_HTTP_API_HANDLER
// A registration never leaves the request that owns it. The mutex serializes
// admission, the first cancellation mark, and the final decision to commit.
// No database operation, socket access or NEX callback runs under the lock.
class OperationRegistry {
  struct Entry {
    std::string owner,key,group;
    std::atomic<bool> marked{false};
  };
  std::mutex mutex;
  std::vector<Entry *> active;
  const size_t limit;
public:
  explicit OperationRegistry(size_t capacity):limit(capacity){active.reserve(capacity);}

  class Request final : public nexrt::HttpOperationControl {
    OperationRegistry &registry;
    const bool mayCancel;
    Entry entry;
    bool registered=false;
    static nexrt::Value number(int64_t value){return nexrt::success(nexrt::Value(value));}
    bool finish(){
      std::lock_guard lock(registry.mutex);
      std::erase(registry.active,&entry);
      registered=false;
      return entry.marked.load();
    }
  public:
    Request(OperationRegistry &host,bool post):registry(host),mayCancel(post){
      if(current)throw std::logic_error("nested HTTP operation context");
      current=this;
    }
    Request(const Request &)=delete;
    ~Request(){
      current=nullptr;
      if(registered)finish();
    }
    nexrt::Value apply(int64_t action,const std::string &owner,const std::string &key,
                       const std::string &group) override {
      if(action==1||action==4){
        if(!registered)return nexrt::failure("E_HTTP_OPERATION","no active operation");
        return number(action==1?entry.marked.load():finish());
      }
      if(owner.empty()||owner.size()>256||key.empty()||key.size()>256||group.size()>256)
        return nexrt::failure("E_HTTP_KEY","invalid operation key length");
      if(action==0){
        if(registered)return nexrt::failure("E_HTTP_DUPLICATE","request already registered");
        entry.owner=owner;
        entry.key=key;
        entry.group=group;
        entry.marked=false;
        std::lock_guard lock(registry.mutex);
        for(auto *item:registry.active)
          if(item->owner==owner&&item->key==key)
            return nexrt::failure("E_HTTP_DUPLICATE","operation already active");
        if(registry.active.size()>=registry.limit)
          return nexrt::failure("E_HTTP_BUSY","operation registry is full");
        registry.active.push_back(&entry);
        registered=true;
        return number(1);
      }
      if(!mayCancel||(action!=2&&action!=3))
        return nexrt::failure("E_HTTP_METHOD","cancellation requires POST");
      int64_t changed=0;
      {
        std::lock_guard lock(registry.mutex);
        for(auto *item:registry.active)
          if(item->owner==owner&&(action==2?item->key:item->group)==key&&!item->marked.exchange(true))
            ++changed;
      }
      return number(changed);
    }
  };
};

std::string lowerHeader(std::string name){
  for(auto &c:name)if(c>='A'&&c<='Z')c=char(c+32);
  return name;
}

nexrt::Value incomingHeaders(const httplib::Request &request){
  auto headers=nexrt::Data::make(nexrt::Data::List);
  for(const auto &[name,value]:request.headers){
    auto lower=lowerHeader(name);
    if(lower=="x-nex-proxy-key")continue;
    auto field=nexrt::Data::make(nexrt::Data::Record);
    field->text="std::http::Header";
    field->names={"name","value"};
    field->values={nexrt::Value(nexrt::string(lower)),nexrt::Value(nexrt::string(value))};
    headers->values.emplace_back(std::move(field));
  }
  return nexrt::Value(std::move(headers));
}

// Validate the complete list before publishing even one application header.
httplib::Headers outgoingHeaders(const nexrt::Value &value){
  static const std::set<std::string> reserved={
    "connection","content-length","content-type","keep-alive","proxy-connection","te",
    "trailer","transfer-encoding","upgrade","x-request-id","x-trace-id","x-content-type-options"};
  static const std::regex token("[a-zA-Z0-9!#$%&'*+.^_`|~-]+");
  httplib::Headers headers;
  size_t size=0;
  if(value.object->values.size()>128)throw nexrt::Trap("E_RESPONSE","too many headers",0);
  for(const auto &field:value.object->values){
    const auto &name=field.object->values.at(0).object->text;
    const auto &text=field.object->values.at(1).object->text;
    size+=name.size()+text.size()+4;
    if(name.size()>128||size>65536||!std::regex_match(name,token)||
       !std::all_of(text.begin(),text.end(),[](unsigned char c){return c>=32&&c!=127;}))
      throw nexrt::Trap("E_RESPONSE","invalid response header",0);
    auto key=lowerHeader(name);
    if(reserved.contains(key)||key.starts_with("access-control-")||
       ((key=="location"||key=="content-range")&&headers.count(key)))
      throw nexrt::Trap("E_RESPONSE","conflicting response header",0);
    headers.emplace(name,text);
  }
  return headers;
}
#endif

struct Config {
  std::string metricsAuth;
  bool handlerAuth=false;
  std::set<std::string> apiPrefixes,apiPaths,apiGets,apiSockets,apiOrigins;
  std::vector<std::string> apiChannels;
  size_t apiOperations=0;
  size_t apiLimit=1024*1024;
  std::string host="127.0.0.1",auth,database,assets,cert,key,foreign,filesRoot;
  bool filesWritable=false,filesWriteSpecified=false;
  std::string apiProxyKeyFile;
#ifndef NEX_HTTP_FILE_HANDLER
  std::string oidcFile;
  std::shared_ptr<nex_oidc::Sessions> oidc;
#endif
  std::optional<std::array<unsigned char,32>> apiProxyKey;
  std::set<std::string> cors;
  int maxConnections=512,keepAliveSeconds=2,keepAliveRequests=100;
  int port=8080,workers=8,queue=64;uint64_t budget=1000000,timeout=5000;
#ifdef NEX_HTTP_FILE_HANDLER
  std::string fileHttpPrefix,fileHttpOrigin;
  std::string fileGuestRoute,fileManageRoute,fileCollectionRoute,fileLinkDigestPath;
  std::array<unsigned char,32> fileLinkDigest{};
  std::string fileHttpFfmpeg;
  size_t fileHttpLimit=350485760;
  unsigned fileHttpTimeout=300000;
  unsigned mediaTimeout=90;
  bool fileHttpLimitSpecified=false,fileHttpTimeoutSpecified=false;
  bool mediaTimeoutSpecified=false;
  bool realtime=false;
  bool durableJobs=false;
#endif
#ifdef NEX_ASYNC_TASKS
  nexrt::TaskExecutionLimits taskLimits;
#endif
};
Config config(int argc,char **argv){
  Config c;
#ifdef NEX_ASYNC_TASKS
  auto ceilings=nex_server_task_limits();
  if(!ceilings)throw std::runtime_error("compiled HTTP task limits are absent");
  c.taskLimits=nexrt::parseTaskExecutionArguments(*ceilings,argc,argv);
#endif
  for(int i=1;i<argc;++i){
    std::string option=argv[i];if(i+1==argc)throw std::runtime_error("server option requires a value");std::string value=argv[++i];
#ifdef NEX_ASYNC_TASKS
    // The shared parser above validates the reserved namespace, duplicate
    // arguments and immutable ceilings before the server opens any resources.
    if(option.starts_with("--nex-task-"))continue;
#endif
#ifdef NEX_HTTP_API_HANDLER
    if(option=="--metrics-auth"){
      if(!c.metricsAuth.empty()||value.empty())throw std::runtime_error("--metrics-auth requires one credential file");
      c.metricsAuth=value;
      continue;
    }
    if(option=="--api-pg-listen"){
#if defined(NEX_ASYNC_SQL_ENABLED) && !defined(_WIN32)
      static const std::regex channel("[a-zA-Z_][a-zA-Z_0-9]{0,62}");
      if(!std::regex_match(value,channel)||c.apiChannels.size()>=32||
         std::find(c.apiChannels.begin(),c.apiChannels.end(),value)!=c.apiChannels.end())
        throw std::runtime_error("--api-pg-listen expects up to 32 distinct PostgreSQL channels");
      c.apiChannels.push_back(value);
      continue;
#else
      throw std::runtime_error("--api-pg-listen requires a POSIX API handler using asynchronous SQL");
#endif
    }
    if(option=="--api-auth"){
      if(c.handlerAuth||value!="handler")throw std::runtime_error("--api-auth requires handler");
      c.handlerAuth=true;continue;
    }
    if(option=="--api-prefix"||option=="--api-path"||option=="--api-get"||option=="--api-websocket"){
      static const std::regex literal(R"(/([a-zA-Z0-9_-]+/)*[a-zA-Z0-9_-]+/?)");
      if(value.size()>100||(option=="--api-prefix"&&value.ends_with("/"))||value=="/health"||value.starts_with("/health/")||
         value=="/metrics"||value.starts_with("/metrics/")||
         (!(option=="--api-get"&&value=="/")&&!std::regex_match(value,literal)))
        throw std::runtime_error(option+" requires a literal application path");
      auto &paths=option=="--api-prefix"?c.apiPrefixes:option=="--api-path"?c.apiPaths:
                  option=="--api-get"?c.apiGets:c.apiSockets;
      if(!paths.insert(value).second||paths.size()>64)
        throw std::runtime_error("duplicate or excessive API routes");
      continue;
    }
    if(option=="--api-origin"){
      if(!value.starts_with("http")||!corsOrigin(value)||!c.apiOrigins.insert(value).second||c.apiOrigins.size()>16)
        throw std::runtime_error("invalid WebSocket origin");
      continue;
    }
    if(option=="--api-body-limit"){
      size_t limit=0;
      const auto end=value.data()+value.size();
      auto parsed=std::from_chars(value.data(),end,limit);
      if(parsed.ec!=std::errc{}||parsed.ptr!=end||!limit||limit>64*1024*1024)
        throw std::runtime_error("--api-body-limit must be 1..67108864");
      c.apiLimit=limit;continue;
    }
#endif
#ifdef NEX_HTTP_FILE_HANDLER
    if(option=="--http-realtime"){
      if(c.realtime||value!="on")throw std::runtime_error("--http-realtime requires on");
      c.realtime=true;continue;
    }
    if(option=="--http-jobs"){
      if(c.durableJobs||value!="on")throw std::runtime_error("--http-jobs requires on");
      c.durableJobs=true;continue;
    }
    if(option=="--http-files-prefix"){
      static const std::regex prefix(R"(/([a-zA-Z0-9_-]+/)*[a-zA-Z0-9_-]+)");
      if(!c.fileHttpPrefix.empty()||value.size()>100||value=="/health"||!std::regex_match(value,prefix))
        throw std::runtime_error("--http-files-prefix requires one literal path prefix other than /health");
      c.fileHttpPrefix=value;continue;
    }
    if(option=="--http-files-origin"){
      if(!c.fileHttpOrigin.empty()||!value.starts_with("http")||!corsOrigin(value))
        throw std::runtime_error("--http-files-origin requires one exact HTTP(S) origin");
      c.fileHttpOrigin=value;continue;
    }
    if(option=="--http-files-guest-upload"||option=="--http-files-manage"||
       option=="--http-files-guest-collection"){
      auto &route=option=="--http-files-manage"?c.fileManageRoute:
        option=="--http-files-guest-collection"?c.fileCollectionRoute:c.fileGuestRoute;
      static const std::regex exact(R"(/([a-zA-Z0-9_-]+/)*[a-zA-Z0-9_-]+)");
      if(!route.empty()||value.size()>150||!std::regex_match(value,exact))
        throw std::runtime_error("guest file operations require an exact route");
      route=value;continue;
    }
    if(option=="--http-files-link-digest"){
      if(!c.fileLinkDigestPath.empty()||!fs::path(value).is_absolute())
        throw std::runtime_error("--http-files-link-digest requires an absolute SHA-256 digest file");
      c.fileLinkDigestPath=fs::canonical(value).string();continue;
    }
    if(option=="--http-files-ffmpeg"){
      if(!c.fileHttpFfmpeg.empty()||!fs::path(value).is_absolute())
        throw std::runtime_error("--http-files-ffmpeg requires one absolute executable path");
      auto resolved=fs::canonical(value);
      struct stat info{};
      if(::stat(resolved.c_str(),&info)||!S_ISREG(info.st_mode)||(info.st_mode&06022)||
         ::access(resolved.c_str(),X_OK))
        throw std::runtime_error("--http-files-ffmpeg requires an executable without group/public writes or set-id");
      c.fileHttpFfmpeg=resolved.string();continue;
    }
    if(option=="--http-files-media-timeout"){
      size_t number=0;
      if(c.mediaTimeoutSpecified||!nexrt::http_files::parseSize(value,number)||number<1||number>600)
        throw std::runtime_error("--http-files-media-timeout requires one value in 1..600 seconds");
      c.mediaTimeoutSpecified=true;c.mediaTimeout=unsigned(number);continue;
    }
    if(option=="--http-files-limit"||option=="--http-files-timeout-ms"){
      const bool limit=option=="--http-files-limit";
      auto &specified=limit?c.fileHttpLimitSpecified:c.fileHttpTimeoutSpecified;
      size_t number=0;
      if(specified||!nexrt::http_files::parseSize(value,number)||!number||
         number>(limit?1024*1024*1024:3600000))
        throw std::runtime_error("duplicate or invalid HTTP file limit");
      specified=true;
      if(limit)c.fileHttpLimit=number;else c.fileHttpTimeout=unsigned(number);
      continue;
    }
#endif
#ifndef NEX_HTTP_FILE_HANDLER
    if(option=="--oidc"){
      if(!c.oidcFile.empty()||!fs::path(value).is_absolute())
        throw std::runtime_error("--oidc requires one absolute configuration path");
      c.oidcFile=value;
      continue;
    }
#endif
    if(option=="--api-proxy-key"){
      if(!c.apiProxyKeyFile.empty()||!fs::path(value).is_absolute())
        throw std::runtime_error("--api-proxy-key requires one absolute key file");
      c.apiProxyKeyFile=fs::canonical(value).string();
    }else if(option=="--files-root"){
      if(!c.filesRoot.empty()||value.empty()||!fs::path(value).is_absolute())throw std::runtime_error("--files-root requires one absolute directory");
      c.filesRoot=value;
    }else if(option=="--files-write"){
      if(c.filesWriteSpecified||(value!="0"&&value!="1"))throw std::runtime_error("--files-write requires one0 or1 value");
      c.filesWriteSpecified=true;c.filesWritable=value=="1";
    }else if(option=="--host")c.host=value;else if(option=="--auth")c.auth=value;else if(option=="--database")c.database=value;else if(option=="--static")c.assets=value;else if(option=="--cert")c.cert=value;else if(option=="--key")c.key=value;else if(option=="--foreign")c.foreign=value;
    else if(option=="--cors-origin"){if(!corsOrigin(value)||!c.cors.insert(value).second||c.cors.size()>16)throw std::runtime_error("CORS requires1..16 distinct exact origins; wildcard, null, credentials and paths are unsupported");}
    else{
      uint64_t number=0;auto parsed=std::from_chars(value.data(),value.data()+value.size(),number);if(parsed.ec!=std::errc()||parsed.ptr!=value.data()+value.size())throw std::runtime_error("invalid numeric server option");
      if(option=="--port"&&number<=65535)c.port=int(number);
      else if(option=="--workers"&&number>=1&&number<=64)c.workers=int(number);
#ifdef NEX_HTTP_API_HANDLER
      else if(option=="--api-operations"&&number>=1&&number<64&&!c.apiOperations)c.apiOperations=size_t(number);
#endif
      else if(option=="--max-connections"&&number>=1&&number<=16384)c.maxConnections=int(number);
      else if(option=="--keep-alive-seconds"&&number<=300)c.keepAliveSeconds=int(number);
      else if(option=="--keep-alive-requests"&&number>=1&&number<=10000)c.keepAliveRequests=int(number);
      else if(option=="--queue"&&number>=1&&number<=1024)c.queue=int(number);
      else if(option=="--budget"&&number>=1&&number<=100000000)c.budget=number;
      else if(option=="--timeout-ms"&&number>=1&&number<=60000)c.timeout=number;
      else throw std::runtime_error("unknown or out-of-range server option");
    }
  }
#ifdef NEX_ASYNC_TASKS
  c.budget=std::min(c.budget,c.taskLimits.steps);
  c.timeout=std::min(c.timeout,c.taskLimits.timeoutMs);
#endif
  if(c.filesWriteSpecified&&c.filesRoot.empty())throw std::runtime_error("--files-write requires --files-root");
#ifndef NEX_HTTP_FILES_ENABLED
  if(!c.filesRoot.empty())throw std::runtime_error("server image has no filesystem adapter");
#endif
#ifdef NEX_HTTP_API_HANDLER
  if(c.apiPrefixes.empty()&&c.apiPaths.empty()&&c.apiGets.empty()&&c.apiSockets.empty())
    c.apiPrefixes.insert("/api");
  if(c.apiOperations>=size_t(c.workers))
    throw std::runtime_error("--api-operations must leave at least one worker for control requests");
  if(!c.apiChannels.empty()&&c.apiSockets.empty())
    throw std::runtime_error("--api-pg-listen requires --api-websocket");
  if(c.apiSockets.empty()!=c.apiOrigins.empty()||(!c.apiSockets.empty()&&(!c.handlerAuth||!c.cert.empty())))
    throw std::runtime_error("--api-websocket requires --api-origin, --api-auth handler and a plaintext backend");
#ifdef _WIN32
  if(!c.apiSockets.empty())throw std::runtime_error("WebSocket handoff requires a POSIX target");
#endif
  for(const auto &path:c.apiGets)
    if(c.apiPaths.contains(path))throw std::runtime_error("conflicting exact API routes");
  for(const auto &path:c.apiSockets)
    if(c.apiPaths.contains(path)||c.apiGets.contains(path))throw std::runtime_error("conflicting WebSocket route");
#else
  c.apiPrefixes.insert("/api");
#endif
  if(c.handlerAuth&&(!c.auth.empty()||!c.apiProxyKeyFile.empty()||!c.database.empty()))
    throw std::runtime_error("handler authentication cannot use a static principal or its storage");
  if(!c.handlerAuth&&(c.auth.empty()||c.database.empty()))throw std::runtime_error("server requires --auth FILE and --database FILE");
  if(c.cert.empty()!=c.key.empty())throw std::runtime_error("TLS requires both --cert FILE and --key FILE");
  if(!c.apiProxyKeyFile.empty()){
#ifdef NEX_HTTP_FILE_HANDLER
    throw std::runtime_error("--api-proxy-key applies to the native API handler");
#endif
    if(c.host!="127.0.0.1"||!c.cors.empty())
      throw std::runtime_error("--api-proxy-key requires an IPv4 loopback listener with no CORS rules");
    if(!fs::is_regular_file(c.apiProxyKeyFile)||fs::file_size(c.apiProxyKeyFile)>65)
      throw std::runtime_error("invalid API proxy key file");
    auto key=read(c.apiProxyKeyFile);
    if(key.ends_with("\n"))key.pop_back();
    if(key.size()!=64||!std::all_of(key.begin(),key.end(),[](char c){
      return (c>='0'&&c<='9')||(c>='a'&&c<='f');
    }))throw std::runtime_error("API proxy key must contain 64 lowercase hex digits");
    c.apiProxyKey=digest(key);
  }
#ifdef NEX_HTTP_FILE_HANDLER
  if(c.fileHttpPrefix.empty()||c.filesRoot.empty()||!c.cors.empty())
    throw std::runtime_error("HTTP file handler requires --http-files-prefix and --files-root, with no API CORS options");
  if(c.realtime&&(c.fileHttpOrigin.empty()||!c.cert.empty()))
    throw std::runtime_error("--http-realtime requires an external origin and plaintext backend");
  const auto fileRoot=fs::weakly_canonical(c.filesRoot);
  if(c.fileManageRoute.empty()!=c.fileLinkDigestPath.empty())
    throw std::runtime_error("--http-files-manage and --http-files-link-digest must be used together");
  std::set<std::string> guestRoutes;
  for(const auto &route:{c.fileGuestRoute,c.fileManageRoute,c.fileCollectionRoute})
    if(!route.empty()&&(c.fileHttpOrigin.empty()||!route.starts_with(c.fileHttpPrefix+"/")||
       !guestRoutes.insert(route).second))
      throw std::runtime_error("guest file routes require an external origin and distinct routes below --http-files-prefix");
  if(!c.fileLinkDigestPath.empty()){
    if(!fs::is_regular_file(c.fileLinkDigestPath)||fs::file_size(c.fileLinkDigestPath)>66)
      throw std::runtime_error("invalid file management link digest file");
    auto hex=read(c.fileLinkDigestPath);
    if(hex.ends_with("\n"))hex.pop_back();
    if(hex.ends_with("\r"))hex.pop_back();
    if(!nexrt::http_files::secretHex(hex))throw std::runtime_error("invalid file management link digest");
    for(size_t i=0;i<c.fileLinkDigest.size();++i){
      unsigned value=0;
      std::from_chars(hex.data()+2*i,hex.data()+2*i+2,value,16);
      c.fileLinkDigest[i]=static_cast<unsigned char>(value);
    }
  }
  if(c.mediaTimeoutSpecified&&c.fileHttpFfmpeg.empty())
    throw std::runtime_error("--http-files-media-timeout requires --http-files-ffmpeg");
  if(!c.fileHttpFfmpeg.empty()&&inside(c.fileHttpFfmpeg,fileRoot))
    throw std::runtime_error("FFmpeg must be outside the uploaded-file root");
  for(const auto &path:{c.auth,c.database,c.cert,c.key,c.foreign,c.fileLinkDigestPath})
    if(!path.empty()&&inside(fs::weakly_canonical(path),fileRoot))
      throw std::runtime_error("private server configuration must be outside the file root");
  if(!c.assets.empty()){
    const auto assets=fs::weakly_canonical(c.assets);
    if(inside(fileRoot,assets)||inside(assets,fileRoot)||
       (!c.fileLinkDigestPath.empty()&&inside(c.fileLinkDigestPath,assets)))
      throw std::runtime_error("static and HTTP file roots must be separate");
  }
#endif
  if(!c.assets.empty()){
    auto root=fs::weakly_canonical(c.assets);if(!fs::is_regular_file(root/"index.html"))throw std::runtime_error("static root must contain built index.html");
    for(const auto &privateFile:{c.auth,c.database,c.cert,c.key,c.apiProxyKeyFile,c.metricsAuth})if(!privateFile.empty()&&inside(fs::weakly_canonical(privateFile),root))throw std::runtime_error("server credentials and database must be outside the static root");
    c.assets=root.string();
  }
#ifndef NEX_HTTP_FILE_HANDLER
  if(!c.oidcFile.empty()){
    if(c.handlerAuth||!c.apiProxyKeyFile.empty()||!c.cors.empty()||!c.apiSockets.empty()||
       !c.apiPaths.empty()||!c.apiGets.empty()||c.apiPrefixes!=std::set<std::string>{"/api"})
      throw std::runtime_error("--oidc requires same-origin /api routes and exclusive session authentication");
    nex_oidc::Settings settings;
    try {
      settings=nex_oidc::Settings::load(c.oidcFile,c.assets,corsOrigin,inside);
    } catch(...) { throw std::runtime_error("invalid --oidc configuration or private file location"); }
    if((settings.loopback && (c.host!="127.0.0.1" || !c.cert.empty())) ||
       (c.cert.empty() && c.host!="127.0.0.1"))
      throw std::runtime_error("OIDC requires TLS or the IPv4 loopback listener");
#ifndef NEX_OIDC_POSTGRES
    if(!settings.sessionDsn.empty())throw std::runtime_error("OIDC PostgreSQL sessions require a regular server build");
#endif
    try {
      c.oidc=std::make_shared<nex_oidc::Sessions>(std::move(settings));
    } catch(...) { throw std::runtime_error("OIDC startup failed. Check issuer discovery, libpq and session storage."); }
  }
#endif
  return c;
}
std::optional<std::string> authenticateApi(const httplib::Request &request,
    const std::vector<Credential> &entries,const Config &config,int &status){
  status=401;
#ifndef NEX_HTTP_FILE_HANDLER
  if(config.oidc)return config.oidc->authorize(request,status);
#endif
  if(!config.apiProxyKey)return authenticate(request,entries);
  if(request.remote_addr!="127.0.0.1"||request.get_header_value_count("X-NEX-Proxy-Key")!=1||
     request.get_header_value_count("X-NEX-Principal")!=1)return {};
  auto key=request.get_header_value("X-NEX-Proxy-Key");
  if(key.size()!=64)return {};
  const auto hash=digest(key);
  if(CRYPTO_memcmp(hash.data(),config.apiProxyKey->data(),hash.size())!=0)return {};
  auto principal=request.get_header_value("X-NEX-Principal");
  if(!principal.starts_with("oidc-")||principal.size()!=69||
     !std::all_of(principal.begin()+5,principal.end(),[](char c){
       return (c>='0'&&c<='9')||(c>='a'&&c<='f');
     }))return {};
  return principal;
}
std::string mime(const fs::path &path){
  static const std::map<std::string,std::string> types={{".html","text/html; charset=utf-8"},{".css","text/css; charset=utf-8"},{".js","text/javascript; charset=utf-8"},{".json","application/json"},{".map","application/json"},{".txt","text/plain; charset=utf-8"},{".svg","image/svg+xml"},{".png","image/png"},{".jpg","image/jpeg"},{".webp","image/webp"},{".woff2","font/woff2"}};
  auto found=types.find(path.extension().string());return found==types.end()?"application/octet-stream":found->second;
}
#ifdef NEX_HTTP_FILE_HANDLER
namespace transfer=nexrt::http_files;
namespace realtime=transfer::realtime;

std::optional<std::string> authenticateForm(const httplib::Request &request,
                                           const std::vector<Credential> &auth) {
  if(request.get_header_value_count("Authorization")!=1)return {};
  const auto value=request.get_header_value("Authorization");
  if(value.size()<=6||value.size()>512)return {};
  auto scheme=value.substr(0,6);
  std::transform(scheme.begin(),scheme.end(),scheme.begin(),[](unsigned char c){return char(std::tolower(c));});
  if(scheme!="basic ")return {};
  auto data=value.substr(6);
  if(data.size()%4!=0)return {};
  std::string decoded(data.size(), '\0');
  auto length=EVP_DecodeBlock(reinterpret_cast<unsigned char *>(decoded.data()),
      reinterpret_cast<const unsigned char *>(data.data()),int(data.size()));
  if(length<0)return {};
  auto last=data.find_last_not_of('=');
  if(last==std::string::npos||data.size()-last>3)return {};
  decoded.resize(size_t(length)-(data.size()-last-1));
  auto colon=decoded.find(':');
  if(colon==std::string::npos)return {};
  auto user=authenticateToken(decoded.substr(colon+1),auth);
  return user&&*user==decoded.substr(0,colon)?user:std::nullopt;
}

transfer::Pairs readParts(const httplib::Request &request, httplib::Response &response,
               const httplib::ContentReader &reader, transfer::Store::Batch &batch,
               unsigned timeout) {
  const auto deadline=std::chrono::steady_clock::now()+std::chrono::milliseconds(timeout);
  auto check=[&]{
    if(interrupted)throw transfer::Failure{503,"E_CANCELLED"};
    if(std::chrono::steady_clock::now()>=deadline)throw transfer::Failure{408,"UPLOAD_TIMEOUT"};
  };
  const auto append=[&](const char *data,size_t size){
    check();
    batch.append({data,size});
    return true;
  };
  if(request.get_header_value_count("Content-Type")!=1||request.has_header("Content-Encoding"))
    throw transfer::Failure{415,"UNSUPPORTED_BODY"};
  bool complete;
  std::string form;
  const auto mediaType=httplib::detail::extract_media_type(request.get_header_value("Content-Type"));
  if(request.is_multipart_form_data()){
    complete=reader([&](const httplib::FormData &part){
      check();
      size_t headerBytes=0;
      for(const auto &[name,value]:part.headers)headerBytes+=name.size()+value.size()+4;
      if(headerBytes>8192||part.name.empty())throw transfer::Failure{400,"INVALID_PART"};
      batch.part(part.name,part.filename,part.content_type,!part.filename.empty());
      return true;
    },append);
  }else if(mediaType=="application/octet-stream"){
    batch.part("","","application/octet-stream",true);
    complete=reader(append);
  }else if(mediaType=="application/x-www-form-urlencoded"){
    complete=reader([&](const char *data,size_t size){
      check();
      if(size>transfer::maxFormBytes-form.size())throw transfer::Failure{413,"FORM_FIELDS_TOO_LARGE"};
      form.append(data,size);
      return true;
    });
  }else throw transfer::Failure{415,"UNSUPPORTED_BODY"};
  if(!complete)throw transfer::Failure{response.status==413?413:400,
      response.status==413?"UPLOAD_LIMIT":"INCOMPLETE_UPLOAD"};
  check();
  batch.seal();
  return mediaType=="application/x-www-form-urlencoded"?transfer::urlencoded(form):
                                                        batch.fields(transfer::maxFormBytes);
}

nexrt::ValueOwner<nexrt::Data> httpRecord(const std::string &name,
                    std::initializer_list<std::pair<const char *,std::string>> values) {
  auto data=nexrt::Data::make(nexrt::Data::Record);
  data->text="std::http_files::"+name;
  for(const auto &[field,value]:values){
    data->names.emplace_back(field);
    data->values.emplace_back(nexrt::string(value));
  }
  return data;
}

nexrt::Value httpFields(const transfer::Pairs &pairs) {
  auto list=nexrt::Data::make(nexrt::Data::List);
  for(const auto &[name,value]:pairs)
    list->values.emplace_back(httpRecord("Field",{{"name",name},{"value",value}}));
  return nexrt::Value(std::move(list));
}

nexrt::Value fileRequest(const httplib::Request &request,const std::string &user,
                        const std::string &id,const std::vector<transfer::Part> &parts,
                        const transfer::Pairs &cookies,const transfer::Pairs &fields,
                        const std::string &csrf,const std::vector<transfer::Object> &objects,
                        const std::vector<transfer::MediaJob> &jobs,const realtime::Event &event) {
  auto query=request.target.find('?');
  auto input=httpRecord("Request",{{"method",request.method},{"path",request.path},
    {"query",query==std::string::npos?std::string():request.target.substr(query+1)},
    {"user",user},{"request_id",id},{"content_type",request.get_header_value("Content-Type")}});
  auto items=nexrt::Data::make(nexrt::Data::List);
  for(const auto &part:parts){
    auto record=httpRecord("Part",{{"field",part.field},{"filename",part.filename},
      {"content_type",part.contentType},{"staged_path",part.path},{"id",part.id}});
    record->names.emplace_back("size");
    record->values.emplace_back(int64_t(part.size));
    items->values.emplace_back(std::move(record));
  }
  input->values.emplace_back(std::move(items));
  transfer::Pairs headers;
  for(auto name:{"accept","content-type","origin","user-agent","range","referer"})
    if(request.get_header_value_count(name)==1){
      auto value=request.get_header_value(name);
      if(value.size()<=4096)headers.emplace_back(name,std::move(value));
    }
  input->values.emplace_back(httpFields(headers));
  input->values.emplace_back(httpFields(cookies));
  input->values.emplace_back(httpFields(fields));
  input->values.emplace_back(nexrt::string(csrf));
  auto catalog=nexrt::Data::make(nexrt::Data::List);
  for(const auto &object:objects){
    auto record=httpRecord("Object",{{"id",object.id},{"name",object.name},
      {"content_type",object.mediaType},{"sha256",object.sha256}});
    record->names.emplace_back("size");
    record->values.emplace_back(object.size);
    catalog->values.emplace_back(std::move(record));
  }
  input->values.emplace_back(std::move(catalog));
  auto media=nexrt::Data::make(nexrt::Data::List);
  for(const auto &job:jobs)
    media->values.emplace_back(httpRecord("Job",{{"id",job.id},{"state",job.state},
      {"output",job.output},{"error",job.error}}));
  input->values.emplace_back(std::move(media));
  auto details=httpRecord("Event",{{"kind",event.kind},{"peer",event.peer},{"topic",event.topic},{"text",event.text}});
  details->names.emplace_back("data");
  details->values.emplace_back(nexrt::bytes(nexrt::ByteBuffer::copy({
    reinterpret_cast<const uint8_t *>(event.bytes.data()),event.bytes.size()})));
  details->names.emplace_back("binary");
  details->values.emplace_back(event.binary,true);
  details->names.emplace_back("job_id");
  details->values.emplace_back(nexrt::string(event.jobId));
  details->names.emplace_back("attempt");
  details->values.emplace_back(event.attempt);
  input->values.emplace_back(std::move(details));
  for(auto name:{"parts","headers","cookies","fields","csrf","objects","jobs","event"})
    input->names.emplace_back(name);
  return nexrt::Value(std::move(input));
}

struct Subscription {
  std::string topic,user;
  realtime::Clock::time_point expires;
};

struct FileSessions {
  transfer::Sessions accounts, guests, managers, collections;
};

enum class FileAccess { Account, GuestUpload, Manage, GuestCollection };

void setFileSession(httplib::Response &response, const char *name,
                    const transfer::Session &session, const std::string &path, bool secure) {
  response.set_header("Set-Cookie",transfer::sessionHeader(name,session.id,path,secure)+
    "; Max-Age="+std::to_string(transfer::sessionSeconds));
}

bool sameFileOrigin(const Config &config,const httplib::Request &request) {
  return !config.fileHttpOrigin.empty()&&request.get_header_value_count("Origin")==1&&
    request.get_header_value("Origin")==config.fileHttpOrigin;
}

std::set<std::string> removalIds(const std::string &body) {
  constexpr auto shape=R"({"schema":"nex.wire/1","root":{"list":"str"},"records":{}})";
  if(body.size()>transfer::maxRemoval*40)throw transfer::Failure{400,"INVALID_FILE_SELECTION"};
  const auto decoded=nexrt::decodeJSON(body,shape);
  if(!nexrt::isSuccess(decoded))throw transfer::Failure{400,"INVALID_FILE_SELECTION"};
  const auto items=nexrt::unwrap(decoded).object;
  if(items->values.empty()||items->values.size()>transfer::maxRemoval)
    throw transfer::Failure{400,"INVALID_FILE_SELECTION"};
  std::set<std::string> ids;
  for(const auto &item:items->values)ids.insert(item.object->text);
  return ids;
}

std::string publicEntry(const transfer::PublicObject &file) {
  return "{\"id\":"+nexrt::quoted(file.id)+",\"name\":"+nexrt::quoted(file.name)+
    ",\"size\":"+std::to_string(file.size)+",\"content_type\":"+nexrt::quoted(file.mediaType)+"}";
}

std::string publicListing(transfer::Store &store,const std::string &after) {
  std::string body="[";
  for(const auto &file:store.listPublic(after)){
    if(body.size()!=1)body+=",";
    body+=publicEntry(file);
  }
  return body+"]";
}

nexrt::Value publicRecord(const transfer::PublicObject &entry) {
  auto record=nexrt::Data::make(nexrt::Data::Record);
  record->text="std::http_files::PublicObject";
  record->names={"id","name","content_type","size"};
  record->values={nexrt::Value(nexrt::string(entry.id)),nexrt::Value(nexrt::string(entry.name)),
                  nexrt::Value(nexrt::string(entry.mediaType)),nexrt::Value(entry.size)};
  return nexrt::Value(std::move(record));
}

nexrt::Value publicQuery(transfer::Store &store,int64_t operation,const std::string &key) {
  try {
    auto list=nexrt::Data::make(nexrt::Data::List);
    if(operation==0){
      if(key.size()>35||key.find('\0')!=std::string::npos)
        return nexrt::failure("INVALID_CURSOR","invalid public catalog cursor");
      for(const auto &entry:store.listPublic(key))list->values.push_back(publicRecord(entry));
    }else{
      if(operation!=1&&operation!=2)return nexrt::failure("VALIDATION","invalid public catalog operation");
      const bool byName=operation==2;
      const bool valid=byName?transfer::safeName(key):key.size()<=35&&key.find('\0')==std::string::npos;
      const auto entry=valid?store.findPublic(key,byName):std::nullopt;
      if(!entry)return nexrt::failure("NOT_FOUND","public file not found");
      list->values.push_back(publicRecord(*entry));
    }
    return nexrt::success(nexrt::Value(std::move(list)));
  }catch(const nexrt::DataError &failure){
    return nexrt::failure(failure.code,"public file catalog query failed");
  }
}

void publicMedia(transfer::Store &store,transfer::Media *media,const std::string &object,
                 transfer::PublicDerivative derivative,const httplib::Request &request,
                 httplib::Response &response) {
  using transfer::MediaFormat;
  auto input=store.open(object,nullptr,true);
  const auto format=transfer::probeMedia(input);
  const bool thumbnail=derivative==transfer::PublicDerivative::Thumbnail;
  const char *type=thumbnail?"image/jpeg":"video/mp4";
  if(thumbnail&&(format==MediaFormat::Jpeg||format==MediaFormat::Gif)){
    transfer::sendFile(request,response,std::move(input),format==MediaFormat::Gif?"image/gif":type,true);
    return;
  }
  if(!thumbnail&&format==MediaFormat::Mp4){
    transfer::sendFile(request,response,std::move(input),type,true);
    return;
  }
  const char *demuxer=format==MediaFormat::Avi?"avi":format==MediaFormat::Matroska?"matroska":
    thumbnail&&format==MediaFormat::Mp4?"mov":nullptr;
  if(!demuxer)throw transfer::Failure{415,"UNSUPPORTED_MEDIA"};
  auto prepared=media?media->preparePublic(object,std::move(input),demuxer,derivative,request.method=="GET"):
    transfer::Media::PublicMedia{store.openPublicDerivative(object,derivative),{}};
  if(prepared.file){
    transfer::sendFile(request,response,std::move(*prepared.file),type,true);
    return;
  }
  if(!media)throw transfer::Failure{503,"MEDIA_UNAVAILABLE"};
  response.status=202;
  response.set_header("Retry-After","2");
  response.set_content(prepared.job.empty()?"{}":"{\"id\":"+nexrt::quoted(prepared.job)+"}","application/json");
}

bool playableMedia(const std::string &type) {
  return type=="video/mp4"||type=="video/webm"||type=="audio/mp4"||type=="audio/mpeg"||
    type=="audio/ogg"||type=="audio/wav"||type=="audio/webm"||type=="audio/flac";
}

std::string publicPlaybackType(const transfer::OpenFile &file,std::string declared) {
  declared=declared.substr(0,declared.find(';'));
  const auto first=declared.find_first_not_of(' ');
  const auto last=declared.find_last_not_of(' ');
  declared=first==std::string::npos?"":declared.substr(first,last-first+1);
  std::ranges::transform(declared,declared.begin(),[](unsigned char ch){return char(std::tolower(ch));});
  const bool probe=declared.empty()||declared=="application/octet-stream"||declared=="application/mp4"||
    declared=="audio/mp3"||declared=="audio/mpeg"||declared=="audio/mp4"||declared=="video/mp4";
  if(probe){
    const auto format=transfer::probeMedia(file);
    if(format==transfer::MediaFormat::Mp3)return "audio/mpeg";
    if(format==transfer::MediaFormat::Mp4)return declared=="audio/mp4"?"audio/mp4":"video/mp4";
  }else if(playableMedia(declared))return declared;
  throw transfer::Failure{415,"UNSUPPORTED_PLAYBACK"};
}

void dispatchFiles(const Config &config,nexrt::TextFiles &files,transfer::Store &store,
                   FileSessions &sessions,transfer::Media *media,
                   const std::vector<Credential> &auth,const httplib::Request &request,
                   httplib::Response &response,const std::string &id,
                   const httplib::ContentReader *reader,realtime::Hub *hub,transfer::DurableJobs *durable,
                   Subscription *subscription,const realtime::Event *callback,
                   std::optional<realtime::Reply> *reply) {
  const bool writing=!callback&&(request.method=="POST"||request.method=="DELETE");
  const bool reading=!callback&&(request.method=="GET"||request.method=="HEAD");
  const bool job=callback&&callback->kind=="job";
  const bool secure=config.fileHttpOrigin.starts_with("https://");
  const auto challenge=config.fileHttpOrigin.empty()?"Bearer":"Basic realm=\"NEX files\", charset=\"UTF-8\"";
  const auto access=callback?FileAccess::Account:
    request.path==config.fileGuestRoute?FileAccess::GuestUpload:
    request.path==config.fileManageRoute?FileAccess::Manage:
    request.path==config.fileCollectionRoute?FileAccess::GuestCollection:FileAccess::Account;
  const bool anonymous=access!=FileAccess::Account;
  const bool manage=access==FileAccess::Manage;
  const bool collection=access==FileAccess::GuestCollection;
  const char *sessionName=manage?transfer::manageCookie:collection?transfer::collectionCookie:
    anonymous?transfer::guestCookie:transfer::sessionCookie;
  auto &sessionPool=manage?sessions.managers:collection?sessions.collections:
    anonymous?sessions.guests:sessions.accounts;
  auto cookies=transfer::cookies(request);
  auto session=sessionPool.get(transfer::singleValue(cookies,sessionName));
  std::erase_if(cookies,[](const auto &item){return transfer::reservedCookie(item.first);});
  if(anonymous){
    response.set_header("Referrer-Policy","same-origin");
    if(subscription||(!reading&&request.method!="POST"))throw transfer::Failure{405,"METHOD_NOT_ALLOWED"};
    if(manage&&request.method=="POST"&&request.has_header(transfer::linkHeader)){
      const auto supplied=request.get_header_value(transfer::linkHeader);
      size_t length=0;
      if(request.has_header("Transfer-Encoding")||(request.has_header("Content-Length")&&
         (!transfer::parseSize(request.get_header_value("Content-Length"),length)||length)))
        throw transfer::Failure{400,"UNEXPECTED_BODY"};
      if(!sameFileOrigin(config,request)||request.get_header_value_count(transfer::linkHeader)!=1||
         !transfer::secretHex(supplied))throw transfer::Failure{403,"INVALID_FILE_LINK"};
      const auto hash=digest(supplied);
      if(CRYPTO_memcmp(hash.data(),config.fileLinkDigest.data(),hash.size()))
        throw transfer::Failure{403,"INVALID_FILE_LINK"};
      if(!session)session=sessionPool.start(transfer::guestOwner);
      setFileSession(response,sessionName,*session,request.path,secure);
      response.status=204;
      return;
    }
    if(manage&&reading&&!session){
      const auto nonce=transfer::randomId();
      response.set_header("Content-Security-Policy","default-src 'none'; script-src 'nonce-"+
        nonce+"'; connect-src 'self'; base-uri 'none'; frame-ancestors 'none'");
      response.status=200;
      response.set_content(transfer::linkPage(nonce),"text/html; charset=utf-8");
      return;
    }
    if(!manage&&request.method=="GET"&&!session){
      session=sessionPool.start(transfer::guestOwner);
      setFileSession(response,sessionName,*session,request.path,secure);
    }
    if(!session)throw transfer::Failure{401,"FILE_SESSION_REQUIRED"};
  }
  auto bearer=anonymous?std::optional<std::string>{}:authenticate(request,auth);
  std::optional<std::string> basic;
  if(!anonymous&&!bearer&&!config.fileHttpOrigin.empty())basic=authenticateForm(request,auth);
  if(basic&&(!session||session->user!=*basic)&&reading){
    session=sessionPool.start(*basic);
    setFileSession(response,sessionName,*session,config.fileHttpPrefix,secure);
  }
  if(writing&&basic&&session&&session->user!=*basic)
    throw transfer::Failure{403,"SESSION_PRINCIPAL_MISMATCH"};
  const auto user=callback?callback->user:anonymous?"":bearer.value_or(session?session->user:"");
  const auto owner=anonymous?transfer::guestOwner:user;
  if((writing||subscription)&&!anonymous&&user.empty()){
    response.set_header("WWW-Authenticate",challenge);
    error(response,401,"UNAUTHORIZED",id);
    return;
  }
  if((writing||(subscription&&request.has_header("Origin")))&&(request.has_header("Origin")||!bearer)&&
     !sameFileOrigin(config,request))
    throw transfer::Failure{403,"INVALID_ORIGIN"};
  transfer::Store::Batch batch(store);
  transfer::Pairs fields;
  if(request.method=="POST"){
    if(!reader)throw transfer::Failure{400,"INCOMPLETE_UPLOAD"};
    fields=readParts(request,response,*reader,batch,config.fileHttpTimeout);
  }
  if(writing&&!bearer){
    const auto csrf=transfer::singleValue(fields,transfer::csrfField);
    const auto supplied=request.get_header_value_count("X-CSRF-Token")==1?
                        request.get_header_value("X-CSRF-Token"):"";
    const auto &token=csrf.empty()?supplied:csrf;
    if(!session||token.size()!=session->csrf.size()||
       CRYPTO_memcmp(token.data(),session->csrf.data(),token.size()))
      throw transfer::Failure{403,"INVALID_CSRF"};
  }
  std::erase_if(fields,[](const auto &item){return item.first==transfer::csrfField;});
  ArithmeticPoll arithmeticPoll{request};
  nexrt::RequestScope scope(config.budget,config.timeout);
  scope.setCancellation([&]{
    if(callback)return callback->kind!="close"&&(interrupted||*callback->cancelled);
    return interrupted||request.is_connection_closed();
  });
  if(!callback)scope.setLoopCancellation([&]{return arithmeticPoll.cancelled();});
  nexrt::FileScope grant(files);
  std::unique_ptr<nexrt::Database> db;
  std::unique_ptr<nexrt::StorageScope> storage;
  if(!user.empty()){
    db=std::make_unique<nexrt::Database>(config.database,user,writing||job,
                                       nexrt::Database::TransactionStart::OnFirstOperation);
    storage=std::make_unique<nexrt::StorageScope>(*db);
  }
  auto after=request.get_param_value("after");
  if(after.size()>35)throw transfer::Failure{400,"INVALID_CURSOR"};
  auto objects=reading&&!subscription&&access!=FileAccess::GuestUpload?store.list(owner,after):
    std::vector<transfer::Object>{};
  auto jobs=reading&&!subscription&&media?media->list(user):std::vector<transfer::MediaJob>{};
  if(reading&&!subscription&&durable&&!user.empty()){
    auto background=durable->list(user);
    jobs.insert(jobs.end(),std::make_move_iterator(background.begin()),std::make_move_iterator(background.end()));
  }
  realtime::Event ordinary;
  ordinary.kind=subscription?"subscribe":"http";
  using RequestHandle=std::unique_ptr<nexrt::Handle,decltype(&nex_release)>;
  RequestHandle argument(nexrt::makeHandle(fileRequest(request,user,id,batch.parts(),cookies,fields,
                                            session?session->csrf:"",objects,jobs,callback?*callback:ordinary)),nex_release);
  RequestHandle returned([&]{
    nexrt::HttpCatalogScope catalog([&](int64_t operation,const std::string &key){
      return publicQuery(store,operation,key);
    });
#ifdef NEX_ASYNC_TASKS
    return nex_server_task_dispatch(argument.get(),config.taskLimits.workers);
#else
    return nex_server_dispatch(argument.get());
#endif
  }(),nex_release);
  auto result=nexrt::readHandle(returned.get()).object;
  if(result->kind!=nexrt::Data::Record||result->text!="std::http_files::Response"||
     result->values.size()!=9)throw transfer::Failure{500,"E_RESPONSE"};
  const auto status=result->values[0].scalar,action=result->values[3].scalar;
  auto body=result->values[1].object->text,type=result->values[2].object->text,
       object=result->values[4].object->text,location=result->values[5].object->text;
  const auto &responseCookies=result->values[6].object->values;
  const auto bytes=nexrt::byteBuffer(result->values[7].object).view();
  const auto jobKey=result->values[8].object->text;
  std::string binary;
  if(action==11||action==22){
    constexpr size_t maxBinaryResponse=1024*1024;
    if(bytes.size()>(action==11?realtime::Hub::maxPayload:maxBinaryResponse))
      throw transfer::Failure{500,"E_RESPONSE"};
    if(!bytes.empty())binary.assign(reinterpret_cast<const char *>(bytes.data()),bytes.size());
  }
  transfer::Pairs outgoingCookies;
  if(responseCookies.size()>8)throw transfer::Failure{500,"E_RESPONSE"};
  for(const auto &value:responseCookies){
    const auto &cookie=value.object->values;
    const auto &name=cookie[0].object->text,&text=cookie[1].object->text;
    if(transfer::reservedCookie(name)||!transfer::cookieName(name)||!transfer::cookieValue(text))
      throw transfer::Failure{500,"E_RESPONSE"};
    outgoingCookies.emplace_back(name,text);
  }
  if(status<200||status>599||body.size()>1024*1024||type.empty()||type.size()>256||
     !std::all_of(type.begin(),type.end(),[](unsigned char c){return c>=32&&c<127;}))
    throw transfer::Failure{500,"E_RESPONSE"};
  if((status==303&&!transfer::validLocation(location,config.fileHttpPrefix))||
     (status!=303&&!location.empty()))throw transfer::Failure{500,"E_RESPONSE"};
  if(!((action==0)||((action==1||action==15)&&request.method=="POST"&&(status==201||status==303))||
       ((action==2||action==3)&&reading&&status==200)||
       ((action==4||action==13)&&writing&&(status==204||status==303))||
       (action==5&&reading&&status==303)||
       ((action==6||action==7||action==19||action==20)&&request.method=="POST"&&status==202)||
       (action==8&&reading&&status==200&&realtime::topicName(object))||
       (action==9&&(writing||callback)&&status==202&&realtime::topicName(object)&&body.size()<=realtime::Hub::maxPayload)||
       ((action==10||action==11)&&callback&&!job&&status==200&&body.size()<=realtime::Hub::maxPayload)||
       (action==12&&writing&&status==202&&realtime::topicName(object)&&
        realtime::topicName(jobKey)&&body.size()<=realtime::Hub::maxPayload)||
       ((action==14||action==16||action==17||action==18||action==23||action==24)&&reading&&status==200)||
       (action==22&&(reading||writing))||
       (action==21&&request.method=="POST"&&status==204&&(body=="true"||body=="false"))))
    throw transfer::Failure{500,"E_RESPONSE"};
  if(callback&&action!=0&&action!=9&&action!=10&&action!=11)
    throw transfer::Failure{500,"E_RESPONSE"};
  if(anonymous&&action!=0&&action!=22){
    const bool publish=!manage&&(action==1||action==15);
    const bool remove=(manage||collection)&&(action==4||action==13);
    if(!writing||(!publish&&!remove))throw transfer::Failure{403,"FILE_ACTION_NOT_ALLOWED"};
  }
  if(action==5&&user.empty()){
    response.set_header("WWW-Authenticate",challenge);
    error(response,401,"UNAUTHORIZED",id);
    return;
  }
  scope.poll();
  if(db&&status<400){
    auto committed=db->commit();
    if(!nexrt::isSuccess(committed)){error(response,503,committed.object->text,id);return;}
  }else if(db)db->rollback();
  if(action==8){
    if(!subscription||!hub)throw transfer::Failure{406,"SUBSCRIPTION_REQUIRED"};
    subscription->topic=std::move(object);
    subscription->user=user;
    subscription->expires=!bearer&&session?session->expires:realtime::Clock::time_point::max();
  }
  if(action==9&&(!hub||!hub->publish(object,body)))throw transfer::Failure{503,"EVENT_QUEUE_FULL"};
  if(action==12){
    if(!durable)throw transfer::Failure{503,"JOBS_UNAVAILABLE"};
    const auto jobId=durable->enqueue(user,object,jobKey,request.path,body);
    body="{\"id\":"+nexrt::quoted(jobId)+"}";
  }
  if(action==10||action==11)*reply=realtime::Reply{
    action==10?realtime::Opcode::Text:realtime::Opcode::Binary,action==10?body:std::move(binary)};
  if(action==1||action==15)batch.publish(owner,action==15);
  if(action==4)store.remove(object,owner);
  if(action==13)store.removeMany(removalIds(body),owner);
  if(action==14)body=publicListing(store,after);
  if(action==21)store.setPublic(object,owner,body=="true");
  if(action==6||action==7||action==19||action==20){
    if(!media)throw transfer::Failure{503,"MEDIA_UNAVAILABLE"};
    const auto kind=action==6?transfer::MediaKind::Thumbnail:action==7?transfer::MediaKind::Mp4:
      action==19?transfer::MediaKind::BrowserVideo:transfer::MediaKind::BrowserAudio;
    const auto job=media->submit(object,user,kind);
    body="{\"id\":"+nexrt::quoted(job)+"}";
    type="application/json";
  }
  response.status=int(status);
  if(action==2||action==3){
    transfer::sendFile(request,response,action==2?store.open(object):store.legacy(object),type);
  }else if(action==16||action==17||action==18){
    auto file=store.open(object,nullptr,action!=17,&type);
    const bool inlineMedia=action!=16;
    if(action==18)type=publicPlaybackType(file,std::move(type));
    if(inlineMedia&&!playableMedia(type))throw transfer::Failure{415,"UNSUPPORTED_PLAYBACK"};
    transfer::sendFile(request,response,std::move(file),type,inlineMedia);
  }else if(action==23||action==24){
    const auto derivative=action==24?transfer::PublicDerivative::Thumbnail:transfer::PublicDerivative::BrowserVideo;
    publicMedia(store,media,object,derivative,request,response);
  }else if(status!=204&&status!=304){
    response.set_content(action==22?std::move(binary):std::move(body),type);
  }
  if(!location.empty())response.set_header("Location",location);
  for(const auto &[name,value]:outgoingCookies)
    response.set_header("Set-Cookie",transfer::sessionHeader(name,value,config.fileHttpPrefix,secure));
}
#endif
}
int main(int argc,char **argv){
  try{
    auto c=config(argc,argv);
#ifdef NEX_PUBLIC_HTTP_TASK_DEBUG
    nex_server_task_debug_prepare();
#endif
#ifdef NEX_HTTP_FILES_ENABLED
    // The operator chooses this capability explicitly. Pin its physical root
    // before workers start; each request receives a separate lexical child.
    std::unique_ptr<nexrt::TextFiles> configuredFiles;
    if(!c.filesRoot.empty())configuredFiles=std::make_unique<nexrt::TextFiles>(c.filesRoot,c.filesWritable);
#endif
#ifdef NEX_PRIVATE_TASK_PROFILE_HTTP
    // The collector is prepared by the private host before workers start.
    // These are common per-request limits, not a process-wide execution budget.
    nexrt::taskProfileLimits(c.taskLimits,{c.budget,c.timeout,c.taskLimits.workers});
#elif defined(NEX_TASK_PROFILE_ENABLED)
    nex_server_task_profile_prepare();
    nexrt::taskProfileLimits(*nex_server_task_limits(),{c.budget,c.timeout,c.taskLimits.workers});
#endif
#ifdef NEX_FOREIGN_ENABLED
    if(c.foreign.empty())c.foreign=nexrt::packagedForeignCatalogue();
    auto foreign=c.foreign.empty()?std::shared_ptr<nexrt::ForeignLibraries>{}:nexrt::loadForeignLibraries(c.foreign);
    if(foreign&&!c.assets.empty()){auto root=fs::weakly_canonical(c.assets);if(inside(fs::weakly_canonical(c.foreign),root))throw std::runtime_error("foreign catalogue must be outside the static root");for(const auto &directory:foreign->grantedDirectories())if(inside(fs::weakly_canonical(directory),root))throw std::runtime_error("foreign module directories must be outside the static root");}
#else
    if(!c.foreign.empty())throw std::runtime_error("server has no external calls");
#endif
    std::vector<Credential> auth;
    if(!c.handlerAuth){auth=credentials(c.auth);nexrt::Database::initialize(c.database);}
#ifdef NEX_HTTP_FILE_HANDLER
    transfer::Store fileStore(*configuredFiles,c.database);
    FileSessions sessions;
    std::unique_ptr<transfer::Media> media;
    if(!c.fileHttpFfmpeg.empty())media=std::make_unique<transfer::Media>(fileStore,c.fileHttpFfmpeg,c.mediaTimeout);
#endif
    nexrt::http_queue::Stats httpStats;
    std::unique_ptr<httplib::Server> server;
    if(c.cert.empty())
      server=std::make_unique<nexrt::http_queue::Server<httplib::Server>>(
          httpStats,c.maxConnections,c.workers,c.queue,c.keepAliveSeconds);
    else
      server=std::make_unique<nexrt::http_queue::Server<httplib::SSLServer>>(
          httpStats,c.maxConnections,c.workers,c.queue,c.keepAliveSeconds,c.cert.c_str(),c.key.c_str());
    if(!server->is_valid())throw std::runtime_error("HTTP/TLS server configuration is invalid");
#ifndef NEX_HTTP_FILE_HANDLER
    if(c.oidc) {
      server->set_default_headers({{"X-Content-Type-Options","nosniff"},{"X-Frame-Options","DENY"},
                                   {"Referrer-Policy","no-referrer"}});
      c.oidc->attach(*server);
    }
    HttpDiagnostics diagnostics;
    const auto metricsAuth=c.metricsAuth.empty()?auth:credentials(c.metricsAuth);
#endif
#ifdef NEX_HTTP_API_HANDLER
    // The application interprets Range and supplies its own 206/416 response.
    server->set_range_requests_enabled(false);
    server->set_raw_multipart_body(true);
#endif
    server->set_payload_max_length(c.apiLimit);server->set_read_timeout(5);server->set_write_timeout(5);server->set_keep_alive_timeout(c.keepAliveSeconds);server->set_keep_alive_max_count(c.keepAliveSeconds?c.keepAliveRequests:1);
    server->set_default_headers({{"X-Content-Type-Options","nosniff"}});
    server->Get("/health",[](const auto &,auto &response){response.set_content("{\"ok\":true}","application/json");response.set_header("Cache-Control","no-store");});
#ifdef NEX_HTTP_FILE_HANDLER
    server->set_payload_max_length(c.fileHttpLimit).set_range_requests_enabled(false);
    server->set_expect_100_continue_handler([&](const httplib::Request &request,httplib::Response &response){
      size_t length=0;
      if(request.method=="POST"&&
         (request.path==c.fileHttpPrefix||request.path.starts_with(c.fileHttpPrefix+"/"))&&
         transfer::parseSize(request.get_header_value("Content-Length"),length)&&length>c.fileHttpLimit){
        error(response,413,"UPLOAD_LIMIT");
        return 413;
      }
      return 100;
    });
    server->set_pre_request_handler([&](const httplib::Request &request,httplib::Response &response){
      if(request.path!=c.fileHttpPrefix&&!request.path.starts_with(c.fileHttpPrefix+"/"))
        return httplib::Server::HandlerResponse::Unhandled;
      size_t length=0;
      if(request.has_header("Content-Length")&&
         !transfer::parseSize(request.get_header_value("Content-Length"),length)){
        error(response,400,"INVALID_BODY_LENGTH");
        return httplib::Server::HandlerResponse::Handled;
      }
      if(request.method!="POST"&&(length||request.has_header("Transfer-Encoding"))){
        error(response,400,"UNEXPECTED_BODY");
        return httplib::Server::HandlerResponse::Handled;
      }
      return httplib::Server::HandlerResponse::Unhandled;
    });
    std::atomic<uint64_t> sequence{0};
    realtime::Hub *hub=nullptr;
    transfer::DurableJobs *durable=nullptr;
    const auto route=c.fileHttpPrefix+"(?:/.*)?";
    auto fileDispatch=[&](const httplib::Request &request,httplib::Response &response,
                         const httplib::ContentReader *reader,Subscription *subscription=nullptr,
                         const realtime::Event *event=nullptr,
                         std::optional<realtime::Reply> *reply=nullptr){
      const auto id=std::to_string(++sequence);
      response.set_header("X-Request-Id",id);
      response.set_header("Cache-Control","no-store");
      try{
#ifdef NEX_FOREIGN_ENABLED
        std::unique_ptr<nexrt::ForeignScope> foreignScope;
        if(foreign)foreignScope=std::make_unique<nexrt::ForeignScope>(foreign);
#endif
        dispatchFiles(c,*configuredFiles,fileStore,sessions,media.get(),auth,
                      request,response,id,reader,hub,durable,subscription,event,reply);
      }catch(const transfer::Failure &failure){
        error(response,failure.status,failure.code,id);
      }catch(const nexrt::NativeSourceException &failure){
        error(response,500,"E_SOURCE_EXCEPTION",id);
        nexrt::printNativeSourceException(failure,id.c_str());
      }catch(const nexrt::Trap &trap){
        error(response,trap.code=="E_TIMEOUT"?504:trap.code=="E_CANCELLED"?499:500,trap.code,id);
        std::fprintf(stderr,"request %s: %s at NEX line %lld\n",id.c_str(),trap.code.c_str(),static_cast<long long>(trap.line));
        if(auto located=dynamic_cast<const nexrt::LocatedTrap*>(&trap))
          nexrt::printNativeTrapText(trap.code,nexrt::trapMessage(trap),trap.line,located->source,id.c_str());
      }catch(const nexrt::DataError &failure){
        error(response,failure.code=="E_UTF8"?400:503,failure.code,id);
      }catch(const std::exception &){
        error(response,500,"E_RUNTIME",id);
      }
    };
    std::unique_ptr<realtime::Hub> realtimeService;
    std::unique_ptr<transfer::DurableJobs> jobService;
    if(c.realtime){
      realtimeService=std::make_unique<realtime::Hub>([&](const realtime::Event &event){
        httplib::Request request;
        request.method="WS";
        request.target=request.path=event.path;
        httplib::Response response;
        std::optional<realtime::Reply> reply;
        fileDispatch(request,response,nullptr,nullptr,&event,&reply);
        if(response.status>=500)throw transfer::Failure{500,"EVENT_HANDLER_FAILED"};
        return reply;
      });
      hub=realtimeService.get();
      server->connection_handoff=[&](const httplib::Request &request,httplib::Response &response,
                                     httplib::Stream &stream){
        if(request.method!="GET"||
           (request.path!=c.fileHttpPrefix&&!request.path.starts_with(c.fileHttpPrefix+"/")))return false;
        const bool websocket=httplib::detail::has_header_token(request.headers,"Upgrade","websocket");
        const auto accept=request.get_header_value("Accept");
        using realtime::Transport;
        const auto transport=websocket?Transport::WebSocket:
          accept=="text/event-stream"?Transport::Events:Transport::Poll;
        if(transport==Transport::Poll&&accept!="application/x-nex-poll+json")return false;
        size_t length=0;
        if(request.version!="HTTP/1.1"||request.has_header("Transfer-Encoding")||
           (request.has_header("Content-Length")&&
            (!transfer::parseSize(request.get_header_value("Content-Length"),length)||length))){
          error(response,400,"INVALID_SUBSCRIPTION");return false;
        }
        if(websocket&&(!httplib::detail::is_websocket_upgrade(request)||
           request.get_header_value_count("Sec-WebSocket-Key")!=1||
           request.get_header_value_count("Sec-WebSocket-Version")!=1||
           (!request.has_header("Origin")&&!authenticate(request,auth)))){
          error(response,400,"INVALID_WEBSOCKET");return false;
        }
        auto last=request.get_header_value("Last-Event-ID");
        if(transport==Transport::Poll&&!request.has_header("Last-Event-ID"))last=request.get_param_value("cursor");
        if(last.size()>80||request.get_header_value_count("Last-Event-ID")>1){
          error(response,400,"INVALID_EVENT_CURSOR");return false;
        }
        Subscription subscription;
        fileDispatch(request,response,nullptr,&subscription);
        if(subscription.topic.empty()||response.status!=200)return false;
        std::string headers="X-Content-Type-Options: nosniff\r\nX-Request-Id: "+
                            response.get_header_value("X-Request-Id")+"\r\n";
        auto [firstCookie,endCookies]=response.headers.equal_range("Set-Cookie");
        for(auto cookie=firstCookie;cookie!=endCookies;++cookie)
          headers+="Set-Cookie: "+cookie->second+"\r\n";
        std::string handshake;
        if(websocket)
          handshake="HTTP/1.1 101 Switching Protocols\r\nConnection: Upgrade\r\nUpgrade: websocket\r\n"
            "Sec-WebSocket-Accept: "+httplib::detail::websocket_accept_key(
              request.get_header_value("Sec-WebSocket-Key"))+"\r\n"+headers+"\r\n";
        if(transport==Transport::Events)
          handshake="HTTP/1.1 200 OK\r\nConnection: close\r\nCache-Control: no-store, no-transform\r\n"
            "Content-Type: text/event-stream; charset=utf-8\r\nTransfer-Encoding: chunked\r\n"+
            headers+"\r\n9\r\n: ready\n\n\r\n";
        realtime::Event event;
        event.topic=std::move(subscription.topic);
        event.path=request.path;
        event.user=std::move(subscription.user);
        if(!hub->subscribe(stream,transport,std::move(event),std::move(last),
                           std::move(handshake),std::move(headers),subscription.expires)){
          error(response,503,"SUBSCRIPTION_CAPACITY");return false;
        }
        return true;
      };
    }
    if(c.durableJobs){
      jobService=std::make_unique<transfer::DurableJobs>(c.database,c.fileHttpPrefix,c.timeout,
        [&](const realtime::Event &event){
          httplib::Request request;
          request.method="JOB";
          request.target=request.path=event.path;
          httplib::Response response;
          fileDispatch(request,response,nullptr,nullptr,&event);
          return response.status>=200&&response.status<300;
        });
      durable=jobService.get();
      jobService->start();
    }
    server->Get(route,[&](const auto &request,auto &response){fileDispatch(request,response,nullptr);});
    server->Post(route,[&](const auto &request,auto &response,const httplib::ContentReader &reader){
      fileDispatch(request,response,&reader);
    });
    server->Delete(route,[&](const auto &request,auto &response,const httplib::ContentReader &){
      fileDispatch(request,response,nullptr);
    });
#else
#ifdef NEX_HTTP_API_HANDLER
    OperationRegistry operations(c.apiOperations);
#endif
    auto apiPath=[&](const auto &request){
      if(c.apiPaths.contains(request.path))return true;
      if(c.apiGets.contains(request.path))return request.method=="GET"||request.method=="HEAD";
      for(const auto &prefix:c.apiPrefixes){
#ifdef NEX_HTTP_API_HANDLER
        if(request.path==prefix)return true;
#endif
        if(request.path.starts_with(prefix+"/"))return true;
      }
      return false;
    };
    server->set_pre_request_handler([&](const auto &request,auto &response){
      if(c.apiSockets.contains(request.path)||
         (c.apiGets.contains(request.path)&&!apiPath(request))){
        error(response,404,"NOT_FOUND");
        return httplib::Server::HandlerResponse::Handled;
      }
      if(apiPath(request)&&!c.cors.empty()){
        // Decide before authentication/body buffering. Preflight never enters NEX
        // or a data transaction. A denied Origin cannot perform a mutation.
        response.set_header("Cache-Control","no-store");
        auto count=request.get_header_value_count("Origin");auto origin=request.get_header_value("Origin");
        bool preflight=request.has_header("Access-Control-Request-Method")||request.has_header("Access-Control-Request-Headers");
        response.set_header("Vary",preflight?"Origin, Access-Control-Request-Method, Access-Control-Request-Headers":"Origin");
        auto denied=[&](int status,const char *code){error(response,status,code);response.set_header("Connection","close");return httplib::Server::HandlerResponse::Handled;};
        if(count>1||(count==1&&(origin.empty()||!corsOrigin(origin))))return denied(403,"CORS_ORIGIN");
        bool allowed=count==1&&c.cors.contains(origin);
        bool same=count==1&&request.get_header_value_count("Host")==1&&origin==std::string(c.cert.empty()?"http://":"https://")+request.get_header_value("Host");
        if(count==1&&!allowed&&!same)return denied(403,"CORS_ORIGIN");
        if(allowed){response.set_header("Access-Control-Allow-Origin",origin);response.set_header("Access-Control-Expose-Headers","X-Request-Id");}
        if(preflight){
          if(request.method!="OPTIONS"||!allowed||request.get_header_value_count("Access-Control-Request-Method")!=1||
             !corsMethod(request.get_header_value("Access-Control-Request-Method"))||!corsHeaders(request)||
             request.has_header("Transfer-Encoding")||request.get_header_value_count("Content-Length")>1||
             (request.has_header("Content-Length")&&request.get_header_value("Content-Length")!="0"))return denied(400,"CORS_PREFLIGHT");
          response.status=204;response.set_header("Access-Control-Allow-Methods","GET, HEAD, POST, PUT, PATCH, DELETE, OPTIONS");
          response.set_header("Access-Control-Allow-Headers","Authorization, Content-Type");response.set_header("Connection","close");
          return httplib::Server::HandlerResponse::Handled;
        }
      }
      int authStatus=401;
      if(apiPath(request)&&!c.handlerAuth&&!authenticateApi(request,auth,c,authStatus)){
        error(response,authStatus,authStatus==503?"SESSION_UNAVAILABLE":authStatus==403?"FORBIDDEN":"UNAUTHORIZED");
        if(!c.oidc)response.set_header("WWW-Authenticate","Bearer");
        response.set_header("Connection","close");
        return httplib::Server::HandlerResponse::Handled;
      }
      if(apiPath(request)&&request.has_header("Content-Length")){
        auto text=request.get_header_value("Content-Length");uint64_t size=0;auto parsed=std::from_chars(text.data(),text.data()+text.size(),size);
        if(parsed.ec!=std::errc()||parsed.ptr!=text.data()+text.size()||size>c.apiLimit){error(response,size>c.apiLimit?413:400,"INVALID_BODY_LENGTH");response.set_header("Connection","close");return httplib::Server::HandlerResponse::Handled;}
      }
      return httplib::Server::HandlerResponse::Unhandled;
    });
    std::atomic<uint64_t> sequence{0};
    std::array<std::atomic<uint64_t>,6> responses{};
    if(diagnostics.metrics){
      server->set_logger([&](const httplib::Request &request,const httplib::Response &response){
        if(apiPath(request)&&response.status>=100&&response.status<600)
          responses[size_t(response.status/100)].fetch_add(1,std::memory_order_relaxed);
      });
      server->Get("/metrics",[&](const httplib::Request &request,httplib::Response &response){
        if(!authenticate(request,metricsAuth)){error(response,401,"UNAUTHORIZED");return;}
        std::string body="# TYPE nex_http_responses_total counter\n";
        for(size_t family=1;family<responses.size();++family)
          body+="nex_http_responses_total{status_class=\""+std::to_string(family)+"xx\"} "+
            std::to_string(responses[family].load(std::memory_order_relaxed))+"\n";
        httpStats.append(body);
        diagnostics.append(body);
        response.set_content(std::move(body),"text/plain; version=0.0.4; charset=utf-8");
      });
    }
    if(diagnostics.traces)server->Get(R"(/metrics/trace/([0-9a-f]{32}))",
      [&](const httplib::Request &request,httplib::Response &response){
        if(!authenticate(request,auth)){error(response,401,"UNAUTHORIZED");return;}
        response.set_header("Cache-Control","no-store");
        HttpDiagnostics::Context active;
        {
          std::lock_guard lock(diagnostics.mutex);
          auto [first,last]=diagnostics.active.equal_range(request.matches[1].str());
          if(first==last){error(response,404,"TRACE_NOT_ACTIVE");return;}
          if(std::next(first)!=last){error(response,409,"TRACE_AMBIGUOUS");return;}
          active=first->second;
        }
        const auto elapsed=nexrt::incidentMicros(nexrt::IncidentClock::now()-active->started);
        response.set_content(HttpDiagnostics::record(*active,active->sample(true),elapsed,"active"),"application/json");
      });
#if defined(NEX_HTTP_API_HANDLER) && !defined(_WIN32)
    std::unique_ptr<nexrt::http_files::realtime::Hub> sockets;
#endif
    auto dispatch=[&](const httplib::Request &request,httplib::Response &response,
                      const std::string &principal=std::string{}){
      auto id=std::to_string(++sequence);response.set_header("X-Request-Id",id);response.set_header("Cache-Control","no-store");
      // Recheck the session after buffering the body, before creating a transaction.
      int authStatus=401;
      auto user=c.handlerAuth?std::optional<std::string>(principal):authenticateApi(request,auth,c,authStatus);
      if(!user){error(response,authStatus,authStatus==503?"SESSION_UNAVAILABLE":authStatus==403?"FORBIDDEN":"UNAUTHORIZED",id);return;}
      try{
        HttpDiagnostics::Context incident;
        if(diagnostics.enabled()){
          const auto parent=request.get_header_value_count("traceparent")==1?request.get_header_value("traceparent"):std::string{};
          auto trace=diagnostics.traces?incidentTraceId(parent):std::string{};
          if(!trace.empty())response.set_header("X-Trace-Id",trace);
          // A keep-alive connection entered the worker queue once.
          incident=std::make_shared<const nexrt::IncidentContext>(std::move(trace),id,std::exchange(nexrt::http_queue::queueMicros,0));
        }
        HttpDiagnostics::Request observation(diagnostics,std::move(incident));
        nexrt::IncidentBinding trace(observation.context);
        ArithmeticPoll arithmeticPoll{request};
        nexrt::RequestScope scope(c.budget,c.timeout);
        scope.setCancellation([&]{return interrupted||request.is_connection_closed();});
        scope.setLoopCancellation([&]{return arithmeticPoll.cancelled();});
        scope.poll();
#ifdef NEX_HTTP_FILES_ENABLED
        std::unique_ptr<nexrt::FileScope> filesScope;
        if(configuredFiles)filesScope=std::make_unique<nexrt::FileScope>(*configuredFiles);
#ifdef NEX_HTTP_API_HANDLER
        // An API worker may only use the server grant, even when launched
        // from a CLI session with NEX_FILES_ROOT/NEX_FILES_WRITE set.
        else filesScope=std::make_unique<nexrt::FileScope>(false);
#endif
#endif
#ifdef NEX_FOREIGN_ENABLED
        std::unique_ptr<nexrt::ForeignScope> foreignScope;if(foreign)foreignScope=std::make_unique<nexrt::ForeignScope>(foreign);
#endif
        bool writable=request.method!="GET"&&request.method!="HEAD"&&request.method!="OPTIONS"&&
                      !(c.oidc&&c.oidc->readOnlyPost(request));
        std::optional<nexrt::Database> db;
        std::optional<nexrt::StorageScope> capability;
        if(!c.handlerAuth){
          db.emplace(c.database,*user,writable,nexrt::Database::TransactionStart::OnFirstOperation);
          capability.emplace(*db);
        }
        auto input=nexrt::Data::make(nexrt::Data::Record);
#ifdef NEX_HTTP_API_HANDLER
        input->text="std::http::ApiRequest";
        input->names={"method","path","query","body","user","request_id","headers"};
        auto query=request.target.find('?');
        for(const auto &text:{request.method,request.path,query==std::string::npos?std::string():request.target.substr(query+1)})
          input->values.emplace_back(nexrt::string(text));
        auto raw=reinterpret_cast<const uint8_t *>(request.body.data());
        input->values.emplace_back(nexrt::bytes(nexrt::ByteBuffer::copy({raw,request.body.size()})));
        input->values.emplace_back(nexrt::string(*user));
        input->values.emplace_back(nexrt::string(id));
        input->values.push_back(incomingHeaders(request));
#else
        input->text="std::http::Request";
        input->names={"method","path","query","body","user","request_id"};
        auto query=request.target.find('?');
        for(const auto &text:{request.method,request.path,query==std::string::npos?std::string():request.target.substr(query+1),request.body,*user,id})input->values.emplace_back(nexrt::string(text));
#endif
#ifdef NEX_HTTP_API_HANDLER
        std::optional<OperationRegistry::Request> operation;
        if(c.apiOperations&&!request.method.starts_with("WS_")&&request.method!="PG_NOTIFY")
          operation.emplace(operations,request.method=="POST");
#endif
        auto argument=nexrt::makeHandle(nexrt::Value(input));
#ifdef NEX_ASYNC_TASKS
        auto returned=nex_server_task_dispatch(argument,c.taskLimits.workers);
#else
        auto returned=nex_server_dispatch(argument);
#endif
        auto result=nexrt::readHandle(returned).object;
#ifdef NEX_HTTP_API_HANDLER
        if(result->kind!=nexrt::Data::Record||result->text!="std::http::ApiResponse"||result->values.size()!=4)
          throw nexrt::Trap("E_RESPONSE","invalid API response",0);
        auto status=result->values[0].scalar;
        const auto bytes=nexrt::byteBuffer(result->values[1].object).view();
        if(bytes.size()>c.apiLimit||((status==204||status==304)&&!bytes.empty()))
          throw nexrt::Trap("E_RESPONSE","invalid response length",0);
        std::string body;
        if(!bytes.empty())body.assign(reinterpret_cast<const char *>(bytes.data()),bytes.size());
        auto contentType=result->values[2].object->text;
        const bool mayOmitType=status==204||status==304;
        auto headers=outgoingHeaders(result->values[3]);
#else
        constexpr bool mayOmitType=false;
        if(result->kind!=nexrt::Data::Record||result->text!="std::http::Response"||result->values.size()!=3)throw nexrt::Trap("E_RESPONSE","invalid response ABI",0);
        auto status=result->values[0].scalar;auto body=result->values[1].object->text,contentType=result->values[2].object->text;
#endif
        if(status<200||status>599||body.size()>c.apiLimit||(contentType.empty()&&!mayOmitType)||contentType.size()>256||!std::all_of(contentType.begin(),contentType.end(),[](unsigned char c){return c>=32&&c<127;}))throw nexrt::Trap("E_RESPONSE","invalid response value",0);
        nex_release(returned);nex_release(argument);scope.poll();
        if(db){
          if(status<300){auto committed=db->commit();if(!nexrt::isSuccess(committed)){error(response,503,committed.object->text,id);return;}}
          else db->rollback();
        }
#ifdef NEX_HTTP_API_HANDLER
        // Only a successful application decision can enqueue a push. Never
        // forward internal control headers or the push payload to the caller.
        if(headers.count("X-NEX-Publish")){
#ifndef _WIN32
          namespace ws=nexrt::http_files::realtime;
          auto topic=headers.find("X-NEX-Publish")->second;
          if(!sockets||status!=202||headers.size()!=1||!ws::topicName(topic)||
             (request.method!="POST"&&request.method!="PG_NOTIFY"))
            throw nexrt::Trap("E_RESPONSE","invalid WebSocket publish response",0);
          if(body.size()>ws::Hub::maxPayload){error(response,413,"E_WS_SIZE",id);return;}
          nexrt::unicodeOffsets(body,false);
          if(!sockets->publish(topic,body)){error(response,503,"E_WS_QUEUE",id);return;}
          response.status=202;
          return;
#else
          throw nexrt::Trap("E_RESPONSE","WebSocket push requires a POSIX target",0);
#endif
        }
        if(request.method!="WS_UPGRADE"&&(headers.count("X-NEX-Principal")||headers.count("X-NEX-Topic")))
          throw nexrt::Trap("E_RESPONSE","unexpected WebSocket credentials",0);
        if(headers.count("Cache-Control"))response.headers.erase("Cache-Control");
        for(const auto &[name,value]:headers)response.set_header(name,value);
#endif
        response.status=int(status);
        if(!contentType.empty())response.set_content(std::move(body),contentType);
      }
#ifdef NEX_HTTP_API_HANDLER
      catch(const nexrt::NativeSourceException &){error(response,500,"E_SOURCE_EXCEPTION",id);}
      catch(const nexrt::Trap &trap){error(response,500,trap.code,id);}
#else
      catch(const nexrt::NativeSourceException &failure){error(response,500,"E_SOURCE_EXCEPTION",id);nexrt::printNativeSourceException(failure,id.c_str());}
      catch(const nexrt::Trap &trap){error(response,trap.code=="E_TIMEOUT"?504:trap.code=="E_CANCELLED"?499:trap.code=="E_LIMIT"?429:500,trap.code,id);std::fprintf(stderr,"request %s: %s at NEX line %lld\n",id.c_str(),trap.code.c_str(),static_cast<long long>(trap.line));if(auto located=dynamic_cast<const nexrt::LocatedTrap*>(&trap))nexrt::printNativeTrapText(trap.code,nexrt::trapMessage(trap),trap.line,located->source,id.c_str());}
#endif
      catch(const nexrt::DataError &failure){error(response,failure.code=="E_UTF8"?400:503,failure.code,id);}
      catch(const std::exception &){error(response,500,"E_RUNTIME",id);}
    };
    auto registerRoute=[&](const std::string &route){
      server->Get(route,dispatch);server->Post(route,dispatch);server->Put(route,dispatch);
      server->Patch(route,dispatch);server->Delete(route,dispatch);server->Options(route,dispatch);
    };
#ifdef NEX_HTTP_API_HANDLER
    for(const auto &path:c.apiGets)server->Get(path,dispatch);
    for(const auto &path:c.apiPaths)registerRoute(path);
    for(const auto &prefix:c.apiPrefixes)registerRoute(prefix+"(/.*)?");
#ifndef _WIN32
    if(!c.apiSockets.empty()){
      namespace ws=nexrt::http_files::realtime;
      sockets=std::make_unique<ws::Hub>([&](const ws::Event &event)->std::optional<ws::Reply>{
        httplib::Request request;
        request.method=event.kind=="open"?"WS_OPEN":event.kind=="close"?"WS_CLOSE":
                       event.binary?"WS_BINARY":"WS_TEXT";
        request.path=request.target=event.path;
        request.body=event.binary?event.bytes:event.text;
        request.headers.emplace("X-NEX-Peer",event.peer);
        request.is_connection_closed=[&]{return event.kind!="close"&&event.cancelled->load();};
        httplib::Response response;
        dispatch(request,response,event.user);
        if(response.status==204||event.kind=="close")return {};
        if(response.status!=200||response.body.size()>ws::Hub::maxPayload)
          return ws::Reply{ws::Opcode::Close,{char(3),char(243)}};
        const bool binary=response.get_header_value("Content-Type")=="application/octet-stream";
        if(!binary)nexrt::unicodeOffsets(response.body,false);
        return ws::Reply{binary?ws::Opcode::Binary:ws::Opcode::Text,std::move(response.body)};
      });
      server->connection_handoff=[&](const httplib::Request &request,httplib::Response &response,
                                     httplib::Stream &stream){
        if(!c.apiSockets.contains(request.path)||!request.has_header("Upgrade"))return false;
        auto reject=[&](int status){error(response,status,"WEBSOCKET_REJECTED");return false;};
        if(request.method!="GET"||request.version!="HTTP/1.1"||!httplib::detail::is_websocket_upgrade(request)||
           request.get_header_value_count("Upgrade")!=1||request.get_header_value_count("Sec-WebSocket-Key")!=1||
           request.get_header_value_count("Sec-WebSocket-Version")!=1||request.has_header("Transfer-Encoding")||
           (request.has_header("Content-Length")&&request.get_header_value("Content-Length")!="0"))
          return reject(400);
        if(request.get_header_value_count("Origin")!=1||!c.apiOrigins.contains(request.get_header_value("Origin"))||
           request.get_header_value_count("Authorization")>1||request.get_header_value_count("Cookie")>1)
          return reject(403);
        auto upgrade=request;
        upgrade.method="WS_UPGRADE";
        httplib::Response decision;
        dispatch(upgrade,decision);
        const auto principal=decision.get_header_value("X-NEX-Principal");
        if(decision.status!=204||decision.get_header_value_count("X-NEX-Principal")!=1||
           principal.empty()||principal.size()>256)return reject(decision.status==401?401:403);
        auto handshake="HTTP/1.1 101 Switching Protocols\r\nConnection: Upgrade\r\nUpgrade: websocket\r\n"
                       "Sec-WebSocket-Accept: "+httplib::detail::websocket_accept_key(
                         request.get_header_value("Sec-WebSocket-Key"))+"\r\n\r\n";
        ws::Event event;
        event.path=request.path;
        event.user=principal;
        if(decision.has_header("X-NEX-Topic")){
          event.topic=decision.get_header_value("X-NEX-Topic");
          if(decision.get_header_value_count("X-NEX-Topic")!=1||!ws::topicName(event.topic))return reject(403);
        }
        if(!sockets->subscribe(stream,ws::Transport::WebSocket,std::move(event),{},std::move(handshake),{},
                               ws::Clock::time_point::max()))return reject(503);
        return true;
      };
    }
#endif
#else
    registerRoute("/api/.*");
#endif
#endif
    if(!c.assets.empty())server->Get("/.*",[&](const auto &request,auto &response){
      try{
        if(request.path.find('\0')!=std::string::npos){error(response,400,"INVALID_PATH");return;}
        fs::path relative=request.path.substr(1);for(const auto &part:relative)if(part==".."||part.string().starts_with('.')){error(response,404,"NOT_FOUND");return;}
        auto root=fs::path(c.assets),path=fs::weakly_canonical(root/relative);
        if(!inside(path,root)){error(response,404,"NOT_FOUND");return;}
        if(fs::is_directory(path))path/= "index.html";
        if(!fs::is_regular_file(path)&&relative.extension().empty())path=root/"index.html";
        if(!fs::is_regular_file(path)){error(response,404,"NOT_FOUND");return;}
        response.set_file_content(path.string(),mime(path));
      }catch(const std::exception &){error(response,404,"NOT_FOUND");}
    });
    server->set_error_handler([](const auto &,auto &response){if(response.body.empty()
#ifdef NEX_HTTP_API_HANDLER
        &&!response.has_header("Content-Type")
#endif
      )error(response,response.status,"HTTP_ERROR");});
    if(!server->is_valid())throw std::runtime_error("invalid HTTP route registration");
    int port=c.port;
    if(port){if(!server->bind_to_port(c.host,port))throw std::runtime_error("cannot bind HTTP server");}
    else {port=server->bind_to_any_port(c.host);if(port<1)throw std::runtime_error("cannot bind HTTP server");}
    std::signal(SIGINT,signal);std::signal(SIGTERM,signal);
#ifdef _WIN32
    // TerminateProcess cannot deliver a cooperative signal. A same-user host
    // can request cancellation through this protected per-process event.
    nexrt::host_windows::PrivateSecurity controlSecurity(EVENT_MODIFY_STATE|SYNCHRONIZE);
    SECURITY_ATTRIBUTES controlAttributes{sizeof(controlAttributes),&controlSecurity.descriptor,FALSE};
    auto controlName=L"Local\\NEX.Server.Stop."+std::to_wstring(GetCurrentProcessId());
    nexrt::host_windows::Handle control(CreateEventW(&controlAttributes,TRUE,FALSE,controlName.c_str()));
    if(!control.value||GetLastError()==ERROR_ALREADY_EXISTS)throw std::runtime_error("cannot create private server control event");
#endif
    std::atomic<bool> controlFailed{false};
    std::jthread shutdown([&](std::stop_token stop){
      while(!stop.stop_requested()&&!interrupted){
#ifdef _WIN32
        auto status=WaitForSingleObject(control.value,20);
        if(status==WAIT_OBJECT_0)interrupted=true;
        else if(status!=WAIT_TIMEOUT){controlFailed=true;interrupted=true;}
#else
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
#endif
      }if(interrupted)server->stop();});
#if defined(NEX_HTTP_API_HANDLER) && defined(NEX_ASYNC_SQL_ENABLED) && !defined(_WIN32)
    std::jthread notifications;
    if(!c.apiChannels.empty()){
      notifications=std::jthread([&](std::stop_token stop){
        try{
          nexrt::runPostgresService(c.apiChannels,[&](std::string channel,std::string payload,int pid){
            httplib::Request event;
            event.method="PG_NOTIFY";
            event.headers.emplace("X-NEX-Channel",std::move(channel));
            event.headers.emplace("X-NEX-Sender",std::to_string(pid));
            event.body=std::move(payload);
            event.is_connection_closed=[&]{return stop.stop_requested()||interrupted.load();};
            httplib::Response outcome;
            dispatch(event,outcome);
            if(outcome.status<200||outcome.status>=300)
              std::fprintf(stderr,"NEX_PG_HANDLER_FAILED %d\n",outcome.status);
            return int64_t{0};
          },[&]{return stop.stop_requested()||interrupted.load();});
        }catch(...){
          std::fputs("NEX_PG_LISTENER_FAILED\n",stderr);
          controlFailed=true;
          interrupted=true;
        }
      });
    }
#endif
    std::cout<<"NEX server "<<(c.cert.empty()?"http":"https")<<"://"<<c.host<<":"<<port<<std::endl;
    bool listened=server->listen_after_bind();shutdown.request_stop();shutdown.join();
#if defined(NEX_HTTP_API_HANDLER) && defined(NEX_ASYNC_SQL_ENABLED) && !defined(_WIN32)
    if(notifications.joinable()){notifications.request_stop();notifications.join();}
#endif
    server.reset();
#ifdef NEX_HTTP_FILE_HANDLER
    if(durable)durable->stop();
    if(hub)hub->stop();
#elif defined(NEX_HTTP_API_HANDLER) && !defined(_WIN32)
    if(sockets)sockets->stop();
#endif
    nex_runtime_finish();return !controlFailed&&(listened||interrupted)?0:1;
  }catch(const std::exception &e){std::cerr<<"NEX server: "<<e.what()<<'\n';return 1;}
}
