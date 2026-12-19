// Run on the build host. The application needs only the CUDA driver/runtime.
#include "nv12_kernel.h"
#include <nvrtc.h>
#include <cstdio>
#include <fstream>
#include <vector>

static void check(nvrtcResult status) {
  if (status != NVRTC_SUCCESS)
    throw status;
}
int main(int argc, char **argv) {
  if (argc != 2)
    return 2;
  nvrtcProgram program = nullptr;
  try {
    check(nvrtcCreateProgram(&program, nx::gpu::convert_source, "rgb.cu",
                             0, nullptr, nullptr));
    check(nvrtcCompileProgram(program, 0, nullptr));
    size_t bytes = 0;
    check(nvrtcGetPTXSize(program, &bytes));
    std::vector<char> ptx(bytes);
    check(nvrtcGetPTX(program, ptx.data()));
    check(nvrtcDestroyProgram(&program));
    std::ofstream file(argv[1], std::ios::binary);
    for (size_t i = 0; i < bytes; ++i) {
      file << static_cast<unsigned>(static_cast<unsigned char>(ptx[i])) << ',';
      if (i % 24 == 23)
        file << '\n';
    }
    file.close();
    return file && bytes && ptx.back() == '\0' ? 0 : 1;
  } catch (nvrtcResult error) {
    if (program)
      nvrtcDestroyProgram(&program);
    std::fprintf(stderr, "Compiling NV12 conversion failed: %s\n",
                 nvrtcGetErrorString(error));
    return 1;
  }
}
