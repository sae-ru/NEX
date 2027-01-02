# Private source exception HTTP experiment

The dedicated0.25-prototype emitter and trusted HTTP host are documented in
[source-exception-http.md](source-exception-http.md). They retain separate private
entry points. The public025 candidate now supports ordinary sequential/task source exceptions;
private experiment records retain their separate identities. Retained024 tools
keep their original contracts.

# NEX native server and runtime capabilities

The [SDK 2.9 command handler](sdk29.md#the-server-decides-which-changes-to-accept)
combines principal-scoped storage, version checks, typed commands and retry receipts.
The native server can authenticate [OIDC sessions with Keycloak](sdk29.md#oidc-and-keycloak)
using `--oidc /absolute/path/to/oidc.json`. This profile handles sign-in,
signed ID tokens, automatic renewal, roles and logout in the server process.
Use the default memory store for one process or configure
[shared PostgreSQL sessions](sdk29.md#multiple-server-instances) behind a load balancer.
Only a verified login creates a session. Guests and unfinished sign-ins
occupy no rows in either store.
The OIDC profile requires the
default same-origin API routes. Proxy identity and bearer login for those
routes are disabled while it is active.

Toolchain0.264 adds sequential [source030 reference request contexts](reference-http.md)
through explicit C++ build APIs; toolchain0.265 also selects030 from ordinary
project metadata. Reference-bearing task handlers and portable SDK/platform
acceptance remain pending.

Toolchain0.134.4 adds native language0.24 task HTTP handlers in debug/release.
For example, a `server fn handle(Request)->Response !{task,fs}` can schedule
structured CPU work and use whole-file/owned stream operations. The generated
server bridge calls the checked task descriptor rather than a synchronous
function or a standalone process entry. Requests keep the original HTTP
principal, step budget, deadline and disconnect/shutdown cancellation. Their
joined task executor drains admitted work and retires owned resources before
the ordinary HTTP response validation/transaction boundary.

Compile-time `--task-steps`, `--task-timeout-ms` and `--task-workers` embed
immutable ceilings. Launch-time `--nex-task-steps`, `--nex-task-timeout-ms` and
`--nex-task-workers` may only lower them; malformed, duplicate, unknown or
excessive values fail before startup. Existing HTTP `--budget` and
`--timeout-ms` are capped by those effective task limits. HTTP `--workers`
still sizes the request thread pool, separately from each joined task executor.
Ambient `NEX_TASK_*` variables do not select these limits.

In the public025 candidate, grant HTTP handlers file access explicitly with
`--files-root /absolute/existing/directory`. The server pins that directory before
workers start and creates a separate lexical FileScope inside each authenticated
request. It supplies the same capability to synchronous handlers and joined task
execution. Access is read-only by default; add `--files-write 1` to grant writes
or `--files-write 0` to require read-only access explicitly. A write option needs
one root option; duplicate/malformed options and non-directory roots fail before
listening. Images without a filesystem adapter reject a root grant.

For example, launch a matching file-enabled server image with:

```sh
./app --auth /private/auth.json --database /private/data.sqlite \
  --files-root /private/app-data --files-write 0
```

The explicit capability takes precedence over ambient `NEX_FILES_ROOT` and
`NEX_FILES_WRITE`. Effects alone grant no OS root. Without these flags,
synchronous HTTP handlers do not inherit CLI environment authority; the retained
task host's explicitly configured environment bridge remains available for its
original callers. Missing/read-only grants return Result errors at attempted IO,
including after a source exception. File writes do not share SQLite rollback.

The Mac development regression executes four debug/release sync/task images,
36 exception/read/read-only requests and eight explicit write-grant requests.
It also rejects24 invalid startup configurations. This establishes the tested
candidate scope, not installed SDK or cross-platform acceptance.
File effects cannot acquire socket/database authority. The existing HTTP
transport and SQLite transaction wrapper remain blocking; async network/DB,
streaming network responses, task-provider image linking into servers, task
HTTP profiling and logical task debugging remain pending. Profile/task-debug
builds fail explicitly rather than emitting an unverified server path. Retained
pre0.24 task HTTP builds remain rejected and require explicit migration.

The `task_http_server` integration test runs actual HTTP requests in both
profiles, including source-absent execution, two authenticated users, Unicode
and NUL bodies, concurrent requests, task file/stream IO, grant denial and path
containment, traps, budgets, deadlines and disconnect cleanup. Matching full
regression, installed SDK and platform delivery are separate acceptance gates.

Source language 0.4 adds recoverable results, typed JSON, environment access and a SQLite capability. Since toolchain 0.5.0, a checked handler can compile to a native HTTP/HTTPS server. Toolchain 0.6.0 connects browser applications through explicit request commands. The server uses cpp-httplib 0.61.0, OpenSSL 3 and SQLite; the executable does not need NEX, LLVM, a model or Node to run. Those native runtime libraries must be present on its host. See `STATUS.md` for the exact verified environment and tests.


For subscriptions, background jobs and a browser behind Apache, see
[Native real-time web applications](web-realtime.md).

## Build and launch

For a single executable use `nex build examples/server/main.nex --target server --standalone -o dist/backend` with an empty `dist` directory. [Static libraries and deployment inputs](standalone.md)

```sh
./build/nex token --user alice --auth /private/tmp/nex-auth.json --json
./build/nex build examples/server/main.nex --target server --profile release --json
```

The token command appends a SHA256 token hash and principal to a `nex.auth/1` file and returns a newly generated random bearer token once. The file contains hashes rather than raw tokens and is written atomically with owner read/write permissions. Keep the returned token for the HTTP client. Multiple tokens/users may be provisioned; removing an entry and restarting the server revokes it. Authentication configuration is loaded at startup.

Launch the executable path reported by build:

```sh
SERVER --auth /private/tmp/nex-auth.json --database /private/tmp/nex-tasks.sqlite --port 8080
```

The default bind address is `127.0.0.1`; `--host` changes it and `--port 0` allocates a port. Add `--cert CERTIFICATE.pem --key PRIVATE_KEY.pem` for HTTPS. Add `--static DIST_DIRECTORY` to serve a built browser client and an extensionless SPA route fallback. Point it at browser build assets; database, authentication file and TLS files must be outside that root. Static file paths stay within the configured root, including symlink resolution. Static/health routes are public; application `/api/` routes require a valid bearer token. CORS, cookie sessions and account registration are not implemented by this adapter.

`nex run FILE --target server -- --auth ... --database ...` builds and launches the server directly. Server run is long-lived and has no captured `--json` mode; `build --json` is available. SIGINT/SIGTERM stops acceptance, cooperatively cancels handlers and joins workers before checking managed-value cleanup. No deployment is performed.

For a client request, send `Authorization: Bearer TOKEN`. `/health` reports basic liveness. The included API example supports GET/POST/PUT/DELETE at `/api/tasks` and reports injected identity at `/api/me`. It validates request models with `decode_json<T>` and keeps committed tasks across restarts, partitioned by authenticated user. IDs use JSON strings, for example `{"id":"1"}`. `examples/fullstack/client.nex` and `server.nex` now share models and connect via the browser command contract in `docs/web.md`; `examples/web` remains the local-memory UI example.

## Handler contract

For streaming uploads and file responses, choose the opt-in
[native file handler](http-file-handlers.md). Its request and response
types live in `std/http_files.nex`.

The selected entry defaults to `handle` and must have this signature:

```nex
import "std/http.nex" as http;
server fn handle(request: http::Request) -> http::Response !{db} { /* ... */ }
```

The compiler checks the exact library type layouts:

```nex
pub struct Request {
  method: str;
  path: str;
  query: str;
  body: str;
  user: str;
  request_id: str;
}
pub struct Response { status: i64; body: str; content_type: str; }
```

The host supplies method, decoded path, raw query, valid UTF-8 body, authenticated principal and a generated request identifier. JSON body fields cannot replace the principal capability. `http::json_response(status, encode_json(value))` and `http::text_response(status, text)` construct responses. Body validation and application rules belong in the handler; this adapter does not yet generate RPC dispatch/schema/client stubs automatically. Direct client-to-server calls remain forbidden.

Each request borrows a database capability and executes in a bounded runtime scope. Source cannot access or retain socket/connection pointers. Normal parameters are borrowed, results are owned, and the host releases its argument/result handles. The scope also reclaims all outstanding generated handles if execution traps. Native functions carry unwind tables so a trap can reach this boundary. An error is returned for that request, while other requests continue. This is runtime ownership for these capabilities; general source FFI/resource types remain pending.

The defaults are 8 workers, a queue of 64, a 1 MiB request/response body limit, one million function/loop polls and a 5-second handler deadline. Options are `--workers`, `--queue`, `--budget` and `--timeout-ms` within bounded ranges. HTTP read/write inactivity timeouts are separately five seconds; SQLite busy waits are bounded to one second. The URI limit is 2048 bytes, and regex-routed path length retains the upstream 256-byte limit. Function/loop polling checks deadline/budget and periodically checks disconnect/shutdown, with a forced cancellation check before commit. Cancellation is cooperative; a response lost after a successful commit does not imply rollback. Automatic mutation retries/idempotency are not implemented.

### HTTP/1.1 connection limits

The native HTTP and HTTPS server waits for socket readiness outside the handler
pool. An idle browser can keep its connection open without occupying a worker.
One worker processes one request at a time per connection. The stream and any
read-ahead bytes stay with that connection, including for pipelined requests.
Authentication and request scopes are established again for each request.

| Server option | Default | Range | What it limits |
| --- | ---: | ---: | --- |
| `--max-connections` | 512 | 1–16384 | HTTP sockets, including idle, queued and active sockets |
| `--queue` | 64 | 1–1024 | Ready work waiting for a worker |
| `--workers` | 8 | 1–64 | Concurrent workers, including TLS handshakes and reading active requests |
| `--keep-alive-seconds` | 2 | 0–300 | Idle seconds between requests. Zero closes after the first response |
| `--keep-alive-requests` | 100 | 1–10000 | Maximum requests on one connection |

The host closes excess sockets when either admission limit is reached. The OS
descriptor limit also applies. A new connection has five seconds to start
sending data. Once reading starts, the normal read timeout applies. An
incomplete header or body can still occupy a worker. WebSocket, SSE and
long-poll handoffs use their own limits after transfer.

With `NEX_HTTP_METRICS=1`, authenticated `GET /metrics` includes gauges
`nex_http_connections_open`, `nex_http_connections_idle` (including sockets
waiting for their first bytes), `nex_http_requests_ready` and
`nex_http_workers_active` (including the scrape itself). Cumulative counters
are `nex_http_connections_refused_total`, `nex_http_queue_overflows_total`
and `nex_http_idle_timeouts_total`. The HTTP queue histogram measures time
after readiness, excluding idle time. For an API using `--api-auth handler`,
pass `--metrics-auth FILE` with a separate credential file generated by
`nex token`. This grants access only to the metrics endpoint. Application
credentials and the trace endpoint keep their original policies.

### Binary API and application authentication

Run `nex find "http api headers"` for an echo handler. Choose
`server fn handle(request: http::ApiRequest) -> http::ApiResponse` from
`std/http.nex` for byte bodies and repeated headers. The existing
`Request` and `Response` contract keeps its authentication and body limits.
The binary handler also requires the normal credentials and database unless
the operator explicitly passes `--api-auth handler`.

Build the [PostgreSQL example](../examples/http-api/main.nex) on Linux or macOS.
Set `NEX_POSTGRES_DSN` for a test database and provide libpq. The example
expects a table `demo_sessions(bearer text, cookie text, principal text)`
containing the full test Authorization and Cookie field values and a display
name. Use disposable credentials for this demo. Production applications
should validate against their own session store.

```sh
nex build examples/http-api/main.nex --target server --profile release --json
# Set APP to the executable path reported by the build.
"$APP" --port 8080 --api-prefix /v1 --api-auth handler \
  --api-body-limit 2097152 --workers 4 --queue 8
curl http://127.0.0.1:8080/v1/public
```

With this flag the application controls **every route** under the prefix.
The public endpoint returns `ready`. The example requires a single Authorization
and Cookie field on `/v1/echo`, looks them up with bound SQL parameters and
returns the request bytes only for a matching session. The host supplies an
empty `user` and no principal-scoped key/value storage. Do not combine this
mode with `--auth`, `--database` or `--api-proxy-key`. Keep credentials out of
application logs, errors and responses. The literal prefix defaults to `/api`.

* `http::header_values(request, "Range")` returns every matching value,
  ignoring ASCII case. Incoming header names are lowercase. The runtime
  withholds the proxy key. Check counts before using singleton fields.
* Construct `http::ApiResponse(status, body, content_type, headers)`. Use
  separate `http::Header` entries for repeated Set-Cookie. The host rejects
  control characters, framing overrides such as Content-Length, and conflicts
  with its content type, CORS and trace headers. The list is limited to
  128 fields and 64 KiB.
* For `multipart/form-data`, `ApiRequest.body` contains the complete binary
  envelope after HTTP transfer decoding. Read the boundary from
  `http::header_values(request, "Content-Type")`. Part headers, filenames,
  repeated fields in wire order and arbitrary binary bytes are preserved.
  The request limit includes all delimiters, headers and fields. Missing or
  mismatched boundaries and incomplete forms return 400 before dispatch.
  Exceeding the request limit returns 413. Use the streaming file handler
  when the application needs parsed file parts instead of a buffered envelope.
* The host buffers request and response bytes separately, with a default
  limit of 1 MiB each. Set `--api-body-limit` in bytes up to 64 MiB. Budget
  memory per worker. Use the file handler for streaming. HEAD suppresses
  the body on the wire. Supply empty bytes for 204 and 304. Only these two
  statuses allow an empty media type. For example,
  `http::ApiResponse(204, utf8_bytes(""), "", [http::Header("Cache-Control", "private")])`
  omits Content-Type and preserves Cache-Control. A nonempty media type is
  validated and sent as usual. Handle Range
  in the application and set Content-Range on 206 or 416. The host will
  not slice the response a second time.

### Multiple routes and WebSocket admission

For a binary API server, repeat literal routes on the same command line.
A prefix matches its own segment and descendants (`/v1` never matches
`/v10`). Use `--api-path` for an exact path and `--api-get /` for only
GET and HEAD at the root. Health and metrics stay with the host.

```sh
"$APP" --port 8080 --workers 4 --api-auth handler --api-get / \
  --api-prefix /v1 --api-prefix /files --api-path /status \
  --api-websocket /ws --api-origin https://example.org
```

WebSocket admission requires handler authentication and an exact Origin on
a plain HTTP/1.1 listener on Linux or macOS. Terminate TLS at the reverse
proxy and forward the Upgrade headers. The host rejects duplicate Origin,
Authorization or Cookie fields. For method `WS_UPGRADE`, validate credentials
and return 204 with one `X-NEX-Principal` header (1–256 bytes) to accept.
Other responses deny access. The host keeps the principal out of the handshake.

Subsequent `WS_OPEN`, `WS_TEXT`, `WS_BINARY` and `WS_CLOSE` requests carry
`request.user` and a host-generated `X-NEX-Peer`. Return 204 for silence or
200 with a UTF-8 body or `application/octet-stream` for a binary message.
Messages are limited to 32 KiB. Release peer state on close.
See the [executable handler and client](../tests/http_binary_service.py).
For larger HTTP bodies passed to a task adapter, configure the
[separate FFI budget](task-foreign-prototype.md#binary-task-arguments).

### Push to an authorized WebSocket topic

The [push example](../examples/websocket-push/main.nex) serves HTTP,
WebSocket and a PostgreSQL subscription in the same process. Exact routes
retain the trailing slash. Only `/ws/updates/` matches this upgrade.

Use a disposable database with libpq and `NEX_POSTGRES_DSN` set. Run this SQL
once with a database client. These illustrative bearer values are for local
testing only.

```sql
CREATE TABLE demo_ws_sessions (
  bearer text PRIMARY KEY, principal text NOT NULL, access_role text NOT NULL
);
INSERT INTO demo_ws_sessions VALUES
  ('Bearer reader', 'alice', 'reader'),
  ('Bearer observer', 'bob', 'observer'),
  ('Bearer publisher', 'carol', 'publisher');
```

```sh
nex build examples/websocket-push/main.nex --target server --profile release -o ./updates
./updates --port 8080 --workers 4 --api-auth handler --api-path /publish \
  --api-websocket /ws/updates/ --api-origin https://example.org \
  --api-pg-listen demo_updates
```

Wait for `NEX_PG_READY 1`. Connect two clients to
`ws://127.0.0.1:8080/ws/updates/` with Origin `https://example.org` and
Authorization `Bearer reader` or `Bearer observer`. On `WS_UPGRADE` the
handler chooses a topic from the database role using
`http::websocket_accept(principal, topic)`. Clients cannot select a topic.
Topics are process-wide, including across routes. Use distinct names for
separate tenants. A topic is 1–80 lowercase ASCII letters, digits, dots,
underscores or hyphens. The principal-only handshake remains unsubscribed.

Run `SELECT pg_notify('demo_updates', 'hello')` and commit. The reader gets
one text message, the observer gets none. Alternatively post a message
without sending anything on either WebSocket.

```sh
curl -i -H 'Authorization: Bearer publisher' --data-binary 'hello' http://127.0.0.1:8080/publish
```

* Repeat `--api-pg-listen` for up to 32 distinct channels on a native POSIX
  handler linked with asynchronous SQL. A dedicated listener dispatches each
  event as a fresh bounded `PG_NOTIFY` request with empty path and user,
  payload bytes in `body`, and `X-NEX-Channel` and `X-NEX-Sender` headers.
  Check the method first. Treat the payload as data supplied by database
  writers. A failed event logs its status. After connection loss the listener
  resubscribes without replay. Reconcile durable state separately.
* Return `http::websocket_publish(topic, message)` from an authorized POST or
  notification. This queues UTF-8 text, at most 32 KiB. The HTTP caller gets
  an empty 202 on admission, 413 for oversized messages or 503 for a full
  128-message queue. Admission does not guarantee delivery. A peer whose
  pending output exceeds 96 KiB or stalls for five seconds is disconnected.
  The host reserves response headers `X-NEX-Principal`, `X-NEX-Topic` and
  `X-NEX-Publish` for handler decisions. Never echo client headers into them.

### Cooperative cancellation between requests

The [operations example](../examples/http-operations/main.nex) lets an
authenticated caller stop a search and still receive its original response.
Create a table in a disposable PostgreSQL database with
`CREATE TABLE demo_jobs(owner_id text, job_id text, backend integer)`.
Set `NEX_POSTGRES_DSN` and make libpq available.

```sh
nex build examples/http-operations/main.nex --target server --profile release -o ./jobs
./jobs --port 8080 --workers 4 --api-operations 3 --api-auth handler \
  --api-path /search --api-path /cancel --api-path /cancel-group
```

From a second shell, start a search and stop it while it is running.

```sh
curl -sS -H 'Authorization: Bearer demo-a' -d 42 http://127.0.0.1:8080/search &
sleep 0.2
curl -sS -H 'Authorization: Bearer demo-a' -d 42 http://127.0.0.1:8080/cancel
wait
```

The control request returns `1` and the search returns `cancelled` after
rollback. The demo maps test tokens to two accounts. Replace that lookup
with session verification in production. Derive the same trusted owner in
both handlers. Treat IDs and client headers as untrusted input. The runtime
does not read credentials or write owner, operation or group keys to logs.

* The registry is off by default. Set `--api-operations N` from 1 to
  `workers - 1` (up to 63). This bounds registered requests in one server
  process and leaves room for control work. Other traffic can still occupy
  workers. At queue saturation the HTTP host closes new connections before
  dispatch. Route related requests to the same process.
* The server-only `std/http` functions require `io`.
  `register_operation(owner, key, group)` allows one live registration per
  request and per (owner, key). Each key is an opaque UTF-8 string up to
  256 bytes. Only the group may be empty, disabling grouping. Check for
  `E_HTTP_KEY`, `E_HTTP_DUPLICATE`, `E_HTTP_BUSY` or `E_HTTP_CONTEXT`
  (no registry). Treat failed admission as a reason to stop before starting work.
* From an authorized POST, `cancel_operation(owner, key)` or
  `cancel_group(owner, group)` returns the number of newly marked requests.
  Repeating a mark returns zero. Poll `operation_cancelled()` between bounded
  operations. An in-flight SQL or external call keeps its own deadline.
* Before committing, call `finish_operation()` to atomically remove the
  registration and read the final flag. If cancellation won, roll back.
  If completion won, subsequent cancellation sees no active operation.
  Scope exit also unregisters on errors, deadlines and disconnects. A reused
  key starts unmarked. The flag is independent of automatic deadline and
  disconnect cancellation. For an idempotent retry policy, store outcomes
  separately.

## Storage and transactions

```nex
server fn save(text: str) -> result<bool> !{db} {
  return store_put("document", text);
}
```

Keys are nonempty valid strings of at most 1024 bytes without NUL. Prefixes for `store_keys` may be empty and are matched literally, not as SQL patterns. Values are valid UTF-8 strings up to 1 MiB and may contain embedded NUL. Use typed JSON to store models. `store_get` returns `NOT_FOUND` for an absent key; `store_put` returns success true; `store_remove` returns whether a row existed; keys are ordered by SQLite binary collation and limited to 10,000 results.

All operations use prepared statements and a runtime-injected principal partition. A request cannot choose another user's partition by changing its JSON, a key or an ordinary Request value. The HTTP scope validates its database/principal immediately, but starts its SQL
transaction at the first `store_*` operation. A handler that never accesses the
KV store opens no transaction and takes no SQLite writer lease, including POST
handlers performing file/FFI/CPU work. GET/HEAD/OPTIONS start read transactions
and reject mutation. Other handled methods use `BEGIN IMMEDIATE` from their first
storage operation, so read/modify/write sequences retain a consistent serialized
writer transaction. The first storage operation can return `STORE_BUSY`; the
handler is never replayed automatically. The final commit of an unused scope
succeeds without issuing SQL. The existing three-argument runtime C++ Database
constructor retains eager transaction start for other hosts. A 2xx response commits after the final scope check; other statuses, traps, cancellation and storage mutation failures roll back. Ignoring a failed write cannot commit earlier partial writes. Missing-key reads are ordinary recoverable outcomes. SQLite WAL and per-connection FULL synchronous mode are used; conflicts/timeouts return `STORE_BUSY`, other SQL failures return `E_STORE`, and an already failed transaction returns `TRANSACTION_ABORTED`. The KV table shape and binary principal/key collation are checked; incompatible tables return `E_STORE_SCHEMA`. The host does not replay a handler after a failed/uncertain commit.

Outside an HTTP request, server-realm source may use storage from the interpreter/native CLI by setting a filesystem `NEX_DATABASE` path and optional `NEX_STORAGE_OWNER` (default `local`). In-memory/URI database modes are rejected for this durable capability. Each standalone operation is then individually atomic; a sequence of CLI calls is not one transaction. Missing configuration returns `CAPABILITY`. `read_env(name) !{io}` is also server-only and returns a result. Runtime configuration is not compiled into browser assets. Request budgets are cooperative checks, not a process or memory sandbox for arbitrary hostile native code.

Writer admission has a bounded wait and does not promise a fair queue. Concurrent
callers must handle `STORE_BUSY` rather than assume every attempt commits. Native
conformance accounts for each contending attempt as either a committed mutation
or a busy rejection before source execution, then checks the durable counter
against successful commits. A separately held writer forces the rejection path;
no mutation is retried automatically and the one-second SQLite timeout is unchanged.

## Native runtime archives

### SQL incident traces for native task handlers

Set `NEX_INCIDENT_TRACE=1` on the server. The handler accepts the W3C version 00
`traceparent` or generates a trace ID and returns it as `X-Trace-Id`. If a
structured SQL operation fails, the server writes a `nex.incident/1` JSON line
to stderr with the release build key and revision, request and task IDs,
elapsed time, operation site and up to eight compiled caller sites. The record
includes no SQL parameters, request body or account data. Set `NEX_HTTP_METRICS=1`
to expose an authenticated `/metrics` endpoint with counts by HTTP status class.

Keep the native build report, graph snapshot and release manifest. Export one
incident line into `incident.json`. Use the published manifest from that runtime:

```sh
nex build server.nex --target server --profile release --json > build.json
python3 tools/nex_incident.py record --build-report build.json --output release.json
nex prompt --from-trace incident.json --manifest release.json --json
```

For a packaged server, also give `record` its `application.json` through
`--application`. The recorded SHA-256 then belongs to the installed binary.
The prompt resolves the operation in the archived graph after matching the
release identity. For a standard-library operation it uses the first observed
caller in application sources. It includes a direct test when the graph knows
one. Use a fixture to reproduce the failure and test the patch.

For lookup by Trace ID, set `NEX_TRACE_STORE` to the exported incident
directory. Put each record at `TRACE_ID.json` and its release manifest at
`manifests/BUILD_KEY.json`. Then use `nex prompt --from-trace TRACE_ID --json`.
The lookup reads local files from the configured export.

With `NEX_INCIDENT_TRACE=1`, set `NEX_HTTP_SLOW_MS` to a positive threshold
between 1 and 300000. The server logs a `state: "slow"` record for a completed
authenticated request over that threshold, including successful requests.
With the operator bearer token, request `GET /metrics/trace/TRACE_ID` while a
request is running to export a `state: "active"` record. Use the trace ID from
the incoming `traceparent`, or save the response header after completion.
A duplicate active ID returns 409. An ID that has finished or never entered
the handler returns 404. The lookup uses the server's HTTP workers, so an
operator needs an available worker for the live request.

`timings_us` reports `http.queue`, `http.handler`, `sql.queue`, `sql.pool`
and `sql.execute`. HTTP queue time measures a connection's wait for the
worker and is charged once. Handler wall time includes its SQL waits.
SQL timings sum structured operations, including concurrent ones, and
can exceed handler wall time. A completed record names the largest measured phase. Its handler-only
estimate subtracts summed SQL timings and floors the result at zero.
SQL execution includes preparation of the connection and transaction cleanup. An async SQL operation still returns
`E_SQL_BUSY` when the PostgreSQL pool is full. The associated contention
counter and stage identify that case even when the measured wait is tiny.
`NEX_HTTP_METRICS=1` exposes cumulative Prometheus histogram buckets and
the PostgreSQL pool contention count through `/metrics`.

Export the active or slow record as `TRACE_ID.json` and use the same release
manifest and archived graph as for failed SQL. If the record has a compiled
SQL site, the prompt locates its application caller and related test where
available. A request without a SQL site falls back to the recorded server
entry. These timings cover the standalone native HTTP adapter used by
Workboard PostgreSQL.

`tools/nex_release_server.py` runs the native build, package assembly and an
authenticated HTTP probe after unpacking `application.tar.gz` in a fresh
directory. The Linux server release workflow attaches the archive, build
identity and verification report to its CI run. The report includes the
graph hash. To retain the snapshot and debug map in controlled storage,
run the release helper with `--retain-investigation` and save the separate
`investigation.tar.gz`.

`nex build FILE --library --entry NAME` creates a native static archive containing the selected function's reachable closure and only the runtime components it needs. No C main wrapper is generated. A trusted C++ host can use the matching installed `runtime/nex_host.h`, the symbol reported by `nex context`, and request scopes to contain traps. Heap arguments/results use opaque handle pointers; immutable values may be read by trusted host helpers. Release owned handles or let their request scope reclaim them. This is an internal/version-matched host ABI, not source-level unsafe FFI syntax or a stable ABI promise across versions. Storage consumers additionally link the configured SQLite library. Target selection and target-specific dependencies use `--target TRIPLE` or `--toolchain FILE` from the native build guide; the host embedding the archive must match its architecture/runtime ABI.

Native builds cache runtime component objects by captured source/header contents, compiler/profile/target and relevant native dependencies, checking object integrity. Exact runtime input projections accompany compilation, so edits to live runtime sources do not alter a build already in progress. NEX function compilation remains whole-program for the selected closure; separate NEX compilation is still pending.

Build JSON reports `kind` (`executable`, `static_library` or `http_server`), `metadata` and `notices`. Metadata records selected runtime components and their captured input directory. Native outputs that embed nlohmann/json or cpp-httplib include the full matching MIT license texts in `THIRD_PARTY_NOTICES.txt`; `-o PATH` copies these to `PATH.THIRD_PARTY_NOTICES.txt`. Distribute the companion notices with those outputs. Pure programs omit them. This does not package external SQLite/OpenSSL libraries or their distribution requirements; portable SDK/runtime dependency bundles remain pending.

## Gateway identities on a loopback backend

An API server can use `--api-proxy-key /absolute/path/to/key` behind a
same-host gateway that authenticates users. The file contains 64 lowercase hex
digits generated by `openssl rand -hex 32`. In this mode the server binds to
IPv4 loopback and its `/api/` routes require one `X-NEX-Proxy-Key` and one
`X-NEX-Principal`. The principal is `oidc-` followed by 64 lowercase hex
digits. The gateway sets both headers from its trusted session and key.
The server continues to use `--auth` for its operator metrics endpoint.
[Workboard gateway](../examples/workboard/gateway/README.md)

## Exact cross-origin API configuration

Toolchain0.63 adds optional repeated `--cors-origin ORIGIN` (maximum16 exact
origins). Without it the existing server behavior is unchanged. With it,
allowed API responses carry that exact Origin and `Vary: Origin`, including
401/errors. Approved OPTIONS preflight validates the method and requested
Authorization/Content-Type headers without entering NEX or a transaction.
Other API calls still require the runtime Bearer token. Disallowed origins are
rejected before authentication/body buffering or mutation. Same-origin browser
calls and clients without Origin retain their normal authenticated behavior.
Wildcards, `null`, credentials, paths and cookies are unsupported. See
[mobile API setup](mobile-api.md) for the origin format and TLS requirements.
SDK0.134.4 delivery additionally requires the installed `structured-task-http`
phase. It checks HTTP and verified HTTPS task servers in both profiles, actual
retained responses, explicit File grants, disconnect E_CANCELLED and clean
server shutdown. See sdk.md for its37-phase contract and the separate
compiler-source fallback isolation requirement. Source syntax and the runtime
HTTP adapter are unchanged by this SDK delivery update.

