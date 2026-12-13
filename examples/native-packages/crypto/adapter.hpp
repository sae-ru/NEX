#pragma once
#include "../buffers.hpp"
#include <openssl/evp.h>
#include <string>

namespace nexkit {
inline std::string sha256_hex(const uint8_t* data, size_t count) {
  unsigned char digest[EVP_MAX_MD_SIZE];
  unsigned length = 0;
  check(EVP_Digest(data, count, digest, &length, EVP_sha256(), nullptr) == 1 && length == 32);
  constexpr char digits[] = "0123456789abcdef";
  std::string result;
  result.reserve(64);
  for (unsigned i = 0; i < length; ++i) {
    result += digits[digest[i] >> 4];
    result += digits[digest[i] & 15];
  }
  return result;
}
} // namespace nexkit
