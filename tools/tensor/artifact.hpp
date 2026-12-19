#pragma once
#include "tensor.hpp"
#include <cstdlib>
#include <fstream>
#include <iomanip>
#ifdef _WIN32
#include <windows.h>

// bcrypt.h requires Windows types, including ULONG and NTSTATUS.
#include <bcrypt.h>
#else
#include <openssl/sha.h>
#endif
#include <sstream>

namespace nx {
inline string digest(const uint8_t *data, size_t n) {
  unsigned char md[32];
#ifdef _WIN32
  BCRYPT_ALG_HANDLE algorithm = nullptr;
  need(n <= ULONG_MAX &&
           BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM,
                                       nullptr, 0) == 0,
       "E_TENSOR_ARTIFACT", "SHA-256 unavailable");
  auto result = BCryptHash(algorithm, nullptr, 0, const_cast<PUCHAR>(data),
                           static_cast<ULONG>(n), md, sizeof md);
  BCryptCloseAlgorithmProvider(algorithm, 0);
  need(result == 0, "E_TENSOR_ARTIFACT", "SHA-256 failed");
#else
  need(SHA256(data, n, md) != nullptr, "E_TENSOR_ARTIFACT", "SHA-256 failed");
#endif
  std::ostringstream hex;
  for (auto b : md)
    hex << std::hex << std::setw(2) << std::setfill('0') << int(b);
  return hex.str();
}
// Models live outside the executable FFI bundle. The pin belongs to the module.
inline std::vector<uint8_t> artifact(const string &alias, string *checked_sha=nullptr) {
  static const std::pair<const char *, const char *> pins[] = {
#include "artifacts.inc"
      {"", ""}};
  auto p = std::find_if(std::begin(pins), std::end(pins),
                        [&](auto &p) { return alias == p.first; });
  need(!alias.empty() && p != std::end(pins), "E_TENSOR_ARTIFACT",
       "unknown artifact");
  auto dir = std::getenv("NEX_TENSOR_MODEL_DIR");
  need(dir && *dir, "E_TENSOR_ARTIFACT", "set NEX_TENSOR_MODEL_DIR");
  std::ifstream f(string(dir) + "/" + alias, std::ios::binary | std::ios::ate);
  auto n = f.tellg();
  need(n > 0, "E_TENSOR_ARTIFACT", "unreadable or empty artifact");
  if (uint64_t(n) > limits.artifact)
    throw Error("E_TENSOR_ARTIFACT",
                "bytes required " + std::to_string(uint64_t(n)) + ", limit " +
                    std::to_string(limits.artifact));
  std::vector<uint8_t> v(static_cast<size_t>(n));
  f.seekg(0);
  need(bool(f.read(reinterpret_cast<char *>(v.data()), n)), "E_TENSOR_ARTIFACT",
       "incomplete artifact");
  need(digest(v.data(), v.size()) == p->second, "E_TENSOR_ARTIFACT",
       "artifact digest mismatch");
  if(checked_sha)*checked_sha=p->second;
  return v;
}
} // namespace nx
