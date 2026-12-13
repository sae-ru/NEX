# Exact Metal matrix multiplication

The SDK 2.0 development build installs this provider in
`share/nex/tools/owned-metal-matmul`. It runs row-major signed I8×I8→I32
products through `std/device` and the language 0.30 task runtime.

For dimensions of at least 16, a 16×16 threadgroup reuses input tiles.
The kernel pads partial tiles with zeros. Every lane reaches both barriers.
The host requires K ≤ 131071, so an absolute bound of 16384 × K protects
every signed partial sum. The GPU must support 256 threads per group.
For smaller shapes and long inner dimensions the original wide kernel
remains available.

The wide kernel accumulates each dot product using a low unsigned word and a signed high
word. It checks the final signed 32-bit range before publishing a buffer. An
intermediate sum outside I32 may return into range; it must not be rejected
early. An exact sum of 2³² must not become a valid zero. Integer products and
accumulation use no floating approximation or CPU substitute. The existing
262144-element input/output bounds limit all accesses and accumulation ranges.
The largest permitted matrix product has 134217728 multiply-accumulates.

I32 output is explicit little-endian bytes. A full 262144-element output is 1 MiB.
Reading uses a private resource cursor and chunks of at most 262144 bytes so
each FFI call stays within the original copy budget including metadata.
The cursor physically retains its Buffer, which retains its Session; an
admitted read can finish after the original owners close. New reads from a
closed tensor are rejected. Cursor cleanup also runs on errors and cancellation.
Upload retains the documented 1044480-byte transport bound.

The provider's framed protocol is version 3, and its eight signatures are
obtained from the actual selected compiler. They differ from the installed
Add/Affine provider, so prepare a new bundle and preserve its exact manifest.
Use fresh output directories. Run these commands from a writable directory
and set `NEX_SDK` to the SDK installation.

```sh
NEX_SDK=/absolute/path/to/current/nex-sdk
PROVIDER="$NEX_SDK/share/nex/tools/owned-metal-matmul"
export SDKROOT="$(xcrun --sdk macosx --show-sdk-path)"
# Compare both kernels, with 30 randomized pairs on the same data.
xcrun clang++ -std=c++20 -O2 -fobjc-arc -framework Metal -framework Foundation \
  "$PROVIDER"/benchmark.mm -o metal-bench
./metal-bench "$PROVIDER"/worker.mm > metal-times.json
python3 -B "$PROVIDER"/prepare.py --sdk "$NEX_SDK" \
  --output /absolute/new/matmul-project --cxx "$(xcrun --find clang++)"
python3 -B "$PROVIDER"/verify.py --sdk "$NEX_SDK" \
  --project /absolute/new/matmul-project --output /absolute/new/matmul-hardware
python3 -B "$PROVIDER"/faults.py --sdk "$NEX_SDK" \
  --project /absolute/new/matmul-project --output /absolute/new/matmul-replies
python3 -B "$PROVIDER"/logs.py --sdk "$NEX_SDK" \
  --project /absolute/new/matmul-project --output /absolute/new/matmul-logs
```

Source-only `prepare.py --check-sdk` does not initialize a driver. Actual
hardware verification covers signed values, CPU agreement within the CPU work
limit, both I32 endpoints, overflow/recovery, both prefix-overflow directions,
maximum outputs/work, resource parent lifetime, cancellation and deadlines.
Larger GPU cases use exact known integer results because the independent source
CPU backend has its own 1048576-operation work limit. Malformed replies and
large private diagnostics have separate physical cleanup checks. Test scripts
record results; source presence alone establishes no hardware acceptance.
