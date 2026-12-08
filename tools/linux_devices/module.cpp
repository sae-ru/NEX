#include "devices.hpp"
#include "nex_ffi_module.h"
#include "operator_devices.h"

#include <algorithm>
#include <memory>
#include <unordered_map>

namespace {
using namespace nexlinux;

struct HostStatus { nex_ffi_status status; };
void checked(nex_ffi_status status) {
  if (status != NEX_FFI_OK) throw HostStatus{status};
}

struct Call {
  const nex_ffi_api_v1 &api;
  nex_ffi_call token;
  void poll() const { checked(api.poll(token)); }
  Deadline deadline(int64_t timeout) const { return Deadline(timeout, [this] { poll(); }); }

  int64_t integer(nex_ffi_ref value) const {
    int64_t result = 0;
    checked(api.get_i64(token, value, &result));
    return result;
  }

  Bytes bytes(nex_ffi_ref value, uint64_t limit) const {
    uint64_t size = 0, copied = 0;
    checked(api.byte_size(token, value, &size));
    if (size > limit) throw Failure("E_DEVICE_LIMIT", "native argument exceeds its limit");
    Bytes result(size);
    checked(api.copy_bytes(token, value, 0, result.data(), size, &copied));
    if (copied != size) throw HostStatus{NEX_FFI_INTERNAL};
    return result;
  }

  std::string text(nex_ffi_ref value, uint64_t limit = 64) const {
    const auto data = bytes(value, limit);
    return std::string(data.begin(), data.end());
  }

  Row arguments(nex_ffi_ref value) const {
    uint64_t size = 0;
    checked(api.child_count(token, value, &size));
    if (size > 16) throw Failure("E_DEVICE_LIMIT", "too many D-Bus arguments");
    Row result;
    for (uint64_t i = 0; i < size; ++i) {
      poll();
      nex_ffi_ref child = 0;
      checked(api.child(token, value, i, &child));
      result.push_back(text(child, 4096));
    }
    return result;
  }

  nex_ffi_ref result(int64_t value) const {
    nex_ffi_ref ref = 0;
    checked(api.make_i64(token, value, &ref));
    return ref;
  }

  nex_ffi_ref result(bool value) const {
    nex_ffi_ref ref = 0;
    checked(api.make_bool(token, value, &ref));
    return ref;
  }

  nex_ffi_ref result(const std::string &value) const {
    nex_ffi_ref ref = 0;
    checked(api.make_string(token, reinterpret_cast<const uint8_t *>(value.data()), value.size(), &ref));
    return ref;
  }

  nex_ffi_ref result(const Bytes &value) const {
    nex_ffi_ref ref = 0;
    checked(api.make_bytes(token, value.data(), value.size(), &ref));
    return ref;
  }

  template<class T> nex_ffi_ref result(const std::vector<T> &values) const {
    std::vector<nex_ffi_ref> children;
    children.reserve(values.size());
    for (const auto &value : values) {
      poll();
      children.push_back(result(value));
    }
    nex_ffi_ref ref = 0;
    checked(api.make_list(token, children.data(), children.size(), &ref));
    return ref;
  }

  nex_ffi_status fail(const Failure &error, nex_ffi_ref *out) const {
    const std::string_view code(error.code), message(error.what());
    return api.make_failure(token, reinterpret_cast<const uint8_t *>(code.data()), code.size(),
                            reinterpret_cast<const uint8_t *>(message.data()), message.size(), out);
  }
};

struct State {
  std::unordered_map<std::string, std::unique_ptr<Port>> ports;

  State() {
    for (const auto &device : operatorDevices)
      ports.emplace(device.name, std::make_unique<Port>(device));
  }

  Port &port(const std::string &name) const {
    const auto found = ports.find(name);
    if (found == ports.end()) throw Failure("E_DEVICE_GRANT", "device alias is not in the provider policy");
    return *found->second;
  }

  static const BusSpec &bus(const std::string &name) {
    const auto found = std::find_if(operatorBus.begin(), operatorBus.end(),
                                   [&](const BusSpec &spec) { return name == spec.name; });
    if (found == operatorBus.end()) throw Failure("E_DEVICE_GRANT", "D-Bus method alias is not in the provider policy");
    return *found;
  }
};

enum class Operation { Discover, Wait, Connect, Close, Read, Write, Bus };

template<Operation op, uint64_t count>
nex_ffi_status invoke(const nex_ffi_api_v1 *api, nex_ffi_call token, const nex_ffi_ref *args,
                      uint64_t actual, nex_ffi_ref *out, void *user) noexcept {
  if (!api || api->abi_version != 1 || api->struct_size < NEX_FFI_V1_TYPED_SIZE ||
      actual != count || !args || !out || !user)
    return NEX_FFI_ARGUMENT;
  const Call call{*api, token};
  const auto &state = *static_cast<State *>(user);
  try {
    try {
      call.poll();
      const auto name = call.text(args[0]);
      const auto deadline = call.deadline(call.integer(args[count - 1]));
      nex_ffi_ref output = 0;
      if constexpr (op == Operation::Discover) output = call.result(discover(name, deadline));
      if constexpr (op == Operation::Wait) output = call.result(waitChange(name, deadline));
      if constexpr (op == Operation::Connect) {
        state.port(name).connect(deadline);
        output = call.result(true);
      }
      if constexpr (op == Operation::Close) output = call.result(state.port(name).close(deadline));
      if constexpr (op == Operation::Read) output = call.result(state.port(name).read(call.integer(args[1]), deadline));
      if constexpr (op == Operation::Write) output = call.result(state.port(name).write(call.bytes(args[1], 65536), deadline));
      if constexpr (op == Operation::Bus) output = call.result(busCall(State::bus(name), call.arguments(args[1]), deadline));
      call.poll();
      return api->make_success(token, output, out);
    } catch (const Failure &error) {
      call.poll();
      return call.fail(error, out);
    }
  } catch (const HostStatus &error) {
    return error.status;
  } catch (const std::bad_alloc &) {
    return NEX_FFI_LIMIT;
  } catch (...) {
    return NEX_FFI_INTERNAL;
  }
}
}

extern "C" NEX_FFI_MODULE_EXPORT const nex_ffi_module_v1 *nex_ffi_module_entry(uint32_t abi, uint32_t size) {
  if (abi != 1 || size < NEX_FFI_V1_TYPED_SIZE) return nullptr;
  try {
    static State state;
    static const nex_ffi_export_v1 exports[]{
      {sizeof(nex_ffi_export_v1), 0, "discover", PIN_DISCOVER, invoke<Operation::Discover, 2>, &state},
      {sizeof(nex_ffi_export_v1), 0, "wait", PIN_WAIT, invoke<Operation::Wait, 2>, &state},
      {sizeof(nex_ffi_export_v1), 0, "connect", PIN_CONNECT, invoke<Operation::Connect, 2>, &state},
      {sizeof(nex_ffi_export_v1), 0, "close", PIN_CLOSE, invoke<Operation::Close, 2>, &state},
      {sizeof(nex_ffi_export_v1), 0, "read", PIN_READ, invoke<Operation::Read, 3>, &state},
      {sizeof(nex_ffi_export_v1), 0, "write", PIN_WRITE, invoke<Operation::Write, 3>, &state},
      {sizeof(nex_ffi_export_v1), 0, "bus", PIN_BUS, invoke<Operation::Bus, 3>, &state},
    };
    static const nex_ffi_module_v1 module{NEX_FFI_MODULE_ABI_V1, sizeof(nex_ffi_module_v1), std::size(exports), sizeof(nex_ffi_export_v1), exports};
    return &module;
  } catch (...) {
    return nullptr;
  }
}
