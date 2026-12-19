// Share only construction and validation with the adapter. Time the ORT C API
// directly.
#include "config.hpp"
#include "tensor.hpp"
#ifdef NX_CUDA
#include "cuda.hpp"
#endif
#include "onnx.hpp"
#include <chrono>
#include <iostream>
using namespace nx;

int main(int argc, char **argv) try {
  if (argc < 5)
    return 2;
  configure();
  int count = std::stoi(argv[3]);
  if (count <= 0)
    return 2;
  Shape shape;
  for (int i = 4; i < argc; i++)
    shape.push_back(std::stoll(argv[i]));
  Onnx s(argv[1], argv[2], 0, 8);
  auto x = Tensor::cpu(shape, dtype("f32"));
  std::fill_n(reinterpret_cast<float *>(x.data()), volume(shape), 1.0f);
#ifdef NX_CUDA
  if (s.target.device_type == kDLCUDA)
    x = gpu::upload(x, 0, 0);
#endif
  Onnx::Bound prepared(s, {x}, nullptr, {}, true);
  std::vector<int64_t> samples(count);
  for (int i = -8; i < count; ++i) {
    auto start = std::chrono::steady_clock::now();
    s.check(s.api->RunWithBinding(s.session, nullptr, prepared.binding));
    s.check(s.api->SynchronizeBoundOutputs(prepared.binding));
    auto end = std::chrono::steady_clock::now();
    if (i >= 0)
      samples[i] =
          std::chrono::duration_cast<std::chrono::nanoseconds>(end - start)
              .count();
  }
  for (auto t : samples)
    std::cout << t << "\n";
  auto y = prepared.outputs.front();
#ifdef NX_CUDA
  if (y.device.device_type == kDLCUDA)
    y = gpu::download(y, 0);
#endif
  y.wait();
  std::cout << digest(y.data(), y.size()) << "\n";
} catch (const Error &e) {
  std::cerr << e.code << ": " << e.what() << "\n";
  return 2;
} catch (const std::exception &e) {
  std::cerr << e.what() << "\n";
  return 2;
}
