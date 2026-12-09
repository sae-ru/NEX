#include "nex_ffi_module.h"
#include "operator_endpoints.h"
#include <nats/nats.h>

#include <algorithm>
#include <chrono>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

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
  const auto match = std::find_if(endpoints.begin(), endpoints.end(),
    [&](const auto &endpoint) { return endpoint.alias == alias; });
  if (match == endpoints.end()) throw Error{"CAPABILITY", "JetStream endpoint is unconfigured"};
  return *match;
}

struct Session {
  Owner<natsConnection, natsConnection_Destroy> connection{nullptr, natsConnection_Destroy};
  Owner<jsCtx, jsCtx_Destroy> jetstream{nullptr, jsCtx_Destroy};
  Session(const Endpoint &endpoint, const Deadline &deadline) {
    natsOptions *raw = nullptr;
    checked(natsOptions_Create(&raw));
    Owner<natsOptions, natsOptions_Destroy> opts(raw, natsOptions_Destroy);
    checked(natsOptions_SetURL(opts.get(), endpoint.url));
    checked(natsOptions_SetAllowReconnect(opts.get(), false));
    checked(natsOptions_SetIgnoreDiscoveredServers(opts.get(), true));
    if (*endpoint.ca) {
      checked(natsOptions_SetSecure(opts.get(), true));
      checked(natsOptions_LoadCATrustedCertificates(opts.get(), endpoint.ca));
    }
    if (*endpoint.credentials)
      checked(natsOptions_SetUserCredentialsFromFiles(opts.get(), endpoint.credentials, nullptr));
    checked(natsOptions_SetTimeout(opts.get(), deadline.remaining()));
    natsConnection *connected = nullptr;
    checked(natsConnection_Connect(&connected, opts.get()));
    connection.reset(connected);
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
  bool acknowledged = false;

  Delivery(const Endpoint &endpoint, const std::string &stream, const std::string &consumer,
           const Deadline &deadline) : session(endpoint, deadline) {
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
      checked(natsSubscription_Fetch(&messages, sub, 1, deadline.remaining(), nullptr));
      if (messages.Count != 1 || !messages.Msgs || !messages.Msgs[0])
        throw Error{"E_JETSTREAM", "fetch returned no delivery"};
      if (natsMsg_GetDataLength(messages.Msgs[0]) > int(maximumPayload))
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

  nex_ffi_ref publish(const nex_ffi_ref *args) const {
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
    checked(js_Publish(&raw, session.jetstream.get(), subject.c_str(), data, int(length), &options, nullptr));
    Owner<jsPubAck, jsPubAck_Destroy> ack(raw, jsPubAck_Destroy);
    if (!ack || ack->Sequence == 0 || ack->Sequence > uint64_t(std::numeric_limits<int64_t>::max()))
      throw Error{"E_JETSTREAM", "publish returned an invalid stream sequence"};
    nex_ffi_ref out = 0;
    require(api.make_i64(token, int64_t(ack->Sequence), &out));
    return out;
  }

  nex_ffi_ref pull(const nex_ffi_ref *args) const {
    struct Request {
      const Endpoint &endpoint;
      std::string stream, consumer;
      Deadline deadline;
      std::optional<Error> error{};
    };
    Request request{granted(text(args[0], 64)), text(args[1], 64), text(args[2], 64), deadline(args[3])};
    auto create = [](const nex_ffi_api_v1 *, nex_ffi_call, void *input, void **output) -> nex_ffi_status {
      auto &r = *static_cast<Request *>(input);
      try {
        *output = new Delivery(r.endpoint, r.stream, r.consumer, r.deadline);
        return NEX_FFI_OK;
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
    const auto status = api.resource_create(token, type, sizeof(Delivery) + maximumPayload, create,
      [](void *ptr) { delete static_cast<Delivery *>(ptr); }, &request, &out);
    if (request.error) throw *request.error;
    require(status);
    return out;
  }

  nex_ffi_ref body(nex_ffi_ref ref) const {
    const auto message = delivery(ref).messages.Msgs[0];
    nex_ffi_ref out = 0;
    require(api.make_bytes(token, reinterpret_cast<const uint8_t *>(natsMsg_GetData(message)),
                           natsMsg_GetDataLength(message), &out));
    return out;
  }

  nex_ffi_ref ack(const nex_ffi_ref *args) const {
    auto &message = delivery(args[0]);
    const auto timeout = deadline(args[1]);
    std::unique_lock lock(message.acknowledging, std::defer_lock);
    do poll(); while (!lock.try_lock_for(std::chrono::milliseconds(std::min<int64_t>(20, timeout.remaining()))));
    if (!message.acknowledged) {
      jsOptions options;
      checked(jsOptions_Init(&options));
      options.Wait = timeout.remaining();
      checked(natsMsg_AckSync(message.messages.Msgs[0], &options, nullptr));
      message.acknowledged = true;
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
    invoke<2, [](const Call &c, const nex_ffi_ref *args) { return c.ack(args); }>, nullptr}
};
constexpr nex_ffi_module_v1 module{NEX_FFI_MODULE_ABI_V1, sizeof(nex_ffi_module_v1),
  std::size(exports), sizeof(nex_ffi_export_v1), exports};
}

extern "C" NEX_FFI_MODULE_EXPORT const nex_ffi_module_v1 *nex_ffi_module_entry(
    uint32_t abi, uint32_t size) {
  return abi == NEX_FFI_ABI_V1 && size >= NEX_FFI_V1_BORROWED_BYTES_SIZE ? &module : nullptr;
}
