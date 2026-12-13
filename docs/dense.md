# Dense arrays and release builds in SDK 2.0

These APIs use source language 0.30. The 1.4 SDK does not include this module.
Search with `nex find "matrix multiplication"` or inspect the [API](stdlib-api.md#stddense).
The [example](../examples/dense.nex) runs with `nex test examples/dense.nex`.

```nex
module demo;
import "std/dense.nex" as d;

test fn scores() -> unit {
  let input = unwrap(d::pack_f32([1.0, 2.0, 3.0, 4.0]));
  let matrix = unwrap(d::matmul_f32(input, input, 2, 2, 2));
  assert(unwrap(d::f32_at(matrix, 3)) == 22.0);
  assert(unwrap(d::top_k_f32(matrix, 2)) == [3, 2]);
}
```

## Storage and ownership

| Type | Bytes per element | Source value on read |
| --- | ---: | --- |
| `d::F32` | 4 | finite IEEE binary32 widened to `f64` |
| `d::I32` | 4 | signed `i64` |
| `d::I8` | 1 | signed `i64` |
| `d::U8` | 1 | nonnegative `i64` |

Each type is a separate NEX record containing immutable little-endian `data: bytes`.
The element count is fixed at construction and checked at runtime. These
accessors expose wide scalars. For fields with a compile-time length, see
[`Array<T,N>`, `i32`, `u8` and `f32`](language.md#fixed-widths-and-arrays-in-the-20-development-sdk).
A release build can cache a packed read view for an immutable numeric array,
including an array passed as a parameter. The aggregate can retain its original
storage as well. Use dense bytes when a specific byte stride is required.

A simple addition loop over a fixed i32 array can use SIMD in a release
build, including when the program declares `state` or executes in an HTTP handler. Packing records the interval of starting values for which all partial
sums fit. An unsafe seed or an invalid starting index uses the scalar loop
with its original bounds and overflow checks. [Benchmark and commands](nex-2.0.md#скалярные-типы-массивы-и-коллекции).

- `pack_f32(values)` converts a list once. Integer packers reject out-of-range
  elements with `E_RANGE`. Floating packers reject non-finite results with `E_FLOAT_RANGE`.
- `view_f32(data, count)` requires exactly `4 * count` bytes. A wrong length
  returns `E_SHAPE`. It does not scan the payload. Each operation checks the
  floating elements it actually reads. Use a view when data already comes from a model.
- `slice_f32(values, start, count)` borrows an immutable range. Indices use
  elements, including for 32-bit types. Invalid ranges and indices yield `E_BOUNDS`.
  A native slice keeps the original allocation alive. FFI transport can still copy.
- `f32_at(values, index)` reads one element. All four operations also have
  `i32`, `i8` and `u8` variants. The nominal types prevent accidental mixing.

## Numerical contracts

- `dot_f32` uses a binary64 accumulator in increasing input order.
  `affine_f32` computes `x * scale + bias`, rounding the operands, product
  and sum separately to binary32. With a cancellation callback, the
  native loop checks groups of up to 4096 results. Without one it can
  process the whole span in one pass. No output is published until all
  lanes pass. Reusing a previous result requires exclusive ownership of
  the record and bytes, with no retained slice of the backing allocation.
- `matmul_f32(a, b, m, k, n)` takes row-major M×K and K×N arrays. It accumulates
  in binary64 and rounds each output once. `matmul_i8` uses a signed 64-bit
  accumulator and reports `E_COMPUTE_OVERFLOW` for results outside signed 32 bits.
  Dimensions must be positive. Both CPU kernels limit work to 67,108,864
  multiply-accumulates per call. Exceeding that budget returns `E_LIMIT`.
- `top_k_f32(scores, k)` returns zero-based indices ordered by decreasing
  score, with lower indices first on ties. The native path partitions before
  sorting the selected prefix. A count outside 0 through the input size returns
  `E_RANGE`. Use it only when the application permits discarding other candidates.
- `nms_f32(rows, threshold)` reads consecutive groups of five floats in the order
  left, top, right, bottom, score. It returns the original row indices,
  suppressing overlaps at or above the threshold. The maximum is 16,384 rows.
  For arbitrary user IDs or binary64 scores use [`std/nms.nex`](stdlib.md#non-maximum-suppression-sdk-20-development).
- `sorted_i64`, `unique_i64`, `histogram_i64`, `window_max_i64`,
  `sum_i64` and `prefix_i64` operate on ordinary integer lists. Distinct
  keys appear in first-seen order. Histograms flatten alternating key/count
  pairs. Windows must be positive and only complete windows produce output.
  Both sums return `E_OVERFLOW` at the first overflowing prefix.

The native temporary hash tables use a per-call memory arena. A monotonic
queue handles sliding maxima. The inputs stay valid even if a call fails.
TypeScript uses its own implementations. The interpreter and native runtime
share the CPU kernels, so independent expected values matter for testing.

## Owned storage

Import [`std/storage.nex`](stdlib-api.md#stdstorage) in a language 0.30
project. Mutable operations require `!{state}`. The
[complete example](../examples/storage.nex) checks the second row and sums
all the entries. Run `nex test examples/storage.nex` or ask
`nex find "grow array"` for a shorter starting point.

```nex
module demo;
import "std/storage.nex" as s;
import "std/dense.nex" as d;

test fn build() -> unit !{state} {
  let values = unwrap(s::vector_f32(32));
  assert(unwrap(s::push_f32(values, 1.5)) == 0);
  assert(unwrap(s::push_f32(values, 2.5)) == 1);
  let data = unwrap(s::freeze_f32(values));
  assert(unwrap(d::affine_sum_f32(data, 2.0, 1.0)) == 10.0);
  assert(error_code(s::push_f32(values, 0.0)) == "E_BUFFER_CLOSED");
}
```

| Operation | Behavior |
| --- | --- |
| `vector_f32`, `vector_i32`, `vector_i8`, `vector_u8` | Start empty. The argument reserves element slots. A push returns its zero-based index. An invalid value leaves the length unchanged. |
| `reserve<T>`, `capacity<T>`, `length<T>`, `clear<T>` | Specify the element tag, for example `s::reserve<d::F32>(values, 128)`. Clearing keeps capacity. |
| `rows4_f32`, `emplace4`, `component` | Reserve whole rows. Check four binary32 values before writing one 16-byte row. Index the row and column separately. |
| `freeze_f32`, `freeze_i32`, `freeze_i8`, `freeze_u8`, `freeze_rows4` | Publish the initialized prefix. The native runtime moves the allocation. Browser code may copy to isolate mutable memory. |
| `int_map`, `map_set`, `map_has`, `map_get`, `map_erase` | Keys and values are signed 64-bit integers. Set returns true for insertion, false for replacement. Lookup misses return `E_NOT_FOUND`. |
| `deque`, `push_front`, `push_back`, `pop_front`, `pop_back` | Ring of signed 64-bit values. Reading an empty queue returns `E_EMPTY`. Growth retains logical order. |
| `arena`, `arena_alloc`, `arena_put`, `arena_get`, `arena_reset`, `arena_freeze` | Offset-based byte allocation. Power-of-two offset alignment through 4096, zeroed padding, no host pointers. Reset invalidates offsets and reuses space. |

Aliases refer to the same owner. Close and freeze end its lifetime for every
alias. Reset does not. Avoid retaining offsets across an arena reset, as a
later allocation can use the same offset. The native integer table uses open
addressing with separate slot states. All signed keys, including the extreme
values, are valid. Map reset and deque reset retain capacity.

A standalone release can open and borrow a private store once for a local
binding created with `unwrap`. It omits intermediate success wrappers and
reports the original error at the unwrap site if opening fails. Aliases,
closing, freezing and passing the handle out of the function keep the normal
ownership checks. For a private deque the generated code reads and writes
ring slots directly, including when the
initial capacity is not a power of two. Growth, empty reads and other
exceptional operations use the same checked runtime as ordinary accesses.
Mutable storage uses the same 16 MiB per-object and 64 MiB per-execution
logical quotas as mutable byte buffers. A map slot is charged 64 bytes.
Quotas exclude allocator overhead, immutable results and transient growth.
Always check for `E_BUFFER_LIMIT` on allocation or growth.
Use immutable values when sending results between CPU workers.

## Mutable collections

Import `"std/mutable.nex"` for records, enums and other values, including
references and nested arrays, in a function declaring `!{state}`.
Use the [example](../examples/mutable.nex) with `nex test examples/mutable.nex`.

- `vector<T>()` provides zero-based indexed access and both ends of a deque.
  Push and pop use a growing ring buffer. Empty pops return `E_EMPTY`.
  Invalid `at` and `put` positions return `E_BOUNDS` without changing the buffer.
  `snapshot` copies the current logical sequence. `clear` removes all elements.
- `table<K,V>(hash, equal)` accepts pure functions. Equal keys must have equal
  hashes. A hash identifies a bucket and the equality function distinguishes
  colliding keys. `map_put` replaces an existing value, `map_get` reports
  `E_NOT_FOUND` for missing keys and `map_remove` ignores absent keys.
  The order in `entries` can change when a bucket is deleted.
- Aliases share changes within the owning invocation. A snapshot copies the
  container structure and keeps any referenced cells shared. Slots participate
  in managed heap limits and cycle collection. Construct handles with the
  module functions. The backing fields are implementation details.
- In standalone native release builds the compiler can store scalars and
  records with up to 16 scalar fields directly in a local ring or hash table.
  This requires a non-escaping binding, known SDK implementations and, for
  tables, an integer identity hash and matching equality. A one-field key
  record can supply that integer. An immediate `unwrap` or `is_ok` can avoid
  allocating a result object. For eligible rings the emitted loop accesses
  slots directly. Each record still counts against the heap quota. The
  table checks the first bucket inline for lookups, updates and removals.
  An erased slot keeps a tombstone so probing continues to displaced keys.
  New insertions and collisions use the runtime. Missing keys and invalid
  indices still report the same errors. Heap node and edge quotas include
  the packed payload.
- Shared handles, snapshots, custom equality, colliding user-defined hashes
  and reference-valued elements keep the general implementation. For a
  specified byte layout use the specialized storage module. For direct
  read-only file windows see [mapped files](files.md#direct-file-windows).

### Bounded local collections

For a standalone entry the compiler tracks the number of pushes, pops and
inserts over simple counted loops. It can also handle a loop which drains
one item on every pass. It checks the lowest and highest occupancy across
all passes before generating a fixed ring. An empty read that cannot be
ruled out keeps the checked runtime path.

A private helper with one integer argument can use the same optimization
when a loop-free entry calls it with a small finite set of sizes. Each
possible size is checked separately. Changing the set of sizes changes the
native object key of the helper. A dynamic argument with no proven bound
keeps the normal implementation. The compiler includes other stateful calls
in its resource estimate and falls back when it cannot establish headroom.

The maximum combined stack allowance is 8,192 words (64 KiB) per function.
A larger bounded table can use up to 32,768 words in an allocation owned by
the current function. The table counts every possible insertion, including
replacements, and leaves at least a quarter of its buckets unused. Erased
keys leave tombstones. Returned values, aliases and snapshots still use
the existing managed representation.

## Views, ordering and reductions

* `Array2<T>`, `Array3<T>`, `Array4<T>` are fixed-field records. They can be
  nested in an existing record. Use `rows4_f32` for a guaranteed 16-byte stride.
* `span<T>(source, start, count)` retains a list and its element range.
  `span_at<T>` reads relative to the checked range. The view can outlive
  a local binding. It can also keep a large backing allocation alive.
* `text_view`, `text_find`, `text_slice` and `text_value` work in UTF-8 byte
  offsets. A slice crossing a scalar boundary returns `E_UTF8`.
  The native view pins the source string. Only materialize the selected text
  when needed. Ordinary NEX string indexing still counts Unicode scalars.
* For `i64`, `f64` and `str` keys, `order_*`, `partial_order_*` and `nth_*`
  return original indices in ascending key order, with ties resolved by
  input index. A rank starts at zero. A prefix size can be zero through
  the key count. Use the indices with an arbitrary payload list. Strings
  use Unicode scalar order. The browser can sort the full index array.
* `transform_reduce<T, U, R>` applies pure callbacks in order without an
  intermediate list. `affine_sum_f32` fuses the checked binary32 transform
  with a left-to-right binary64 sum. The separate `affine_f32` can dispatch
  to AVX2 on supported x86-64 hosts or use four-lane ARM64 instructions.
  Repeated native transforms in a standalone invocation can recycle two
  output blocks of up to 4 MiB each. A published buffer or a retained slice
  prevents reuse of its block. Larger results and additional live outputs
  receive independent storage. Failed transforms never publish partial data.
  HTTP requests and task workers do not share these scratch buffers.

For large binary inputs, the [file API](files.md) supports bounded snapshots
and in-memory slices. See the [worker contract](concurrency-design.md)
for pool lifetime, work stealing, ordering and cancellation.

## Mixed applications

Standalone numerical builds can set the floating-point environment once.
A release application with HTTP, tasks or FFI can instead select individual
pure functions with floating arithmetic. A synchronous call or a task resume
establishes its own environment and restores it on return or unwinding.
Host calls, polling and the public calling convention remain in place.
The fast record-based NMS path requires matching standard module hashes.
Task debugging, profiling, separate libraries and custom provider linkage
keep their original paths. Check `scoped_numeric_functions`, `native_nms`
and `numeric_application` in the build record alongside `compilation.json`.

In a controlled rounding environment, the backend can omit the result
finiteness check for a binary32 multiply by a literal with magnitude at
most one, division by a literal with magnitude at least one and addition
or subtraction involving a literal with magnitude at most 2^102. The last
bound leaves room for conversion to binary32 below half an ulp at the
largest finite magnitude. Rounding, zero normalization and checks on
unproven operations are unchanged. The compiler keeps multiply and add
separate.

Adding a cell or a `state` effect does not disable checked scalar lowering
or an immutable array view. Integer intervals are checked across the initial
value and the loop back edge before removing any overflow or index test.
For proven additions, subtractions and multiplications the emitter
retains the signed (`i32`) or unsigned (`u8`) no-wrap fact through
MLIR and LLVM. Without a proof, overflow still traps at the original
operation. The reference implementation keeps the original checks.

For a forward unit-step loop with a literal upper limit, a nonnegative
starting index and a single straight-line update such as `s = s + buf[i]`,
a successful byte read adds at most 255. The compiler bounds the sum at
the start of each iteration and checks the range of each addition. It
can then omit proven redundant overflow branches. It still checks reads
and preserves any addition whose overflow cannot be excluded.

A pure numeric task without a call, suspension or handler in its instruction
stream can use its synchronous body at the initial program counter. Resumes
still use continuation dispatch. On workers and in HTTP handlers with a
dedicated computation poll, small counted scalar loops and fixed-array
reductions can reserve up to 4,096 iterations at a time. A shared budget
still charges each iteration and one step for the final false condition.
A summarized reduction can reserve that last step together with its block.
Each block checks cancellation and deadline. Other hosts retain their
64-step callback cadence. Pure HTTP computation can reuse a successful
socket probe for up to 500 µs. Normal host calls and the pre-commit poll
check the connection directly.

When packing an immutable `Array<i32,N>`, the runtime already computes the
sum of positive values and the sum of negative values to bound intermediate
results. If the initial accumulator is in that safe interval, an entire
forward sum can reuse both totals. Partial ranges and seeds outside the
interval keep the original checked paths. Packing still costs O(N). The
timings below start after input construction. Request-scoped views above
16,384 elements use ordinary reads to bound preparation work.

A standalone release can keep monotonic ticks in scalar values when their
only use is an immediate unwrap of `time::elapsed`. Both clock reads stay at
the source locations, and invalid ordering still reports `E_CLOCK_ORDER`.

[Reproduce the mixed application comparisons](nex-2.0.md#mixed-cpu).

To exercise a real model session and both NMS representations, set `SDK` and
`ORT` to the installed SDK and ONNX Runtime library. The following command
creates a new project and checks 31 calls with alternating expected IDs.
It times the model call, the typed view and dense NMS. Verification of the
second NMS representation occurs outside the timed region.

```sh
python3 -B "$SDK/share/nex/tools/models/verify_dense_pipeline.py" \
  --sdk "$SDK" --runtime "$ORT" --backend onnx-cpu --output ./dense-check
```

The CPU path never silently switches devices. On macOS the separate
[Metal provider](device.md) offers device-resident signed byte matrix products.
Select CUDA explicitly through the [CUDA code generator](gpu-codegen.md)
or the [ONNX session adapter](models.md). The dense operations above remain
CPU operations when used after a GPU inference call.

## Optimizing a release for a particular machine

The default remains portable `-O2`. Host Clang executable builds on macOS
and Linux accept optional environment settings. They are included in the
native unit, runtime and final binary cache keys. Unsupported configurations
fail with a diagnostic. These options do not apply to cross builds or library
archives.

| Variable | Values and effect |
| --- | --- |
| `NEX_NATIVE_OPT` | `2` or `3` for the Clang optimization level |
| `NEX_NATIVE_CPU` | `native` specializes for this build machine. The binary may require CPU features absent on another host |
| `NEX_NATIVE_LTO` | `thin` or `full` for link-time optimization |
| `NEX_NATIVE_PGO` | `generate` for instrumented training or an absolute path to a merged profile |

Run from a NEX project directory. Choose representative training inputs and
the `llvm-profdata` that matches Clang. On macOS use `xcrun llvm-profdata`
if needed. The profile content is pinned by SHA-256 in `native_tuning`.

```sh
(
  export NEX_NATIVE_OPT=3 NEX_NATIVE_LTO=thin
  NEX_NATIVE_PGO=generate nex build --profile release -o train
  LLVM_PROFILE_FILE="$PWD/training.profraw" ./train
  llvm-profdata merge -o training.profdata training.profraw
  NEX_NATIVE_PGO="$PWD/training.profdata" nex build --profile release -o app
)
```

Use the same compiler, source and optimization options for training and use.
Measure the resulting application with typical inputs before deploying.
[Reproducible CPU benchmarks](nex-2.0.md)
