#ifndef NEX_FFI_MODULE_H
#define NEX_FFI_MODULE_H
#include "nex_ffi.h"
#ifdef __cplusplus
extern "C" {
#endif
#define NEX_FFI_MODULE_ABI_V1 UINT32_C(1)
typedef struct nex_ffi_export_v1 {
  uint32_t struct_size;
  uint32_t reserved;
  const char *name;
  const char *signature_sha256;
  nex_ffi_callback_v1 callback;
  void *user;
} nex_ffi_export_v1;
/* Optional synchronous leaf operation. The sole argument is borrowed for
   the duration of the call. No reference tokens or ownership escape. Return
   0/1 for success and -1 with NUL-terminated UTF-8 error fields for failure.
   Keep the ordinary callback for older hosts and non-default limits. */
#define NEX_FFI_ACTION_TAG UINT64_C(0x4e45584143543031)
typedef struct nex_ffi_action_error_v1 {
  char code[64];
  char message[512];
} nex_ffi_action_error_v1;
typedef int32_t (*nex_ffi_action_fn_v1)(void *,nex_ffi_action_error_v1 *);
typedef struct nex_ffi_action_v1 {
  nex_ffi_export_v1 base;
  uint64_t tag;
  nex_ffi_action_fn_v1 action;
} nex_ffi_action_v1;
typedef struct nex_ffi_module_v1 {
  uint32_t abi_version;
  uint32_t struct_size;
  uint64_t export_count;
  uint64_t export_stride;
  const nex_ffi_export_v1 *exports;
} nex_ffi_module_v1;
typedef const nex_ffi_module_v1 *(*nex_ffi_module_entry_fn)(uint32_t,uint32_t);
/* A module exports exactly this getter; callbacks use the host's value table. */
#if defined(_WIN32)
#define NEX_FFI_MODULE_EXPORT __declspec(dllexport)
#else
#define NEX_FFI_MODULE_EXPORT __attribute__((visibility("default")))
#endif
NEX_FFI_MODULE_EXPORT const nex_ffi_module_v1 *nex_ffi_module_entry(
    uint32_t host_abi_version,uint32_t host_api_size);
#ifdef __cplusplus
}
#endif
#endif
