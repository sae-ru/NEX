# SDK 2.7 standard library

The development SDK uses NEX language 0.30. Existing projects keep their syntax
and language version. See the [generated API](stdlib-api.md) for the exact
signatures and [runnable cases](../examples/sdk27.nex) for complete calls.

```sh
nex find top_k_by --limit 1
nex doc --kind stdlib --symbol std::matrix
nex test examples/sdk27.nex --profile release --json
nex test examples/sdk27.nex --target web --json
```

## Start with a padded matrix

This example sums six data elements while skipping the last word in each row.
The two logical rows share the same backing bytes. The shape and strides count
elements. The width counts bytes.

```nex
module example;
import "std/dense.nex" as d;
import "std/matrix.nex" as m;

fn main() -> unit !{io} {
  let data = unwrap(d::pack_i32([1, 2, 3, 99, 4, 5, 6, 99])).data;
  let rows = unwrap(m::view(data, 4, 0, [2, 3], [4, 1]));
  print(unwrap(m::sum_i32(rows)));
}
```

The result is 21. Use `narrow` and `transpose` to change the projection.
`offset`, `i32_at` and `f32_at` accept arbitrary rank and nonnegative strides,
including a broadcast stride of zero. The specialized sum requires a two-dimensional
view with consecutive columns and nonoverlapping rows. Invalid bounds return a
typed error. General views operate on CPU bytes.

## Choose an operation

| Need | Module and behavior |
| --- | --- |
| Windows and pipelines | `std/ranges.nex` creates lazy chunks or sliding windows. `select` and `fold` combine stride, predicate, projection and limit in source order. `zip` stops at the shorter input and `zip_exact` rejects unequal lengths. |
| Ranking records | `std/algorithm.nex` takes a strict ordering callback for `top_k_by` and `nth_by`. Equal keys retain input order. These operations use scratch indices and declare `state`. The three search helpers require an ascending input under the supplied comparison. |
| Bulk numeric columns | `std/packed.nex` works on little-endian i32 or f32 bytes. Its ranking functions return indices in descending value order. Batch lower bounds return packed i32 indices. `sum_above_i32` stops after the requested number of matches. |
| Binary protocols | `std/binary.nex` handles 1, 2, 4 and 8-byte words. Use order 0 for little-endian and 1 for big-endian. A full 64-bit pattern uses a signed i64 carrier. `read` returns the next immutable reader. `needed` reports missing bytes. Negative rotate distances rotate right. |
| Conversion | `std/numeric.nex` reads strict ASCII decimal f64 and radix 2–36 i64 with `parse_radix_i64`. Output uses spaces for padding, widths 0–256, and 0–17 fractional digits for fixed decimal f64. `std/decimal.nex` retains the text-based `parse_i64`. For bulk signed i32, use `packed::parse_lines_i32` and `packed::format_lines_i32` with LF records and an optional final input LF. |
| Math | `std/numeric.nex` adds `atan2`, `hypot`, `log1p`, `expm1`, `log2`, `floor`, `ceil`, `trunc` and ties-to-even rounding. Nonfinite results fail. `packed::log1p_sum_f32` accumulates into f64 in order. |
| Temporary memory | `std/arena.nex` creates a byte-budgeted pool with i32 and f32 slices. All operations carry `state`. Reset reuses capacity, zeroes subsequent allocations and invalidates existing views with `E_STALE`. Close releases storage. Native i32 sums can reuse a known aggregate after fill or element updates. Raw writes invalidate it. |
| Recovery and attribution | `std/recovery.nex` provides lazy fallback for results and options, error mapping and context that preserves the original code. [Memory diagnostics](memcheck.md) include bounded synchronous call chains for sampled live allocations. |

The reference interpreter and native programs share the numeric kernels.
A separate TypeScript implementation runs in browser targets. Selected kernels
use NEON on ARM and runtime dispatch to AVX2 or POPCNT on x86-64. CPU fallback
paths and request cancellation remain available. These modules do not switch
execution to a GPU or NPU.

## Reproduce the comparison

```sh
python3 -B tests/sdk27.py build/nex
python3 -B tools/bench_sdk27.py --nex build/nex --cxx clang++ --trials 31 --output comparison.json
```

The [harness](../tools/bench_sdk27.py) generates two standalone test programs.
It times ten bulk workloads on identical deterministic values, checks their
outputs and retains every measured pair after two warmups. It reports the
median of NEX time divided by C++ time, per-call times and a bootstrap interval.
A median at or below 1.05 meets the point target. A separate `confirmed` field
requires the entire interval to be within the limit. Build, input preparation
and process startup are outside the timers. Windows uses the release toolchain's
O2 level for both, Linux and macOS use O3. For the Windows toolchain pass the
matching compiler and `--sysroot`.

These numbers describe the bulk operations and arena workload. Arbitrary record
callbacks, diagnostics and device performance require their own measurements.
See [mobile projects](mobile.md) for project generation and native actions.
