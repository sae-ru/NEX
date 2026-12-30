# Memory checks since SDK 2.6

Use `nex memcheck` on trusted programs. It runs the selected code. Stress mode
repeats any writes and other side effects. Use a disposable database and
credentials for tests. The public stable 2.5 toolchain predates this command.

## Sampled allocation stacks in SDK 2.7

When a native profile runs under `nex memcheck`, each allocation site can
include `example_stack`. At most 4,096 live allocations retain the last 16
synchronous NEX frames apiece. The output shows one surviving example per site.
Use its content hashes, source locations and available node IDs with the
report revision. A released allocation drops its sample. An empty sample
does not establish the absence of leaks. Normal profiling has sampling off.
These frames do not reconstruct asynchronous parent tasks or driver stacks.

## From a source function to the graph

From the project directory, run the following commands against a native entry.

```sh
nex memcheck src/main.nex --stress --iterations 5 --json -o memory.json
nex profile src/main.nex --events 0 -o full.json --json
nex memcheck --report full.json --json
```

The first command repeats the program in fresh processes and stops at the first
failed run. Each run must use the same revision and build key. Use
`--revision HASH` to reproduce a retained graph, `--entry NAME` to select a
function, and `--foreign HOST.json` for an explicit provider. Omit the source
path to use the project entry. The second command creates a full native profile.
Keep this report private because it can include program output. The third
command reads the full profile offline. A session summary has too few sites.

The versioned JSON result uses `nex.memcheck/1`. The last run reports allocation
counts, live shallow bytes and outstanding objects per allocation site in
`sites`. A checked source profile supplies a revision, build key, function,
content hash, source file, starting line and graph node ID where available.
Inspect a function in the saved revision with
`nex context src/main.nex --revision HASH --kind brief --symbol MODULE::FUNCTION --json`.
The site identifies the allocating function. Ownership may have escaped in a
different caller or worker. Allocations outside a recorded frame and older
profiles may lack a site. They remain visible under `unattributed`.

Only managed handles and Data objects are counted here. Dynamic backing storage,
foreign heaps, operating system resources and driver internals have separate
lifetimes. See [profiling](profiling.md) for pool semantics and limits.

## Executables and running servers

```sh
nex build src/main.nex --standalone -o hello --json > build.json
nex memcheck --binary ./hello --receipt build.json --json
nex memcheck --pid 1234 --stress --iterations 12 --interval-ms 500 --json
```

On Windows use the executable name with its .exe suffix. The optional build
receipt is checked against the actual SHA-256 before running. Pass arguments
after `--`. Use `--timeout SECONDS` for the program deadline. A profile build
can also supply embedded revision and site information. Ordinary SDK 2.6
executables expose final managed counts only when invoked with
`NEX_MEMCHECK=1`. On macOS the command additionally runs system leaks.
Older uninstrumented executables without available counters or a native checker
produce an incomplete result. Rebuild them with `--profile profile` for details.

PID mode samples resident memory without terminating the target. Linux and
Windows provide RSS or working set observations. macOS adds leaks snapshots
when access is available. A rising baseline can also come from a pool or cache.
Compare after warmup and repeat equal work inside one process.
An `observed` result never qualifies an SDK.

For the [server example](../examples/server-workload/README.md), prepare the
authorization file and environment variable as described there, then run

```sh
nex memcheck --component api --workload workload.json --json -- \
  --auth /tmp/nex-workload-auth.json --database /tmp/nex-workload.sqlite --workers 4
```

Use the [workload phases](server-workload.md) to run repeated requests in one
server. With `--stress` the full workload is repeated on each new server.

## Device resources

```sh
nex memcheck --gpu --stress --iterations 10 --json
nex memcheck --gpu --npu --stress --iterations 10 --json
```

Without an application, device mode runs a bounded, isolated hardware check.
Metal, CUDA and OpenCL fill a buffer on the GPU and verify readback.
On CIX the bundled multiplication fixture uses the native Zhouyi ONNX provider
with CPU fallback disabled and checks the open AIPU device and output values.
On Rockchip, set `NEX_RKNN_INCLUDE` to the absolute directory of the installed
RKNN SDK headers. The matrix test checks integer products and explicit releases
of three buffers and a context. Alternatively pass `--device-model FILE.rknn`
to exercise allocation and synchronization with a compatible local model.
The ARM probes require the vendor runtime and a C++17 compiler for the native
fixtures. Device releases count completed cycles. A successful return from a
driver cannot establish what it retains internally.

With an application path or `--binary`, device flags instead require an actual
[tensor provider](tensor.md) built with SDK 2.6. A missing device workload or
missing provider telemetry fails the check. Tensor storage, live device bytes,
pool cache and failed releases are reported separately. Other FFI providers
need their own instrumentation.

## Release acceptance

The installed SDK acceptance suite runs the mandatory `memcheck` phase for
2.6 and later. It replays a retained revision after a source change, checks a
native executable, verifies a controlled retained-site report and rejects
inconsistent identities. CTest also exercises an actual outstanding allocation
and cross-thread free. A nonzero count, missing required evidence, or dropped
allocation records block acceptance. An intentionally limited timeline is fine.

For `tools/sdk_release.py`, pass `--device-report FILE` once for each hardware
report. Collect Metal on macOS, CUDA on Windows and combined OpenCL plus NPU on
each of CIX and RK3588. Each report needs five or more completed cycles, the
candidate version and matching probe sources. CPU-only CI does not substitute
for these release checks. The release records the reports and their digest.

The CLI exits with 0 for a successful check or observation, 1 for an observed
leak, and 2 for incomplete measurements or option errors. Consult `scope` and
`status` before using a result. File output requires a new path.
