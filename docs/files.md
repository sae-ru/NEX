# Text and binary files

The public025 candidate supports whole-file reads/writes and owned streams in
explicit server task/fs functions, including ordinary HTTP handlers. Scope/join
operations additionally need throw or a lexical source-error handler. Ordinary
fs-only functions retain the synchronous contract below. See task-file-reads.md,
task-file-streams.md and server.md for their separate execution and grant rules.
Browser filesystem remains unsupported.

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
