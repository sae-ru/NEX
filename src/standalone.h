#pragma once
#include "nex/native_toolchain.h"

namespace nex {
std::string standaloneOpenSSLRoot(const NativeToolchain &tools);
// Resolve exact archives before computing the build key. No -l fallback.
void selectStandaloneLibraries(NativeToolchain &tools, const BuildOptions &options,
                               bool storage, bool server);
void verifyStandalone(const std::string &path, const NativeToolchain &tools,
                      const std::string &source, const std::string &notices);
}
