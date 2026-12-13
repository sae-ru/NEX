#pragma once
#include <array>
#include <cstdint>
#include <string_view>

namespace nexrt::dense {
// The frontend alone resolves these names inside the checked SDK module.
// b=bytes, f=f64, i=i64, v=list<f64>, l=list<i64>, t=list<str>. Results are fallible.
struct Signature {
  std::string_view name, operands;
  char result;
};
enum class Op : int64_t {
  pack_f32,
  pack_i32,
  pack_i8,
  pack_u8,
  f32_at,
  i32_at,
  i8_at,
  u8_at,
  dot_f32,
  affine_f32,
  matmul_f32,
  matmul_i8,
  top_k_f32,
  nms_f32,
  sorted_i64,
  unique_i64,
  window_max_i64,
  sum_i64,
  prefix_i64,
  histogram_i64,
  find_bytes,
  affine_sum_f32,
  order_i64,
  partial_order_i64,
  nth_i64,
  order_f64,
  partial_order_f64,
  nth_f64,
  order_str,
  partial_order_str,
  nth_str
};
inline constexpr std::array signatures{
  Signature{"dense_pack_f32", "v", 'b'},
  Signature{"dense_pack_i32", "l", 'b'},
  Signature{"dense_pack_i8", "l", 'b'},
  Signature{"dense_pack_u8", "l", 'b'},
  Signature{"dense_f32_at", "bi", 'f'},
  Signature{"dense_i32_at", "bi", 'i'},
  Signature{"dense_i8_at", "bi", 'i'},
  Signature{"dense_u8_at", "bi", 'i'},
  Signature{"dense_dot_f32", "bb", 'f'},
  Signature{"dense_affine_f32", "bff", 'b'},
  Signature{"dense_matmul_f32", "bbiii", 'b'},
  Signature{"dense_matmul_i8", "bbiii", 'b'},
  Signature{"dense_top_k_f32", "bi", 'l'},
  Signature{"dense_nms_f32", "bf", 'l'},
  Signature{"dense_sorted_i64", "l", 'l'},
  Signature{"dense_unique_i64", "l", 'l'},
  Signature{"dense_window_max_i64", "li", 'l'},
  Signature{"dense_sum_i64", "l", 'i'},
  Signature{"dense_prefix_i64", "l", 'l'},
  Signature{"dense_histogram_i64", "l", 'l'},
  Signature{"dense_find_bytes", "bbi", 'i'},
  Signature{"dense_affine_sum_f32", "bff", 'f'},
  Signature{"dense_order_i64", "l", 'l'},
  Signature{"dense_partial_order_i64", "li", 'l'},
  Signature{"dense_nth_i64", "li", 'i'},
  Signature{"dense_order_f64", "v", 'l'},
  Signature{"dense_partial_order_f64", "vi", 'l'},
  Signature{"dense_nth_f64", "vi", 'i'},
  Signature{"dense_order_str", "t", 'l'},
  Signature{"dense_partial_order_str", "ti", 'l'},
  Signature{"dense_nth_str", "ti", 'i'}
};
} // namespace nexrt::dense
