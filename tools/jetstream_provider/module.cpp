#include "nex_ffi_module.h"
#include "operator_endpoints.h"
#include <nats/nats.h>
#include <map>
#ifdef NEX_JS_RUNTIME
#include "catalogue.hpp"
using nex_js::Endpoint;
#endif

#include <algorithm>
#include <chrono>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <array>
#include <vector>

namespace {
constexpr uint64_t maximumPayload = 262144;
struct HostError { nex_ffi_status code; };
struct Error { const char *code; const char *message; };

void require(nex_ffi_status status) {
  if (status != NEX_FFI_OK) throw HostError{status};
}

void checked(natsStatus status) {
  if (status == NATS_TIMEOUT) throw Error{"E_JETSTREAM_TIMEOUT", "JetStream operation reached its deadline"};
  if (status != NATS_OK) throw Error{"E_JETSTREAM", natsStatus_GetText(status)};
}

template<class T, void (*Free)(T *)>
using Owner = std::unique_ptr<T, decltype(Free)>;

class Deadline {
  using Clock = std::chrono::steady_clock;
  Clock::time_point end;
public:
  explicit Deadline(int64_t milliseconds) {
    if (milliseconds < 1 || milliseconds > 10000)
      throw Error{"E_JETSTREAM_LIMIT", "timeout must be in 1..10000 milliseconds"};
    end = Clock::now() + std::chrono::milliseconds(milliseconds);
  }
  int64_t remaining() const {
    const auto time = std::chrono::ceil<std::chrono::milliseconds>(end - Clock::now()).count();
    if (time <= 0) checked(NATS_TIMEOUT);
    return time;
  }
};

const Endpoint &granted(const std::string &alias) {
#ifdef NEX_JS_RUNTIME
  static const auto endpoints=[]{
    try { return nex_js::loadCatalogue(); }
    catch(const std::exception &){ throw Error{"E_JETSTREAM_CONFIG","set NEX_JETSTREAM_ENDPOINTS to a valid absolute catalogue file"}; }
  }();
#endif
  const auto match = std::find_if(endpoints.begin(), endpoints.end(),
    [&](const auto &endpoint) { return endpoint.alias == alias; });
  if (match == endpoints.end()) throw Error{"CAPABILITY", "JetStream endpoint is unconfigured"};
  return *match;
}

using Connection=std::shared_ptr<natsConnection>;
Connection connectEndpoint(const Endpoint &endpoint, const Deadline &deadline) {
    natsOptions *raw = nullptr;
    checked(natsOptions_Create(&raw));
    Owner<natsOptions, natsOptions_Destroy> opts(raw, natsOptions_Destroy);
    checked(natsOptions_SetURL(opts.get(), std::string(endpoint.url).c_str()));
    checked(natsOptions_SetAllowReconnect(opts.get(), true));
    checked(natsOptions_SetMaxReconnect(opts.get(), 3));
    checked(natsOptions_SetReconnectWait(opts.get(), 100));
    checked(natsOptions_SetReconnectBufSize(opts.get(), 512 * 1024));
    checked(natsOptions_SetIgnoreDiscoveredServers(opts.get(), true));
    if (!std::string_view(endpoint.ca).empty()) {
      checked(natsOptions_SetSecure(opts.get(), true));
      checked(natsOptions_LoadCATrustedCertificates(opts.get(), std::string(endpoint.ca).c_str()));
    }
    if (!std::string_view(endpoint.credentials).empty())
      checked(natsOptions_SetUserCredentialsFromFiles(opts.get(), std::string(endpoint.credentials).c_str(), nullptr));
    checked(natsOptions_SetTimeout(opts.get(), deadline.remaining()));
    natsConnection *connected = nullptr;
    checked(natsConnection_Connect(&connected, opts.get()));
    return Connection(connected,natsConnection_Destroy);
}

// nats.c multiplexes requests safely. Keep a separate JetStream context per
// invocation so a short fetch cannot change another caller's timeout.
struct Pools {
  struct Pool { std::timed_mutex lock; std::vector<Connection> connections; };
  std::mutex lock;
  std::map<const Endpoint *,Pool> pools;
  // Register nats.c's exit hook before the C++ pool destructor. The last
  // connection and all background threads must be gone before library unload.
  Pools(){checked(nats_Open(-1));}
  ~Pools(){
    pools.clear();
    nats_CloseAndWait(0);
  }
  Connection acquire(const Endpoint &endpoint,const Deadline &deadline){
    Pool *pool;
    { std::lock_guard guard(lock); pool=&pools[&endpoint]; }
    std::unique_lock guard(pool->lock,std::defer_lock);
    if(!guard.try_lock_for(std::chrono::milliseconds(deadline.remaining())))checked(NATS_TIMEOUT);
    auto &list=pool->connections;
    std::erase_if(list,[](const auto &c){return natsConnection_IsClosed(c.get());});
    auto best=std::min_element(list.begin(),list.end(),[](const auto &a,const auto &b){
      return a.use_count()<b.use_count();
    });
#ifdef NEX_JS_RUNTIME
    const auto limit=endpoint.pool;
#else
    constexpr size_t limit=2;
#endif
    if(best!=list.end() && (best->use_count()==1 || list.size()>=limit))return *best;
    list.push_back(connectEndpoint(endpoint,deadline));
    return list.back();
  }
};

struct Session {
  Connection connection;
  Owner<jsCtx, jsCtx_Destroy> jetstream{nullptr, jsCtx_Destroy};
  Session(const Endpoint &endpoint, const Deadline &deadline) {
    static Pools pools;
    connection=pools.acquire(endpoint,deadline);
    auto *connected=connection.get();
    jsOptions options;
    checked(jsOptions_Init(&options));
    options.Wait = deadline.remaining();
    jsCtx *stream = nullptr;
    checked(natsConnection_JetStream(&stream, connected, &options));
    jetstream.reset(stream);
  }
};

struct Delivery {
  Session session;
  Owner<natsSubscription, natsSubscription_Destroy> subscription{nullptr, natsSubscription_Destroy};
  natsMsgList messages{};
  std::timed_mutex acknowledging;
  std::array<bool,16> acknowledged{};
  natsMsg *at(int64_t index) const {
    if (index < 0 || index >= messages.Count) throw Error{"E_JETSTREAM_INDEX","delivery index out of range"};
    return messages.Msgs[index];
  }

  Delivery(const Endpoint &endpoint, const std::string &stream, const std::string &consumer,
           const Deadline &deadline,int batch,const nex_ffi_api_v1 *api,
           nex_ffi_call token) : session(endpoint, deadline) {
    jsSubOptions options;
    checked(jsSubOptions_Init(&options));
    options.Stream = stream.c_str();
    options.Consumer = consumer.c_str();
    options.ManualAck = true;
    jsOptions timeout;
    checked(jsOptions_Init(&timeout));
    timeout.Wait = deadline.remaining();
    natsSubscription *sub = nullptr;
    checked(js_PullSubscribe(&sub, session.jetstream.get(), nullptr, consumer.c_str(),
                             &timeout, &options, nullptr));
    subscription.reset(sub);
    try {
      for (;;) {
        require(api->poll(token));
        auto slice=std::min<int64_t>(deadline.remaining(),200);
        auto status=natsSubscription_Fetch(&messages,sub,batch,slice,nullptr);
        if(status!=NATS_TIMEOUT || messages.Count){
          checked(status);
          break;
        }
        natsMsgList_Destroy(&messages);
        messages={};
      }
      if (messages.Count < 1 || messages.Count > batch || !messages.Msgs || !messages.Msgs[0])
        throw Error{"E_JETSTREAM", "fetch returned no delivery"};
      for(int i=0;i<messages.Count;++i)if (!messages.Msgs[i] || natsMsg_GetDataLength(messages.Msgs[i]) > int(maximumPayload))
        throw Error{"E_JETSTREAM_LIMIT", "delivery exceeds 256 KiB"};
    } catch (...) {
      natsMsgList_Destroy(&messages);
      throw;
    }
  }
  ~Delivery() { natsMsgList_Destroy(&messages); }
};

struct Call {
  const nex_ffi_api_v1 &api;
  nex_ffi_call token;

  void poll() const { require(api.poll(token)); }

  std::string text(nex_ffi_ref ref, size_t maximum) const {
    uint64_t size = 0, copied = 0;
    require(api.byte_size(token, ref, &size));
    if (size == 0 || size > maximum)
      throw Error{"E_JETSTREAM_LIMIT", "JetStream argument exceeds its length bound"};
    std::string result(size, '\0');
    require(api.copy_bytes(token, ref, 0, reinterpret_cast<uint8_t *>(result.data()), size, &copied));
    if (copied != size || !std::all_of(result.begin(), result.end(),
        [](unsigned char c) { return c > 32 && c < 127; }))
      throw Error{"E_JETSTREAM_ARGUMENT", "JetStream arguments require printable ASCII without spaces"};
    return result;
  }

  Deadline deadline(nex_ffi_ref ref) const {
    int64_t ms = 0;
    require(api.get_i64(token, ref, &ms));
    return Deadline(ms);
  }

  Delivery &delivery(nex_ffi_ref ref) const {
    nex_ffi_type type = 0;
    void *resource = nullptr;
    require(api.argument_type(token, 0, &type));
    require(api.resource_borrow(token, ref, type, &resource));
    return *static_cast<Delivery *>(resource);
  }

  int64_t number(nex_ffi_ref r)const{int64_t v;require(api.get_i64(token,r,&v));return v;}
  nex_ffi_ref integer(int64_t v)const{nex_ffi_ref r;require(api.make_i64(token,v,&r));return r;}
  nex_ffi_ref yes()const{nex_ffi_ref r;require(api.make_bool(token,1,&r));return r;}
  nex_ffi_ref list(std::initializer_list<int64_t> items)const{
    std::vector<nex_ffi_ref> refs;
    for(auto v:items){if(v<0)throw Error{"E_JETSTREAM_LIMIT","sequence exceeds i64"};refs.push_back(integer(v));}
    nex_ffi_ref out;require(api.make_list(token,refs.data(),refs.size(),&out));return out;
  }
  nex_ffi_ref publish(const nex_ffi_ref *args,bool headers=false) const {
    const auto timeout = deadline(args[4]);
    const auto &endpoint = granted(text(args[0], 64));
    const auto subject = text(args[1], 256);
    const auto id = text(args[2], 128);
    if (subject.find_first_of("*>") != std::string::npos)
      throw Error{"E_JETSTREAM_ARGUMENT", "publish requires a literal subject"};
    uint64_t length = 0;
    require(api.byte_size(token, args[3], &length));
    if (length > maximumPayload)
      throw Error{"E_JETSTREAM_LIMIT", "publish payload exceeds 256 KiB"};
    const uint8_t *data = nullptr;
    require(api.borrow_bytes(token, args[3], 0, length, &data));
    Session session(endpoint, timeout);
    poll();
    jsPubOptions options;
    checked(jsPubOptions_Init(&options));
    options.MaxWait = timeout.remaining();
    options.MsgId = id.c_str();
    jsPubAck *raw = nullptr;
    if(headers){
      natsMsg *m=nullptr;
      checked(natsMsg_Create(&m,subject.c_str(),nullptr,reinterpret_cast<const char*>(data),int(length)));
      Owner<natsMsg,natsMsg_Destroy> msg(m,natsMsg_Destroy);
      uint64_t n=0;
      require(api.child_count(token,args[5],&n));
      if(n%2 || n>64)throw Error{"E_JETSTREAM_ARGUMENT","expected 0..32 header pairs"};
      for(uint64_t i=0;i<n;i+=2){
        nex_ffi_ref k,v;require(api.child(token,args[5],i,&k));require(api.child(token,args[5],i+1,&v));
        auto key=text(k,128),val=text(v,512);
        if(key.find(':')!=std::string::npos)throw Error{"E_JETSTREAM_ARGUMENT","invalid header"};
        checked(natsMsgHeader_Set(m,key.c_str(),val.c_str()));
      }
      checked(js_PublishMsg(&raw,session.jetstream.get(),m,&options,nullptr));
    }else checked(js_Publish(&raw, session.jetstream.get(), subject.c_str(), data, int(length), &options, nullptr));
    Owner<jsPubAck, jsPubAck_Destroy> ack(raw, jsPubAck_Destroy);
    if (!ack || ack->Sequence == 0 || ack->Sequence > uint64_t(std::numeric_limits<int64_t>::max()))
      throw Error{"E_JETSTREAM", "publish returned an invalid stream sequence"};
    nex_ffi_ref out = 0;
    if(headers)return list({int64_t(ack->Sequence),ack->Duplicate?1:0});
    require(api.make_i64(token, int64_t(ack->Sequence), &out));
    return out;
  }

  nex_ffi_ref pull(const nex_ffi_ref *args,bool multiple=false) const {
    struct Request {
      const Endpoint &endpoint;
      std::string stream, consumer;
      Deadline deadline;
      int64_t batch;
      std::optional<Error> error{};
    };
    Request request{granted(text(args[0], 64)), text(args[1], 64), text(args[2], 64), deadline(args[3]),multiple?number(args[4]):1};
    if(request.batch<1 || request.batch>16)throw Error{"E_JETSTREAM_LIMIT","batch requires 1..16 messages"};
    auto create = [](const nex_ffi_api_v1 *api, nex_ffi_call token, void *input, void **output) -> nex_ffi_status {
      auto &r = *static_cast<Request *>(input);
      try {
        *output = new Delivery(r.endpoint, r.stream, r.consumer, r.deadline, int(r.batch),api,token);
        return NEX_FFI_OK;
      } catch (const HostError &error) {
        return error.code;
      } catch (const Error &error) {
        r.error = error;
        return NEX_FFI_INTERNAL;
      } catch (const std::bad_alloc &) {
        return NEX_FFI_LIMIT;
      } catch (...) {
        return NEX_FFI_INTERNAL;
      }
    };
    nex_ffi_type result = 0, type = 0;
    require(api.result_type(token, &result));
    require(api.type_child(token, result, 0, 0, &type));
    nex_ffi_ref out = 0;
    const auto status = api.resource_create(token, type, sizeof(Delivery) + maximumPayload*request.batch, create,
      [](void *ptr) { delete static_cast<Delivery *>(ptr); }, &request, &out);
    if (request.error) throw *request.error;
    require(status);
    return out;
  }

  nex_ffi_ref body(nex_ffi_ref ref,int64_t index=0) const {
    const auto message = delivery(ref).at(index);
    nex_ffi_ref out = 0;
    require(api.make_bytes(token, reinterpret_cast<const uint8_t *>(natsMsg_GetData(message)),
                           natsMsg_GetDataLength(message), &out));
    return out;
  }

#include "operations.inc"
  nex_ffi_ref ack(const nex_ffi_ref *args) const {
    auto &message = delivery(args[0]);
    const auto timeout = deadline(args[1]);
    std::unique_lock lock(message.acknowledging, std::defer_lock);
    do poll(); while (!lock.try_lock_for(std::chrono::milliseconds(std::min<int64_t>(20, timeout.remaining()))));
    if (!message.acknowledged[0]) {
      jsOptions options;
      checked(jsOptions_Init(&options));
      options.Wait = timeout.remaining();
      confirmed(message.messages.Msgs[0],options);
      message.acknowledged[0] = true;
    }
    nex_ffi_ref out = 0;
    require(api.make_bool(token, 1, &out));
    return out;
  }
};

template<size_t Arity, auto Operation>
nex_ffi_status invoke(const nex_ffi_api_v1 *api, nex_ffi_call token, const nex_ffi_ref *args,
                      uint64_t arity, nex_ffi_ref *out, void *) noexcept {
  if (!api || api->struct_size < NEX_FFI_V1_BORROWED_BYTES_SIZE || !args || arity != Arity || !out)
    return NEX_FFI_ARGUMENT;
  try {
    Call call{*api, token};
    call.poll();
    const auto result = Operation(call, args);
    call.poll();
    return api->make_success(token, result, out);
  } catch (const HostError &error) {
    return error.code;
  } catch (const Error &error) {
    const std::string_view code(error.code), message(error.message);
    return api->make_failure(token, reinterpret_cast<const uint8_t *>(code.data()), code.size(),
      reinterpret_cast<const uint8_t *>(message.data()), message.size(), out);
  } catch (const std::bad_alloc &) {
    return NEX_FFI_LIMIT;
  } catch (...) {
    return NEX_FFI_INTERNAL;
  }
}

constexpr nex_ffi_export_v1 exports[] = {
  {sizeof(nex_ffi_export_v1), 0, "publish", PIN_PUBLISH,
    invoke<5, [](const Call &c, const nex_ffi_ref *args) { return c.publish(args); }>, nullptr},
  {sizeof(nex_ffi_export_v1), 0, "pull", PIN_PULL,
    invoke<4, [](const Call &c, const nex_ffi_ref *args) { return c.pull(args); }>, nullptr},
  {sizeof(nex_ffi_export_v1), 0, "body", PIN_BODY,
    invoke<1, [](const Call &c, const nex_ffi_ref *args) { return c.body(args[0]); }>, nullptr},
  {sizeof(nex_ffi_export_v1), 0, "ack", PIN_ACK,
    invoke<2, [](const Call &c, const nex_ffi_ref *args) { return c.ack(args); }>, nullptr},
  {sizeof(nex_ffi_export_v1), 0, "fetch", PIN_FETCH,
    invoke<5, [](const Call &c, const nex_ffi_ref *args) { return c.pull(args, true); }>, nullptr},
  {sizeof(nex_ffi_export_v1), 0, "count", PIN_COUNT,
    invoke<1, [](const Call &c, const nex_ffi_ref *args) { return c.integer(c.delivery(args[0]).messages.Count); }>, nullptr},
  {sizeof(nex_ffi_export_v1), 0, "payload_at", PIN_PAYLOAD_AT,
    invoke<2, [](const Call &c, const nex_ffi_ref *args) { return c.body(args[0], c.number(args[1])); }>, nullptr},
  {sizeof(nex_ffi_export_v1), 0, "metadata", PIN_METADATA,
    invoke<2, [](const Call &c, const nex_ffi_ref *args) { return c.metadata(args); }>, nullptr},
  {sizeof(nex_ffi_export_v1), 0, "header", PIN_HEADER,
    invoke<3, [](const Call &c, const nex_ffi_ref *args) { return c.header(args); }>, nullptr},
  {sizeof(nex_ffi_export_v1), 0, "settle", PIN_SETTLE,
    invoke<5, [](const Call &c, const nex_ffi_ref *args) { return c.settle(args); }>, nullptr},
  {sizeof(nex_ffi_export_v1), 0, "publish_headers", PIN_PUBLISH_HEADERS,
    invoke<6, [](const Call &c, const nex_ffi_ref *args) { return c.publish(args,true); }>, nullptr},
  {sizeof(nex_ffi_export_v1), 0, "consumer", PIN_CONSUMER,
    invoke<9, [](const Call &c, const nex_ffi_ref *args) { return c.consumer(args); }>, nullptr},
  {sizeof(nex_ffi_export_v1), 0, "kv_create", PIN_KV_CREATE,
    invoke<5, [](const Call &c, const nex_ffi_ref *args) { return c.kv(args,0); }>, nullptr},
  {sizeof(nex_ffi_export_v1), 0, "kv_write", PIN_KV_WRITE,
    invoke<6, [](const Call &c, const nex_ffi_ref *args) { return c.kv(args,1); }>, nullptr},
  {sizeof(nex_ffi_export_v1), 0, "kv_revision", PIN_KV_REVISION,
    invoke<4, [](const Call &c, const nex_ffi_ref *args) { return c.kv(args,2); }>, nullptr},
  {sizeof(nex_ffi_export_v1), 0, "kv_read", PIN_KV_READ,
    invoke<5, [](const Call &c, const nex_ffi_ref *args) { return c.kv(args,3); }>, nullptr}
};
constexpr nex_ffi_module_v1 module{NEX_FFI_MODULE_ABI_V1, sizeof(nex_ffi_module_v1),
  std::size(exports), sizeof(nex_ffi_export_v1), exports};
}

extern "C" NEX_FFI_MODULE_EXPORT const nex_ffi_module_v1 *nex_ffi_module_entry(
    uint32_t abi, uint32_t size) {
  return abi == NEX_FFI_ABI_V1 && size >= NEX_FFI_V1_BORROWED_BYTES_SIZE ? &module : nullptr;
}
