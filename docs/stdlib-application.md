# CLI, files, dependencies and SQL

Examples use project language 0.30. Query the installed SDK with
`nex describe --field standard_library.modules --json`. The
[NEXDoc reference](stdlib-api.md) lists checked signatures.

## Command-line tools

Use `std/cli.nex` in a native `server` entry with `!{io}`. `args()` returns
UTF-8 arguments after the binary name. Declare long switches or value flags
with `cli::Flag("--format", cli::Mode::Value())` and pass them to
`cli::parse(args, flags)`. Value flags accept `--format json` and
`--format=json`. Repeated flags remain in input order. `--` ends flag
parsing and preserves subsequent positional arguments. For example:

```sh
nex run main.nex -- input.csv --format json
./nex-tool input.csv --format=json
cat input.csv | ./nex-tool --format json
```

`read_stdin(maximum)` returns one chunk of at most 1 MiB, with empty bytes
marking end of input. A short read is normal. `write_stdout(bytes)` and
`write_stderr(bytes)` write at most 1 MiB per call, handling partial writes
and preserving arbitrary octets. Use `decode_utf8` explicitly for text. These
functions use the standalone application's standard streams and can block.

## Scoped filesystem operations

Import `std/fs.nex` with `!{fs}`. A standalone program selects its root
through `NEX_FILES_ROOT` and requests mutation with `NEX_FILES_WRITE=1`.
An embedded or HTTP application uses its existing FileScope grant.

- `mkdir(path)` creates one directory whose parents already exist.
- `rename(source, destination)` moves a file or directory within the
  scope in one operation. An existing destination returns `E_FILE_EXISTS`.
- `remove_file(path)` removes an ordinary file. `remove_dir(path)` removes
  one empty directory. Missing final entries return `false`. A nonempty
  directory returns `E_DIRECTORY_NOT_EMPTY`.
- `temp_file(directory)` exclusively reserves a private empty file and
  returns its root-relative path. Use `"."` for the scope root. The caller
  deletes the file or publishes it with `rename`.

All operations use the same scope-relative paths as reads and writes.
Direct calls from server functions with `!{task, fs}` also support these
metadata operations, `stat`, `list_dir`, `walk` and `glob`. Use
[`publish(path, data)`](files.md#publishing-binary-data-from-a-task)
for atomic binary replacement through 8 MiB or the
[stream API](task-file-streams.md) for larger data.

## Linux peripherals

The SDK includes an optional [Linux device provider](linux-devices.md) for
serial ports, udev discovery, USB/HID and granted D-Bus method calls.
Prepare the provider using the installed SDK and the application's device policy.

## Install and reproduce source dependencies

SDK 2.1 also supports [native packages and generated clients](native-packages.md) through the same exact-version registry.

A source registry is a local or mounted directory arranged as
`REGISTRY/NAME/VERSION/`. Each release has at least one `.nex` file and a
`nex-package.json` manifest:

```json
{
  "schema": "nex.package/1",
  "name": "billing",
  "version": "2.1.0",
  "dependencies": {"currency": "1.3.2"}
}
```

Run these commands from the project directory. `--directory` can select
a different project explicitly.

```sh
nex dep add billing@2.1.0 --registry /path/to/registry
nex dep verify --json
nex lock --json
```

Add `import "billing/invoices.nex" as invoices;` before running `nex lock`
to capture the reachable source files. `nex dep add` installs exact
transitive versions, copies each source tree into `vendor/` under a
SHA-256 name and publishes its paths and digests together in `nex.json`.
Conflicting exact versions fail before the manifest changes.

Commit `nex.json`, `nex.lock.json`, project sources and the referenced
`vendor/` directories for offline builds. If the repository distributes
only the manifests, use `nex dep restore --registry /path/to/registry`
before building. Restore requires matching digests. Use `nex dep verify`
to check the whole vendored tree and `nex check` to check imported files
against the compiler's source lock.

A static HTTPS registry can serve the same exact-version packages. Export a
package from a reviewed source directory with `python3 tools/nex_registry.py
billing@2.1.0 --source path/to/billing --output registry`. Publish the resulting
`billing/2.1.0.json` at the registry root over HTTPS. A repeat export with the
same bytes succeeds, and an existing version with different bytes is rejected.

```sh
nex dep add billing@2.1.0 --registry https://packages.example.com/nex
nex dep restore --registry https://packages.example.com/nex
nex dep verify --json
```

The JSON release carries the manifest, source files and their package digest.
A local registry also accepts the same `REGISTRY/NAME/VERSION.json` layout.
Both formats produce the same package pins and vendored bytes. See the
[S3, Valkey and JetStream package guide](dependency-clients.md).
Restore fetches only missing pinned releases. With a complete `vendor/`, restore
and verify run offline. The registry root can be scoped to an organization; the
package names used in source imports remain unchanged. Use `nex find TASK --registry DIR` to search locally. For a registry with `index.json`, use `nex find TASK --registry https://HOST/registry`. Discovery checks the selected releases and their pinned dependencies. Version ranges remain unsupported.

The public registry root is `https://sae-ru.github.io/NEX/registry`.

```sh
nex dep add workboard_pg@0.1.0 --registry https://sae-ru.github.io/NEX/registry
nex dep add workboard_jobs@0.1.0 --registry https://sae-ru.github.io/NEX/registry
```

The repository's `registry/` directory contains the releases. CI regenerates both Workboard
packages from source, compares them with the checked-in releases and exports
the static tree. For published trees, set `--registry` to the HTTPS directory
containing `workboard_pg/` and `workboard_jobs/`.
[Workboard setup](../examples/workboard/README.md#optional-postgresql-storage)

For a repository dedicated to this registry, select GitHub Actions as its
Pages source and run the `NEX source package registry` workflow on `main`
with the `publish` input. The release files are served below `/registry/`.
The Pages deployment artifact contains only the registry. To keep an existing
project site, serve the exported `nex-registry` directory through its existing
deployment. [GitHub Pages workflows](https://docs.github.com/en/pages/getting-started-with-github-pages/using-custom-workflows-with-github-pages)

## SQLite and PostgreSQL

`std/sql.nex` uses the native `db` effect. The host configures a
dedicated database for the process.

| Driver | Configuration | Parameters |
| --- | --- | --- |
| SQLite | `NEX_SQLITE_DATABASE` points to the application database file | `?` |
| PostgreSQL | `NEX_POSTGRES_DSN` is the operator's DSN. Install compatible `libpq` on the runtime host | `$1`, `$2`, … |

The host can set `NEX_LIBPQ_PATH` to an absolute path to a specific compatible
libpq build.

Source supplies SQL and a separate list of `sql::Value` values.
The enum covers NULL, booleans, signed i64, finite f64, UTF-8 and bytes.
SQLite represents boolean parameters as 0/1. PostgreSQL infers textual
parameter types from the statement, with an explicit binary mapping for
`bytea`. Specify a SQL cast when the server cannot infer a type.
PostgreSQL NUMERIC, dates and other unmapped result types are returned as
text so the application can choose the corresponding decimal or date type.

```nex
module invoices;
import "std/sql.nex" as sql;

struct Invoice { name: str; cents: i64; }

fn invoice(row: list<sql::Column>) -> result<Invoice> {
  let name: str = sql::text(row, "name")?;
  let cents: i64 = sql::integer(row, "cents")?;
  return ok(Invoice(name, cents));
}

server fn find(name: str) -> result<list<Invoice>> !{db} {
  let rows: list<list<sql::Column>> =
    sql::sqlite_query("SELECT name, cents FROM invoices WHERE name = ?", [sql::Value::Text(name)])?;
  return sql::decode_rows(rows, invoice);
}
```

For a PostgreSQL write that produces rows, call `sql::postgres_returning(tx, statement, params, timeout_ms)`
inside an explicit PostgreSQL transaction. Supply one parameterized INSERT,
UPDATE or DELETE with RETURNING, without a trailing semicolon. ON CONFLICT
is supported. This uses a data-modifying CTE on the same pooled connection.
Commit or roll back explicitly. Reconcile an `E_SQL_COMMIT_UNKNOWN` by the
application key before retrying. UUID, JSONB and timestamptz use text,
bytea uses Blob and bigint uses Integer. Use explicit casts for text parameters.

Each ordinary query executes one read-only statement. Execute calls accept
one statement without returned rows and report its affected row count.
Rows are bounded to 4096, with additional limits on column count and
payload. Use pagination for larger results. Use SQL aliases to match the
column names expected by a typed decoder.

`sqlite_migrate` and `postgres_migrate` take a positive increasing
version and a list of individual statements. The schema changes and
migration ledger commit in one transaction. Reapplying the identical
version returns `false`. Different SQL for that version is an error.
Keep migrations in version control and call them with an operator account
that has the necessary DDL rights.

The SQLite file for general SQL must be separate from `NEX_DATABASE`,
which backs the principal-scoped key/value API. Application SQL uses
the rights of the configured database connection. Pass values as
parameters and make authorization decisions in the application.

### Pool and transactions

PostgreSQL connects through a process-wide pool. Set `NEX_POSTGRES_POOL_SIZE`
to 1–64 connections before the first call. The default is eight. The pool
pins the configured DSN for the life of the process. A transaction or an
open cursor takes one slot. Standalone asynchronous operations return
`E_SQL_BUSY` when the pool is full, leaving the I/O workers available to
finish transactions and close cursors. Synchronous calls can wait within
their deadline. A successful lease returns to the pool after the connection
is idle and `DISCARD ALL` succeeds. An aborted or uncertain session is closed.

Use `begin`, `tx_execute`, `tx_query` and `commit` or `rollback` to keep
several statements on one connection. A transaction sees its own writes.
A statement that fails during execution aborts the transaction. Validation
errors before execution leave it open. An unfinished transaction is
rolled back when its owner is released. Each transaction or cursor admits
one active operation at a time. An overlapping operation returns
`E_SQL_BUSY`. SQLite starts a write transaction with `BEGIN IMMEDIATE`.

```nex
server fn book_order(id: i64) -> result<bool> !{task,db} {
  let tx: sql::Transaction = sql::begin(sql::Database::PostgreSQL(), 2000)?;
  let updated: i64 = sql::tx_execute(tx,
    "UPDATE inventory SET available = available - 1 WHERE id = $1 AND available > 0",
    [sql::Value::Integer(id)], 2000)?;
  if updated != 1 {
    let rolled_back: bool = sql::rollback(tx, 2000)?;
    return err("OUT_OF_STOCK", "inventory did not have an available item");
  }
  let inserted: i64 = sql::tx_execute(tx, "INSERT INTO shipments(item_id) VALUES($1)",
    [sql::Value::Integer(id)], 2000)?;
  return sql::commit(tx, 2000);
}
```

SQLite uses positional `?` placeholders in the same API. PostgreSQL
transaction writes use ordinary DDL or DML statements. The SDK owns
transaction control. If the connection ends during a PostgreSQL commit,
`E_SQL_COMMIT_UNKNOWN` means the database may already have committed.
Before retrying a write, consult application state or an idempotency key.
[PostgreSQL session reset](https://www.postgresql.org/docs/16/sql-discard.html) · [libpq row streaming](https://www.postgresql.org/docs/16/libpq-single-row-mode.html)

### Cursors, writes and migrations

`open_cursor` retains one read-only query and one connection.
`cursor_next(cursor, maximum, timeout_ms)` advances the live query by
up to 128 rows per call. A batch uses at most one MiB of encoded output.
An empty list marks end of stream and releases the connection. The cursor
holds one snapshot across batches. Release an incomplete stream with
`close_cursor`. The structured task scope also releases it. A failure
during iteration can follow rows already delivered to the application.

```nex
server fn count_pending() -> result<i64> !{task,db} {
  let cursor: sql::Cursor = sql::open_cursor(sql::Database::SQLite(),
    "SELECT id FROM shipments WHERE sent = ? ORDER BY id",
    [sql::Value::Boolean(false)], 2000)?;
  var total: i64 = 0;
  var done: bool = false;
  while !done {
    let rows: list<list<sql::Column>> = sql::cursor_next(cursor, 64, 2000)?;
    total = total + len(rows);
    done = len(rows) == 0;
  }
  let closed: bool = sql::close_cursor(cursor, 2000)?;
  return ok(total);
}
```

`sqlite_execute_async`, `postgres_execute_async`, `sqlite_migrate_async`
and `postgres_migrate_async` use the same task I/O pool as queries.
Deadlines include queued work. Cancellation requests interrupt active
operations at driver checkpoints and retire their physical work.
A cancellation that overlaps a commit can arrive after the database
has committed.

### PostgreSQL LISTEN and NOTIFY

Run `nex find "postgresql listen notify"` for a self-contained test or
[run the two-listener example](../examples/postgres-notifications/main.nex)
with `nex run examples/postgres-notifications/main.nex --profile release`.
Set `NEX_POSTGRES_DSN` to a test database with session affinity and install
libpq. Each listener owns a dedicated connection outside the SQL query pool.
Allow for these additional connections when sizing the database. Transaction
pooling cannot preserve a LISTEN session.

```nex
import "std/sql.nex" as sql;

server fn send_and_receive() -> str !{task, db} {
  let sub = unwrap(sql::postgres_listen("demo_events", 2000));
  let tx = unwrap(sql::begin(sql::Database::PostgreSQL(), 2000));
  assert(unwrap(sql::postgres_notify(tx, "demo_events", "hello", 2000)));
  assert(unwrap(sql::commit(tx, 2000)));
  let event = unwrap(sql::notification_next(sub, 2000));
  assert(unwrap(sql::close_listener(sub, 2000)));
  return event.payload;
}
```

The subscription is active when `postgres_listen` succeeds. Channel names are
case-sensitive and must match `[A-Za-z_][A-Za-z_0-9]{0,62}`. The payload
must be shorter than 8,000 UTF-8 bytes and contain no NUL. PostgreSQL delivers
notifications on commit and discards them on rollback. Each `Notification`
has `channel`, `payload` and the sender's backend `pid`. Do not send credentials.

All four calls return a result and accept deadlines of 1–30,000 ms.
Handle `E_SQL_TIMEOUT` from `notification_next` by waiting again on the
same listener. One wait is allowed per listener (`E_SQL_BUSY`). Waiting
yields the worker between bounded socket polls and respects task cancellation.
Use `close_listener` for early release or let the owning scope close it.
After `E_SQL_CONNECT`, open a fresh listener and reconcile durable data.
[PostgreSQL notifications](https://www.postgresql.org/docs/16/sql-notify.html)
do not replay messages lost during a disconnect.

### PostgreSQL notification service

Build a standalone native worker with task and SQL support. Set
`NEX_POSTGRES_DSN` as above, then run the [example](../examples/postgres-service/main.nex).

```sh
nex build examples/postgres-service/main.nex --profile release -o ./worker
./worker --nex-pg-listen orders --nex-pg-listen refunds --nex-task-timeout-ms 1500
```

One dedicated connection listens on up to 32 distinct channels. The service
waits outside the task deadline. It calls main serially in a fresh bounded
task per notification. `cli::args()` contains channel, payload and decimal
sender PID in that order. The handler keeps the usual cancellation and
cleanup rules. A failed handler stops the worker. SIGINT or SIGTERM
interrupts idle waiting and the worker closes the listener on shutdown.

Watch stderr for `NEX_PG_READY <count>` and `NEX_PG_DISCONNECTED <code>`.
The host reconnects and subscribes again after connection loss. Notifications
missed during downtime are lost. Keep a durable cursor or outbox and reconcile
from the database after reconnect. The [integration test](../tests/postgres_service.py)
takes the executable path and a disposable database in `NEX_PG_TEST_DSN`.
Set `NEX_SERVICE_IDLE_SECONDS=3610` to check an hour of idle operation.

## Structured I/O

`std/async_io.nex` gives file and HTTP readers the same
`Chunk { data, done }` shape. An HTTP final chunk can carry data.
`write_file` retries partial file writes. HTTP retains the existing
operator-configured stream provider and its deadline. File operations
inherit the structured task deadline configured with
`--task-timeout-ms`. Use `task_cancel(future)` to cancel a child task and
close resources when finished.

`async_io::query` selects SQLite or PostgreSQL and runs a parameterized
read-only query on the bounded physical I/O pool. It takes a per-call
deadline in 1–30,000 ms and also observes the parent task's cancellation.
The scheduler can run other work while the query is pending. Query
results are bounded materialized rows, and `row_at` provides an
`Option<T>` view for iteration. Use the cursor API above to consume
a larger result incrementally. Filesystem operations already completed
stay in effect after cancellation.

## Optional values, mutable buffers and numbers

- `std/option.nex` exports `Option<T>` with `None()` and `Some(value)`,
  plus `map`, `and_then`, `value_or` and `to_result`.
- `std/buffer.nex` uses the 0.30 `state` effect. One execution context
  owns each zero-initialized mutable buffer. Indexed reads and writes
  are constant time with contiguous storage. An individual buffer is
  limited to 16 MiB and one context to 64 MiB of live mutable buffers.
  `freeze` publishes immutable `bytes` and invalidates every mutable
  alias, while `close` releases storage. Native freezing transfers
  storage. TypeScript copies to its immutable byte representation.
- `std/float_math.nex` provides `sqrt`, `log`, `sin`, `cos`, `exp`
  and binary32 rounding. Results must be finite. Transcendental rounding
  can vary in the last bits between host implementations.
- `std/float32.nex` exposes an `F32` wrapper that rounds the result of
  each operation to binary32. `std/integers.nex` provides checked
  8-, 16- and 32-bit ranges with arithmetic, plus full-range `U64`
  parsing, formatting, addition and subtraction. Existing `i64` and
  `f64` remain the primitive numeric types and ABI.
