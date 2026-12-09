#include "nex_ffi_module.h"
#include "process.hpp"
#include "operator_tools.h"
#include <memory>
#include <string_view>

namespace {
using nexprocess::Child;
using nexprocess::Deadline;
using nexprocess::Error;

struct Status { nex_ffi_status code; };
void checked(nex_ffi_status status) {
  if (status != NEX_FFI_OK) throw Status{status};
}

struct Call {
  const nex_ffi_api_v1 &api;
  nex_ffi_call token;
  void poll() const { checked(api.poll(token)); }
  int64_t integer(nex_ffi_ref value) const {
    int64_t result = 0;
    checked(api.get_i64(token, value, &result));
    return result;
  }
  bool boolean(nex_ffi_ref value) const {
    uint32_t result = 0;
    checked(api.get_bool(token, value, &result));
    return result != 0;
  }
  std::string text(nex_ffi_ref value, size_t maximum) const {
    uint64_t size = 0, copied = 0;
    checked(api.byte_size(token, value, &size));
    if (size > maximum) throw Error{"E_PROCESS_LIMIT", "process argument or alias exceeds its limit"};
    std::string result(size, '\0');
    checked(api.copy_bytes(token, value, 0, reinterpret_cast<uint8_t *>(result.data()), size, &copied));
    if (result.find('\0') != std::string::npos)
      throw Error{"VALIDATION", "process argument contains NUL"};
    if (copied != size) throw Status{NEX_FFI_INTERNAL};
    return result;
  }
  std::vector<std::string> arguments(nex_ffi_ref value) const {
    uint64_t size = 0;
    checked(api.child_count(token, value, &size));
    if (size > 64) throw Error{"E_PROCESS_LIMIT", "too many process arguments"};
    size_t total = 0;
    std::vector<std::string> result;
    for (size_t i = 0; i < size; ++i) {
      nex_ffi_ref item = 0;
      checked(api.child(token, value, i, &item));
      auto arg = text(item, 4096);
      checked(api.release(token, item));
      total += arg.size() + 1;
      if (total > 32768) throw Error{"E_PROCESS_LIMIT", "process arguments exceed 32768 bytes"};
      result.push_back(std::move(arg));
    }
    return result;
  }
  Child &child(nex_ffi_ref ref) const {
    nex_ffi_type type = 0;
    void *pointer = nullptr;
    checked(api.argument_type(token, 0, &type));
    checked(api.resource_borrow(token, ref, type, &pointer));
    return *static_cast<Child *>(pointer);
  }
  nex_ffi_ref launch(const std::string &alias, std::vector<std::string> arguments) const {
    const auto grant = std::find_if(tools.begin(), tools.end(), [&](const auto &row) { return row.first == alias; });
    if (grant == tools.end()) throw Error{"CAPABILITY", "process alias is absent from the provider policy"};
    struct Request { std::string path; std::vector<std::string> arguments; std::optional<Error> failure{}; };
    Request request{std::string(grant->second), std::move(arguments)};
    const auto create = [](const nex_ffi_api_v1 *, nex_ffi_call, void *context, void **out) -> nex_ffi_status {
      auto &input = *static_cast<Request *>(context);
      try {
        *out = new Child(input.path, std::move(input.arguments));
        return NEX_FFI_OK;
      } catch (const Error &error) {
        input.failure = error;
        return NEX_FFI_INTERNAL;
      } catch (const std::bad_alloc &) {
        return NEX_FFI_LIMIT;
      } catch (...) {
        return NEX_FFI_INTERNAL;
      }
    };
    const auto destroy = [](void *p) { delete static_cast<Child *>(p); };
    nex_ffi_type result = 0, type = 0;
    checked(api.result_type(token, &result));
    checked(api.type_child(token, result, 0, 0, &type));
    nex_ffi_ref out = 0;
    const auto status = api.resource_create(token, type, sizeof(Child), create, destroy, &request, &out);
    if (request.failure) throw *request.failure;
    checked(status);
    return out;
  }
};

nex_ffi_ref outputChunk(const Call &call, const nexprocess::OutputChunk &chunk) {
  const auto &api = call.api;
  const auto token = call.token;
  nex_ffi_type result = 0, record = 0;
  checked(api.result_type(token, &result));
  checked(api.type_child(token, result, 0, 0, &record));
  std::array<nex_ffi_ref, 3> fields{};
  checked(api.make_bytes(token, chunk.data.data(), chunk.data.size(), &fields[0]));
  checked(api.make_bool(token, chunk.stderrStream, &fields[1]));
  checked(api.make_bool(token, chunk.done, &fields[2]));
  nex_ffi_ref out = 0;
  checked(api.make_nominal(token, record, 0, fields.data(), fields.size(), &out));
  return out;
}

enum class Operation { Launch, Read, ReadOutput, Write, CloseInput, Wait };

template<Operation op, size_t count>
nex_ffi_status invoke(const nex_ffi_api_v1 *api, nex_ffi_call token, const nex_ffi_ref *args,
                      uint64_t n, nex_ffi_ref *out, void *) noexcept {
  if (!api || api->abi_version != 1 || api->struct_size < NEX_FFI_V1_BORROWED_BYTES_SIZE ||
      n != count || !args || !out) return NEX_FFI_ARGUMENT;
  const Call call{*api,token};
  const auto check = [&] { call.poll(); };
  try {
    try {
      check();
      nex_ffi_ref value = 0;
      if constexpr (op == Operation::Launch) {
        value = call.launch(call.text(args[0], 48), call.arguments(args[1]));
      } else {
        auto &child = call.child(args[0]);
        Deadline deadline(call.integer(args[count-1]));
        if constexpr (op == Operation::Read || op == Operation::ReadOutput) {
          const auto size = call.integer(args[count-2]);
          if (size < 1 || size > 65536) throw Error{"E_PROCESS_LIMIT", "read size must be in 1..65536 bytes"};
          if constexpr (op == Operation::Read) {
            const auto bytes = child.read(call.boolean(args[1]), size_t(size), deadline, check);
            checked(api->make_bytes(token, bytes.data(), bytes.size(), &value));
          } else {
            value = outputChunk(call, child.readOutput(size_t(size), deadline, check));
          }
        } else if constexpr (op == Operation::Write) {
          uint64_t size = 0;
          const uint8_t *data = nullptr;
          checked(api->byte_size(token, args[1], &size));
          if (!size || size > 65536) throw Error{"E_PROCESS_LIMIT", "write size must be in 1..65536 bytes"};
          checked(api->borrow_bytes(token, args[1], 0, size, &data));
          checked(api->make_i64(token, child.write({data, size_t(size)}, deadline, check), &value));
        } else if constexpr (op == Operation::CloseInput) {
          checked(api->make_bool(token, child.closeInput(deadline, check), &value));
        } else {
          checked(api->make_i64(token, child.wait(call.boolean(args[1]), deadline, check), &value));
        }
      }
      check();
      return api->make_success(token, value, out);
    } catch (const Error &error) {
      const std::string_view code(error.code), message(error.message);
      return api->make_failure(token, reinterpret_cast<const uint8_t *>(code.data()), code.size(),
          reinterpret_cast<const uint8_t *>(message.data()), message.size(), out);
    }
  } catch (const Status &error) { return error.code; }
  catch (const std::bad_alloc &) { return NEX_FFI_LIMIT; }
  catch (...) { return NEX_FFI_INTERNAL; }
}
}

extern "C" NEX_FFI_MODULE_EXPORT const nex_ffi_module_v1 *nex_ffi_module_entry(uint32_t abi, uint32_t size) {
  if (abi != 1 || size < NEX_FFI_V1_BORROWED_BYTES_SIZE) return nullptr;
  static const nex_ffi_export_v1 exports[]{
    {sizeof(nex_ffi_export_v1),0,"launch",PIN_LAUNCH,invoke<Operation::Launch,2>,nullptr},
    {sizeof(nex_ffi_export_v1),0,"read",PIN_READ,invoke<Operation::Read,4>,nullptr},
    {sizeof(nex_ffi_export_v1),0,"read_output",PIN_READ_OUTPUT,invoke<Operation::ReadOutput,3>,nullptr},
    {sizeof(nex_ffi_export_v1),0,"write",PIN_WRITE,invoke<Operation::Write,3>,nullptr},
    {sizeof(nex_ffi_export_v1),0,"close_input",PIN_CLOSE_INPUT,invoke<Operation::CloseInput,2>,nullptr},
    {sizeof(nex_ffi_export_v1),0,"wait",PIN_WAIT,invoke<Operation::Wait,3>,nullptr},
  };
  static const nex_ffi_module_v1 module{
    NEX_FFI_MODULE_ABI_V1,sizeof(nex_ffi_module_v1),std::size(exports),sizeof(nex_ffi_export_v1),exports
  };
  return &module;
}
