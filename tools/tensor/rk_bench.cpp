#include "rknn.hpp"
#include <chrono>
#include <fstream>
#include <iostream>
using namespace nx;
std::vector<uint8_t> load(const char *path) {
  std::ifstream f(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(f), {}};
}
int main() {
  configure();
  Rknn model("model.bin");
  auto x = load("x0"), expected = load("y0");
  if (model.input.type != RKNN_TENSOR_INT8 ||
      model.input.fmt != RKNN_TENSOR_NHWC || x.size() != model.input.size ||
      expected.size() != 4 * model.output.n_elems)
    return 2;
  rknn_input in{};
  in.fmt = model.input.fmt;
  in.type = model.input.type;
  in.size = x.size();
  in.buf = x.data();
  std::vector<uint8_t> y(expected.size());
  for (int i = -16; i < 160; ++i) {
    rknn_output out{};
    out.is_prealloc = out.want_float = 1;
    out.buf = y.data();
    out.size = y.size();
    auto start = std::chrono::steady_clock::now();
    model.check(rknn_inputs_set(model.ctx, 1, &in));
    model.check(rknn_run(model.ctx, nullptr));
    model.check(rknn_outputs_get(model.ctx, 1, &out, nullptr));
    model.check(rknn_outputs_release(model.ctx, 1, &out));
    auto end = std::chrono::steady_clock::now();
    if (y != expected)
      return 3;
    if (i >= 0)
      std::cout << std::chrono::duration_cast<std::chrono::nanoseconds>(end -
                                                                        start)
                       .count()
                << "\n";
  }
}
