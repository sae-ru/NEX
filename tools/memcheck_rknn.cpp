// Optional Rockchip headers are provided by the operator, not redistributed.
#include <array>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <rknn_api.h>
#include <rknn_matmul_api.h>
#include <stdexcept>

namespace {
void check(int code) {
  if (code != RKNN_SUCC)
    throw std::runtime_error("RKNN call failed");
}
struct Multiply {
  rknn_matmul_ctx ctx{};
  std::array<rknn_tensor_mem *, 3> buffers{};
  int release() {
    int failed = 0;
    for (auto &mem : buffers) {
      if (mem && rknn_destroy_mem(ctx, mem) != RKNN_SUCC)
        ++failed;
      mem = nullptr;
    }
    if (ctx && rknn_matmul_destroy(ctx) != RKNN_SUCC)
      ++failed;
    ctx = 0;
    return failed;
  }
  ~Multiply() { release(); }
  void run() {
    rknn_matmul_info info{};
    rknn_matmul_io_attr io{};
    info.M = 1;
    info.K = 32;
    info.N = 32;
    info.type = RKNN_INT8_MM_INT8_TO_INT32;
    info.B_layout = RKNN_MM_LAYOUT_NORM;
    info.AC_layout = RKNN_MM_LAYOUT_NORM;
    check(rknn_matmul_create(&ctx, &info, &io));
    std::array<rknn_matmul_tensor_attr *, 3> attrs{&io.A, &io.B, &io.C};
    constexpr uint32_t sizes[] = {32, 1024, 128};
    for (size_t i = 0; i < 3; ++i) {
      if (attrs[i]->size != sizes[i])
        throw std::runtime_error("unexpected RKNN layout");
      auto *mem = buffers[i] = rknn_create_mem(ctx, sizes[i]);
      if (!mem || !mem->virt_addr || mem->size < sizes[i])
        throw std::runtime_error("allocation failed");
      if (i < 2)
        std::memset(mem->virt_addr, 1, sizes[i]);
      check(rknn_matmul_set_io_mem(ctx, mem, attrs[i]));
    }
    check(rknn_matmul_run(ctx));
    const auto *out = static_cast<const int32_t *>(buffers[2]->virt_addr);
    for (size_t i = 0; i < 32; ++i)
      if (out[i] != 32)
        throw std::runtime_error("RKNN result mismatch");
    check(release());
  }
};
} // namespace
int main(int argc, char **argv) try {
  if (argc != 2)
    return 2;
  int n = std::atoi(argv[1]);
  if (n < 1 || n > 1000)
    return 2;
  for (int i = 0; i < n; ++i)
    Multiply{}.run();
  return 0;
} catch (...) {
  return 1;
}
