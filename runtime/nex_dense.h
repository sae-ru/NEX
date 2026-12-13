#pragma once
#include "nex_dense_ops.h"
#include "nex_value.h"
#include <functional>

namespace nexrt::dense {
Value execute(Op op, const Value &a, const Value &b, int64_t x, int64_t y, int64_t z,
              const std::function<void()> &poll);
}
