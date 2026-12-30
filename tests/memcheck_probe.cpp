// Intentionally leave one allocation outstanding in a disposable test process.
// No special environment variable or leak injection path exists in production.
#include "nex_profile.h"
#include <string_view>
#include <thread>

#define HASH "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"
extern "C" const char *nex_profile_build_info() {
  return "{\"schema\":\"nex.profile-build/1\",\"revision\":\"" HASH
         "\",\"build_key\":\"" HASH "\"}";
}

int main(int argc, char **argv) {
  nex_profile_enter("probe::caller", "probe.nex", 3, HASH);
  nex_profile_enter("probe::allocate", "probe.nex", 17, HASH);
  auto *data = new char[73];
  nex_profile_allocation(data, 73, 1);
  nex_profile_leave();
  nex_profile_leave();
  if (argc == 2 && std::string_view(argv[1]) == "release") {
    std::thread other([&] {
      nex_profile_enter("probe::release", "probe.nex", 25, HASH);
      nex_profile_free(data);
      delete[] data;
      nex_profile_leave();
    });
    other.join();
  }
}
