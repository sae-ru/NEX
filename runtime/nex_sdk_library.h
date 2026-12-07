#pragma once
#include <bit>
#include <initializer_list>
#include <string>
#if defined(_WIN32)
#include "nex_platform.h"
#elif !defined(__wasm__)
#include <dlfcn.h>
#endif

namespace nexrt {
class SdkLibrary {
  void *handle=nullptr;
public:
  explicit SdkLibrary(std::initializer_list<const char *> names,const std::string &explicitPath={}) {
    const auto open=[&](const char *name,bool absolute){
#ifndef _WIN32
      (void)absolute;
#endif
#if defined(_WIN32)
      handle=LoadLibraryExW(platform::wide(name).c_str(),nullptr,
        LOAD_LIBRARY_SEARCH_SYSTEM32|LOAD_LIBRARY_SEARCH_APPLICATION_DIR|LOAD_LIBRARY_SEARCH_USER_DIRS|
        (absolute?LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR:0));
#elif !defined(__wasm__)
      handle=dlopen(name,RTLD_NOW|RTLD_LOCAL);
#else
      (void)name;
#endif
    };
    if(!explicitPath.empty()){open(explicitPath.c_str(),true);return;}
    for(auto name:names){open(name,false);if(handle)break;}
  }
  SdkLibrary(const SdkLibrary &)=delete;
  SdkLibrary &operator=(const SdkLibrary &)=delete;
  ~SdkLibrary() {
    if(!handle)return;
#if defined(_WIN32)
    FreeLibrary(static_cast<HMODULE>(handle));
#elif !defined(__wasm__)
    dlclose(handle);
#endif
  }

  template<class F> F load(const char *name) const {
    if(handle) {
#if defined(_WIN32)
      if(auto address=GetProcAddress(static_cast<HMODULE>(handle),name))return std::bit_cast<F>(address);
#elif !defined(__wasm__)
      if(auto address=dlsym(handle,name))return std::bit_cast<F>(address);
#endif
    }
    throw DataError("E_SDK_LIBRARY","host system library unavailable for "+std::string(name));
  }
};
}
