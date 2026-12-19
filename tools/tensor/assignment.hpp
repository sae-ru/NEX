#pragma once
#include "tensor.hpp"
#include <cmath>
namespace nx {
// Minimum-cost maximum-cardinality rectangular assignment. Extra columns
// represent unmatched rows, with a penalty larger than any admissible total.
inline Tensor assignment(const Tensor &costs, double limit) {
  host_dense(costs);
  need(costs.shape.size() == 2 && name(costs.type) == "f64" &&
           std::isfinite(limit),
       "E_TENSOR_TYPE", "expected an f64 matrix and a finite cost limit");
  const auto rows = costs.shape[0], cols = costs.shape[1];
  need(rows <= 1024 && cols <= 1024, "E_TENSOR_LIMIT",
       "assignment accepts up to 1024 rows and columns");
  auto read = [&](int64_t r, int64_t c) {
    double v;
    std::memcpy(&v, costs.data() + 8 * (r * cols + c), sizeof(v));
    return v;
  };
  double scale = 1.0;
  for (int64_t r = 0; r < rows; r++)
    for (int64_t c = 0; c < cols; c++) {
      double value = read(r, c);
      if (std::isfinite(value) && value <= limit)
        scale = std::max(scale, std::abs(value));
    }
  const int64_t m = cols + rows;
  auto weight = [&](int64_t i, int64_t j) {
    double penalty = 2 * double(rows) + 1;
    if (j > cols)
      return penalty;
    auto v = read(i - 1, j - 1);
    return std::isfinite(v) && v <= limit ? v / scale : 2 * penalty;
  };
  Shape match(m + 1), previous(m + 1);
  std::vector<double> u(rows + 1), v(m + 1), best(m + 1);
  std::vector<bool> seen(m + 1);
  for (int64_t i = 1; i <= rows; ++i) {
    match[0] = i;
    std::fill(seen.begin(), seen.end(), false);
    std::fill(best.begin(), best.end(),
              std::numeric_limits<double>::infinity());
    int64_t j = 0;
    do {
      seen[j] = true;
      int64_t r = match[j], next = 0;
      double delta = std::numeric_limits<double>::infinity();
      for (int64_t k = 1; k <= m; k++)
        if (!seen[k]) {
          const double w = weight(r, k) - u[r] - v[k];
          if (w < best[k]) {
            best[k] = w;
            previous[k] = j;
          }
          if (best[k] < delta) {
            delta = best[k];
            next = k;
          }
        }
      for (int64_t k = 0; k <= m; k++) {
        if (seen[k]) {
          u[match[k]] += delta;
          v[k] -= delta;
        } else
          best[k] -= delta;
      }
      j = next;
    } while (match[j] != 0);
    do {
      auto k = previous[j];
      match[j] = match[k];
      j = k;
    } while (j);
  }
  Shape result(rows, -1);
  for (int64_t j = 1; j <= cols; ++j)
    if (match[j])
      result[match[j] - 1] = j - 1;
  return Tensor::cpu({rows}, dtype("i64"), result.data());
}
} // namespace nx
