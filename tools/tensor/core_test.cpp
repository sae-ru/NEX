#include "assignment.hpp"
#include "tensor.hpp"
#include <cassert>
#include <iostream>
using namespace nx;
int main() {
  for (auto type : {"u8", "i8", "i32", "i64", "f16", "f32", "f64"})
    assert(name(dtype(type)) == type);
  for (int i = 0; i < 10000; ++i) {
    auto x = Tensor::cpu({4, 16}, dtype("u8"));
    x.data()[18] = 42;
    auto y = x.slice(0, 1, 2, 1).slice(1, 2, 5, 2);
    auto *m = export_dl(y);
    auto p = y.data();
    std::weak_ptr<Storage> lifetime = x.storage;
    x = {};
    y = {};
    assert(!lifetime.expired());
    {
      auto z = import_dl(m, 64);
      assert(z.data() == p && *p == 42 && z.steps[0] == 16 && z.steps[1] == 2);
      try {
        z.slice(1, 4, 2, 1);
        return 1;
      } catch (const Error &) {
      }
      try {
        import_dl(export_dl(z), 20);
        return 2;
      } catch (const Error &) {
      }
    }
    assert(lifetime.expired());
  }
  assert(stats.live == 0 && stats.host == 0);
  assert(bytes({8, 3, 640, 640}, dtype("f32")) == 39321600);
  assert(bytes({1 << 24}, dtype("i64")) == 128ull * 1024 * 1024);
  for (auto shape : std::vector<Shape>{
           {}, {-1}, {0}, {(1 << 24) + 1}, {INT64_MAX, INT64_MAX}}) {
    try {
      auto x = Tensor::cpu(shape, dtype("u8"));
      return 3;
    } catch (const Error &) {
    }
  }
  {
    double a[] = {1, 2, 0, 4, INFINITY, INFINITY};
    auto m = Tensor::cpu({3, 2}, dtype("f64"), a);
    auto result = assignment(m, 2);
    int64_t expected[] = {1, 0, -1};
    assert(!std::memcmp(result.data(), expected, sizeof(expected)));
    auto square = Tensor::cpu({128, 96}, dtype("f64"));
    auto matched = assignment(square, 0);
    for (int i = 0; i < 128; i++) {
      int64_t idx;
      std::memcpy(&idx, matched.data() + 8 * i, sizeof(idx));
      assert(idx == (i < 96 ? i : -1));
    }
  }
  limits.pool = 64;
  auto x = Tensor::cpu({64}, dtype("i8"));
  try {
    auto y = Tensor::cpu({1}, dtype("i8"));
    return 4;
  } catch (const Error &) {
  }
  std::cout << "DLPack 10000 round trips, zero copies, lifetime, limits OK\n";
}
