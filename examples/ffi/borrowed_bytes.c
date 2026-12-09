/* Compile this adapter with SAMPLE_SIGNATURE set to the checked "checksum" signature. */
#include "nex_ffi_module.h"

#ifndef SAMPLE_SIGNATURE
#error "define SAMPLE_SIGNATURE as the checked 64-character signature SHA-256"
#endif

static nex_ffi_status checksum(const nex_ffi_api_v1 *api, nex_ffi_call call,
    const nex_ffi_ref *args, uint64_t count, nex_ffi_ref *out, void *user) {
  (void)user;
  if (!api || api->struct_size < NEX_FFI_V1_BORROWED_BYTES_SIZE || !api->borrow_bytes ||
      count != 1 || !args || !out)
    return NEX_FFI_ARGUMENT;
  uint64_t size = 0;
  const uint8_t *view = NULL;
  nex_ffi_status status = api->byte_size(call, args[0], &size);
  if (status != NEX_FFI_OK) return status;
  status = api->borrow_bytes(call, args[0], 0, size, &view);
  if (status != NEX_FFI_OK) return status;
  int64_t sum = 0;
  for (uint64_t i = 0; i < size; ++i) {
    if (i % 65536 == 0) {
      status = api->poll(call);
      if (status != NEX_FFI_OK) return status;
    }
    sum = (sum + view[i]) % INT64_C(2147483647);
  }
  return api->make_i64(call, sum, out);
}

const nex_ffi_module_v1 *nex_ffi_module_entry(uint32_t abi, uint32_t size) {
  static const nex_ffi_export_v1 exports[] = {
      {sizeof(nex_ffi_export_v1), 0, "checksum", SAMPLE_SIGNATURE, checksum, NULL}
  };
  static const nex_ffi_module_v1 module = {
      NEX_FFI_MODULE_ABI_V1, sizeof(nex_ffi_module_v1), 1, sizeof(nex_ffi_export_v1), exports
  };
  if (abi != NEX_FFI_ABI_V1 || size < NEX_FFI_V1_BORROWED_BYTES_SIZE) return NULL;
  return &module;
}
