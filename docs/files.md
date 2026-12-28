# Text and binary files

The public025 candidate supports whole-file reads/writes and owned streams in
explicit server task/fs functions, including ordinary HTTP handlers. Scope/join
operations additionally need throw or a lexical source-error handler. Ordinary
fs-only functions retain the synchronous contract below. See task-file-reads.md,
task-file-streams.md and server.md for their separate execution and grant rules.
Browser filesystem remains unsupported.

## Publishing binary data from a task

On language 0.30, import `std/fs.nex` and declare both `task` and `fs`.

```nex
module snapshots;
import "std/fs.nex" as fs;

server fn save(data: bytes) -> result<i64> !{task, fs} {
  discard: fs::publish("result.bin", data)?;
  let info = fs::stat("result.bin")?;
  return ok(info.size);
}
```

Use `--files-root /absolute/directory --files-write 1` for a writable HTTP
server. The binary API does not inherit a CLI grant. Each request retains
the selected root. Calls to `stat`, `list_dir`, `walk`, `glob`, `mkdir`,
`temp_file`, `rename`, `remove_file` and `remove_dir` run synchronously at a
task checkpoint. A scan visits at most 4096 entries and descends at most
32 levels. Ordinary helper functions still require both effects in a task.

`publish` accepts up to 8 MiB per call and returns `LIMIT` above it.
The I/O worker owns a snapshot, writes a temporary sibling in chunks of
up to 64 KiB, handles short writes, flushes and atomically replaces the
destination. The snapshot counts against the 8 MiB task I/O budget. Its
lease holds a separately bounded relative path of at most 4096 bytes.
Concurrent successful publications leave one complete version. Cancellation
before rename removes the staged file and preserves the old version. Once
rename completes, cancellation cannot undo the change. For larger data or
exclusive publication, use `temp_file`, write with a stream, flush, close,
then `rename` to an unused name. The caller owns cleanup of explicit temporary
files. Normal reads and writes retain their 1 MiB limit per call.

## Direct file windows

SDK 2.1 provides `std/mapped.nex` for synchronous native server functions.
The call uses the same anchored file scope as normal reads.

```nex
import "std/mapped.nex" as mapped;
server fn header(path: str) -> result<bytes> !{fs} {
  return mapped::region(path, 29, 512);
}
```

Offsets need no page alignment. A window retains its mapping until the last
byte slice is released. Negative ranges and reads beyond EOF give `E_BOUNDS`.
At EOF a zero-length request succeeds. The limit is 1 MiB per call (`LIMIT`).
Read larger files in separate windows.

For repeated access to one region, bind the returned bytes to a local
`let` outside the loop. Native release builds can borrow the byte address
and length for indexed reads, including reads through a slice. Each access
still checks the index against that view's length. The runtime retains the
directory grant during a top-level open. Nested paths still traverse every
component. A fresh call to `mapped::region` always opens and verifies the
file again. In a standalone release, an immediately unwrapped literal-path
window used only for indexed reads can have one owner in the call frame.
On Windows the owner keeps the share reservation until the view is unmapped.
Passing the bytes to another function, returning them or taking a slice
keeps shared ownership.

On Linux a standalone application can retain one released local mapping
(up to 1 MiB) until replacement or application exit. Reuse requires a
freshly opened, verified regular file on a read-only ext4, XFS or tmpfs
mount with matching device, inode, offset and length. The live mapping
pins the previous inode. Other filesystems, request handlers and escaping
values do not use this cache.
[Reproduce the two access patterns](nex-2.0.md#mixed-cpu).

On macOS and Linux a nonempty window requires an immutable file or a read-only
filesystem. A writable source can be truncated while its pages are in use and
returns `E_MAP_MUTABLE`. A read-only file descriptor alone is insufficient.
The Windows implementation requests a read-only sharing mode and retains
the file and view. Use `file_read_bytes` to obtain a snapshot of a mutable
file. The explicit mapping operation never falls back to copying.

## Whole-file and stream access

Whole-text intrinsics were introduced in language 0.12, binary intrinsics in
0.13 and owned streaming files in 0.14. This guide describes their current
capability contract; older introduction versions do not select current syntax.

```nex
module example;
server fn main() -> unit !{fs, io} {
  assert(is_ok(file_write_text("message.txt", "Я🧠\u0000text")));
  print(unwrap(file_read_text("message.txt")));
}
```

`file_read_text(str) -> result<str>` and
`file_write_text(str, str) -> result<bool>` require a server function and the
distinct `fs` effect. `io` alone grants neither operation. Server functions can
be standalone native entries as well as HTTP handlers. For a standalone program:

```sh
NEX_FILES_ROOT=/existing/directory NEX_FILES_WRITE=1 nex run main.nex
```

The root is an explicit absolute host directory capability. Without it, operations return
`CAPABILITY`. Writes additionally require exactly `NEX_FILES_WRITE=1`; other
values retain read-only access. A successfully opened root is pinned for the
evaluation/native session, even if its pathname is subsequently replaced.
Interpreter evaluation owns its scope; native normal/fatal runtime exit cleans
the default session. No descriptor becomes a NEX value.

Paths below the root must be valid UTF-8, nonempty and relative, with at most
4096 bytes and 128 components. Absolute paths, NUL, empty components, `.`/`..`,
trailing separators and symlink traversal are rejected. The host-selected root
may itself use a trusted platform alias. Only regular files are accepted;
FIFO/device/directory inputs are rejected. Text is strict UTF-8 and preserves
embedded NUL/BOM without normalization. Both input and output have a 1 MiB byte
limit, including files that grow during a read. OS filename/component limits
still apply.

Missing files/parents return `NOT_FOUND`; invalid paths/file kinds return
`VALIDATION`, invalid text returns `E_UTF8`, permission errors return
`PERMISSION`, oversized text returns `LIMIT`, and other I/O failures return
`E_FILE`. Messages omit host paths. Failure results do not trap unless unwrapped.

Writes create a private 0600 temporary file in the already-open parent, write
bounded chunks, sync the file and atomically replace the destination. Parent
directories must already exist. A cancellation/trap before publication closes
and removes the temporary and preserves the previous file. NEX writers publish
whole replacements; concurrent writes may replace one another. This is not a
filesystem transaction or a power-loss durability guarantee: the parent directory
is not synced. Host filesystem operations can block despite cooperative polling.
Other software's in-place changes are not immutable read snapshots.

Native synchronous HTTP handlers do not inherit the CLI environment capability.
The public025 ordinary server accepts an explicit `--files-root` directory grant
and optional `--files-write 0|1` (read-only by default), pinned before startup and
installed as a separate `nexrt::FileScope` for each request. It also supplies that
scope to task handlers. The retained task host environment bridge and trusted
C++ hosts may explicitly configure their own grant. File mutations do not join
SQLite rollback. See [server.md](server.md) for launch and acceptance boundaries.

The interpreter and native runtime use the same adapter. Native builds link it
only for reachable file operations and do not require SQLite/OpenSSL for file
access. Client/shared code cannot invoke these server intrinsics or declare `fs`.
Unreachable server definitions stay absent from TypeScript/browser output.
Pure debugger expressions and scalar proofs cannot perform filesystem effects.

Older-language archives need explicit `nex migrate`, retaining their sources,
history and logical function IDs. New builtin names may conflict with old user
definitions; a rejected migration leaves HEAD unchanged. Repair an exported
source bundle explicitly and migrate that candidate without replacing the
original archive. Keep matching SDKs for old receipts/debug frames (including
SDK 0.29 for language 0.11) and review new task/proof pins without weakening
acceptance intent. The original text-file extension retained its function/9,
program/10, structure/4 and enum/3 shapes; current language 0.16 canonical formats
are specified in [language.md](language.md). Migration creates a new revision
without retagging the historical one.

Language 0.14 adds server-only owned `file` values and bounded streaming through
the [resource API](resources.md). Streaming writes can be partial and do not
provide whole-file replacement atomicity. Concrete source foreign calls are a
separate experimental [FFI](ffi-design.md) facility; generic foreign resources,
source async/await, a stock HTTP file-grant policy and additional platforms remain
pending. Current filesystem support is macOS/Linux; the Windows target rejects
these calls. The underlying adapter design and direct native probes are recorded
in [files-design.md](files-design.md).

In the SDK 2.1 POSIX runtime, synchronous byte reads of at least 64 KiB
can go directly into anonymous mapped pages. A successful read makes the
pages read-only. Slices keep those pages alive without copying. The input
file can then close, change or be truncated without invalidating any
published bytes. For large streams use `file_seek` and bounded `file_read`
windows. The existing file grant and per-read limits still apply.
Small reads, failed mapping allocations, growing whole-file inputs and
Windows can use ordinary owned buffers. Async task leases retain their
existing transport. No live file mapping is exposed to source programs.

Language 0.13 also exposes `file_read_bytes(str)->result<bytes>` and
`file_write_bytes(str,bytes)->result<bool>`. They require server/fs and share all
capability, path, size, publication and cancellation rules above. Binary payloads
accept arbitrary octets; only text operations validate UTF-8. The binary writer
retains its immutable owner across host polling. JSON encoding is separate and
can exceed its own 1 MiB limit even when a raw file fits. See [bytes.md](bytes.md).
Explicitly migrate 0.12 archives and repair new intrinsic/nominal name conflicts,
keeping old SQL and SDKs; source `bytes` support does not expose a descriptor or
grant HTTP file access.

See [scoped filesystem operations](stdlib-application.md#scoped-filesystem-operations) for directory creation, exclusive rename, deletion and temporary files.
