# Stream a child process

`std/process.nex` provides `start`, bounded binary `read` and `write`, `read_output`
for both output streams, `close_input`, `wait`, `stop`, and `close`. Streaming is available on macOS and Linux. The
existing `run` operation collects output on macOS, Linux and Windows.

## Prepare the provider

The operator maps application tool IDs to absolute executable paths. For
example, save the following as `tools.json` and use the actual path to `cat`
on the host.

```json
{"schema":"nex.process-tools/1","tools":{"COPY":"/bin/cat"}}
```

```sh
python3 "$NEX_SDK/share/nex/tools/process_provider/prepare.py" \
  --compiler "$NEX_SDK/bin/nex" --resources "$NEX_SDK/share/nex" \
  --policy tools.json --output process-app
cd process-app
```

The output contains a checked NEX binding, a pinned bundle and an operator
catalogue. Write the application in the same project and set `entry` in
`nex.json` to its source file. Use `nex run --foreign foreign.json` for local
execution, or `--nex-foreign foreign.json` on the built CLI executable.
A server executable uses its own `--foreign foreign.json` option.

```nex
import "std/process.nex" as process;
import "./process_bindings.nex" as binding;

server fn copy_short_input() -> result<i64> !{task,ffi} {
  let supervisor: process::Supervisor = binding::supervisor();
  let job: process::Child = process::start(supervisor, "COPY", [])?;
  let data: bytes = utf8_bytes("sample");
  var offset: i64 = 0;
  while offset < len(data) {
    offset = offset + process::write(supervisor, job, slice(data, offset, len(data) - offset), 1000)?;
  }
  let ended: bool = process::close_input(supervisor, job, 1000)?;
  var total: i64 = 0;
  var done: bool = false;
  while !done {
    let chunk: bytes = process::read(supervisor, job, false, 4096, 1000)?;
    total = total + len(chunk);
    done = len(chunk) == 0;
  }
  let status: i64 = process::wait(supervisor, job, 1000)?;
  process::close(job);
  if status != 0 { return err("E_CHILD", "child did not exit successfully"); }
  return ok(total);
}
```

A read returns up to 65,536 bytes and may return a short chunk. An empty
chunk marks EOF on the selected stream. A write accepts 1 to 65,536 bytes
and reports the accepted count. For sustained bidirectional traffic, run
one writer task and one reader task. The reader calls `read_output` until
`done` and uses `stderr_stream` to route each chunk. That keeps both output
streams drained on one I/O worker and leaves the other worker available for
stdin. Call `wait` after the writer and reader finish. The OS buffers
provide backpressure.

Per-operation timeouts accept 1 to 60,000 milliseconds. Task cancellation
interrupts pending I/O at the provider's polling checkpoints. `stop`
terminates the process group and waits for the leader. Its return follows
the POSIX convention of 128 plus the terminating signal. At task-scope
retirement, any unclosed child is stopped and reaped. A timeout on a read
or wait still leaves the child available to its owner.

The provider starts literal argument arrays with an empty environment.
Grant programs whose argument interface you intend the caller to use.
