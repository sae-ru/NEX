// Independent consumer used by native_tensor. No tensor headers or vendor SDK.
#include "nex_ffi_module.h"
#include "probe_signature.h"
static nex_ffi_status inspect(const nex_ffi_api_v1 *api, nex_ffi_call call,
                              const nex_ffi_ref *args, uint64_t n,
                              nex_ffi_ref *out, void *) noexcept {
  if (!api || n != 1 || !args || !out)
    return NEX_FFI_ARGUMENT;
  uint64_t size = 0;
  auto s = api->byte_size(call, args[0], &size);
  if (s != NEX_FFI_OK || size != 24883200)
    return NEX_FFI_ARGUMENT;
  const uint8_t *base = nullptr;
  s = api->borrow_bytes(call, args[0], 0, size, &base);
  if (s != NEX_FFI_OK)
    return s;
  nex_ffi_bytes_pin_v1 view{};
  s = api->pin_bytes(call, args[0], size - 4, 4, &view);
  if (s != NEX_FFI_OK)
    return s;
  bool matched = view.data == base + size - 4 && view.length == 4 &&
                 view.data[0] == 0 && view.data[1] == 0 &&
                 view.data[2] == 128 && view.data[3] == 63;
  view.release(view.owner);
  nex_ffi_ref r;
  s = api->make_bool(call, matched, &r);
  return s == NEX_FFI_OK ? api->make_success(call, r, out) : s;
}
extern "C" NEX_FFI_MODULE_EXPORT const nex_ffi_module_v1 *
nex_ffi_module_entry(uint32_t abi, uint32_t size) {
  static const nex_ffi_export_v1 item{
      sizeof(nex_ffi_export_v1), 0, "inspect", PROBE_PIN, inspect, nullptr};
  static const nex_ffi_module_v1 module{
      NEX_FFI_MODULE_ABI_V1, sizeof(nex_ffi_module_v1), 1, sizeof(item), &item};
  return abi == NEX_FFI_ABI_V1 && size >= NEX_FFI_V1_PINNED_BYTES_SIZE
             ? &module
             : nullptr;
}
