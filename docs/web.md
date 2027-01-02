# Web applications in SDK 2.9

[Generate a React starter or typed component bindings](sdk29.md) with `nex ui`.
The optional starter includes Ant Design, localized forms and server-side paging,
MapLibre, ECharts, offline delivery, printing and visual tests. The base browser
adapter keeps its own dependency lock. For [native OIDC login](sdk29.md#oidc-and-keycloak),
generate the client with `nex ui oidc --directory portal` and run the compiled
server with `--oidc /absolute/path/to/oidc.json`. Keep the client secret on the server.

# Persistent030 UI — development0.272.0

Checked030 UI entries with reachable cells or tasks now select an application
owner that retains opaque State across serialized invocations. `state`, `task`
and `throw` effects are accepted at UI/command entries. Copied immutable
views/commands go to the renderer; HTTP/Worker responses return as queued wire
events. Structured source tasks join before view publication. The generated
React adapter closes the owner and runners on failure/unmount. Read the
[persistent application contract](persistent-ui.md) and
[example](../examples/persistent-ui/README.md). Pure immutable UI and retained
028/029 keep their existing adapters. Source host IO, reference Worker transfer
and native persistent provider contexts remain pending.

# Ordinary030 reference tasks — development0.271.0

Ordinary TypeScript emission supports checked030 references together with tasks.
Generated host functions accept checked copied immutable wire arguments and
return `Promise` results copied before their invocation heap closes. Each call
has independent per-job roots and scheduler state. Public map4 retains source
revision, source hash, reachable source units and host entry contracts; map3
remains synchronous. `nex test --target web` awaits the generated export directly.
Both normal and relocated test runners retain all matching async managed helpers.
Read [the owned task contract](reference-tasks.md).

The final optional host `options` argument selects the existing task limits and
AbortSignal. Inputs are copied during the initial synchronous resume before
normal host execution yields. Cancellation/fatal/source errors close owned
state. No browser host IO, reference Worker transfer or persistent UI adapter
context is enabled here. The synchronous pure UI contract remains in force.
No npm dependency, lock or bundled notices change; full browser/SDK/platform
qualification remains separate. The development records below preserve their
original scopes and private entry identities.

# Source030 private reference tasks — development0.270.0

The source-build `emitManagedReferenceTasksDevelopmentTypeScript` emits checked
standalone030 task programs with cells through a private owner-task generator.
One invocation heap has explicit per-job roots; no ambient managed context spans
an `await`. Futures, channels and source-error packets retain live owners. Calls
accept task cancellation/deadline options and close owned state on every exit.
Only reachable client/shared code is emitted. Source maps use
`nex.private-typescript-reference-tasks/1` with checked revision and
`public_source_enabled:false`. Ordinary CLI cell/task execution stays gated.
Read [the task contract](reference-tasks.md).

Async managed modules pin `nex-managed-task-runtime.ts`, `nex-task-runtime.ts`,
`nex-managed-context.ts`, `nex-managed-runtime.ts`, `nex-managed-heap.ts` and their
base/source-error/byte helpers as runtime build inputs. Existing synchronous
managed exports and ordinary task modules retain their own runtime input sets.
No npm dependency, lock or bundled notice changes. There is no managed browser
host IO, worker reference transfer, persistent UI context or public adapter
promotion in this step. Full browser/installed/portable SDK acceptance remains
separate.

# Current language0.28 browser runtime

The ordinary compiler selects language0.28. The historical development records
below retain their original version/scope and do not redefine the current
language. The shared TypeScript runtime now preserves the reference/native
UTF-8 diagnostic categories: malformed/truncated sequences versus invalid
Unicode scalars. BOM/NUL and valid text remain unchanged. This correction adds
no adapter authority, reachable server code, syntax or npm dependency; the lock
and bundled notices are unchanged. Complete matching browser/SDK qualification
remains a separate delivery gate.

# Candidate027 checked browser delivery development0.150.0

Explicit C++027 UI/Worker builds now use checked revision/source maps with a
distinct version2 contract. Existing development027 maps and earlier-language
assets preserve their identities. Synchronous pure UI and synchronous/task Workers
retain their realm/wire/error boundaries. Source errors stay generic at worker
transport; callable/data payloads remain inside the checked computation.
Capture/replay and relocated static packaging are tested. Read
[the bounded browser contract](typed-web-delivery.md).

Ordinary/default source remains026. Full integrated/SDK/platform/public027
selection/snapshot gates and the original PLAN remain required.

# Candidate027 synchronous TypeScript development0.143.0

The explicitly version-selected027 program can now emit synchronous TypeScript
with typed raises and one ordered catch chain. The same concrete keys and
base-kind checks bind immutable values; predicate/handler errors escape siblings.
Source identity, original site, Result propagation and finally agree with the
reference engine. Only reachable client/shared code is emitted.

Typed data lives in private WeakMaps; public error details retain only copied
code/message/site. JSON serialization of those details or the error cannot
implicitly include the typed value. Matching plus a checked base kind is not a
full foreign aggregate validator; typed host/authority integration remains pending.
The generated development map has no public revision and makes no graph migration,
browser UI/worker delivery or installed SDK acceptance claim. Ordinary projects
remain026. Native, task/lifetime/protocol integration and027 publication remain open.

Language026 task-finally development retains pending returns/source errors across
suspension. Generator close caused by scheduler cancellation/deadline/fatal trap
skips user finalizers; runtime cleanup remains independent. The adapter still
emits only reachable client/shared code. Browser dependencies, lock and notices
have not changed. Full installed/browser acceptance for this cohort is pending.

Language0.25 integration emits explicit source errors through a branded helper
and keeps ordinary public revision/source maps. Standalone task tests and task
workers select a per-scheduler classifier; runtime traps and Result propagation
keep separate boundaries. Synchronous UI entries keep their existing pure
contract and may catch source errors internally. Public025 installed/browser
acceptance is still pending; see exceptions.md. Browser dependencies, npm lock
and runtime notices have not changed.

The025 dedicated worker_compute contract accepts a subset of task/throw. Caught
source errors stay inside the worker; uncaught/rethrown errors produce a generic
E_SOURCE_EXCEPTION transport result. Existing trap codes remain distinct. The
title/initial/update/view/commands entries retain their pure contracts.

Language0.20 task file reads are server-only native/reference operations.
TypeScript/Node and the browser have no source filesystem bridge. Reachable
server functions remain rejected, and unreachable server readers remain absent
from emitted client/shared code. Task workers have no filesystem authority. This does not widen the synchronous UI
entry contract or alter browser dependencies/notices.

Language0.19/0.20 standalone TypeScript modules execute reachable task effects through
generated resumable functions and the independent event-loop task runtime.
Ordinary `nex test --target web` awaits that scheduler; source suspension remains
present. Public maps retain the checked source revision and operation sites.
The pure synchronous title/initial/update/view contracts stay unchanged. Task
functions or reachable task callables at those UI boundaries are rejected with
`E_TASK_UNIMPLEMENTED`. Toolchain0.120 additionally hosts task-only worker_compute
in a dedicated module Worker; read browser-workers.md for its scheduler, limits
and wire-only boundary. Main-thread asynchronous UI entries remain pending. Synchronous standalone exports with
task-authority signatures but no reachable task effect are also pending. Pure
helpers with those signatures work inside an emitted task execution scope.
See [the task runtime contract](tasks-runtime-design.md).

Toolchain0.97 adds [typed browser worker jobs](browser-workers.md) through
ordinary worker_compute/worker_commands entries. Actual worker execution has
separate production-engine and installed-SDK evidence. Synchronous parallel_map
keeps the semantics below; task-effect browser-worker integration is described in browser-workers.md.

Language0.18 adds ordered CPU map semantics to the synchronous TypeScript
backend through serial evaluation, checked closure metadata and bounded group
polling. This does not provide browser workers. Pure value/error agreement and
reachable client/shared-only generation remain required; npm/lock/notices are
unchanged. See [concurrency](concurrency-design.md).

Language0.17 candidate emits `?` through a private result-propagation sentinel
and a boundary in the current generated function. Runtime traps are rethrown.
This reuses the pinned browser runtime without changing npm dependencies or
notices, and retains reachable client/shared-only output and source mapping.
See [result propagation](error-propagation.md); full integration gates remain.

# NEX browser backend and application contract

The compiler generates TypeScript from the checked NEX graph. The application adapter renders immutable `std/web.nex` view values using React; Vite builds HTML/CSS/JavaScript. LLVM remains the native backend. Browser code does not embed the interpreter, compiler or an LLM. Toolchain 0.6.0 introduced browser HTTP commands; 0.7.0/language 0.5 adds checked endpoint declarations, generated helpers and response validation before event delivery (`docs/api.md`). Source asynchronous task I/O and SSR remain unfinished;030 task-driven UI uses the persistent adapter described above. The experimental scalar [Wasm compute adapter](wasm.md) is separate from this TypeScript application backend.

## Build and run

Candidate0.77 `nex project --kind run --component NAME` previews the completed
web component using its locked Vite installation. It binds loopback by default;
pass preview options after `--`. JSON capture requires an explicit timeout.
Compiler-owned temporary staging also supports literal backslash paths during
this preview. The process result does not establish actual browser UI execution.

Web development requires Node.js 22.18+ and npm. The checked dependency lock currently uses React/React DOM 19.3.1, TypeScript 7.0.2, Vite 8.3.7 and Playwright 1.64.1. These are exact versions in `web/package-lock.json`, rather than `latest` installs. [Vite's compatibility guide](https://vite.dev/guide/) describes its Node requirement; NEX additionally requires Node's TypeScript stripping for differential tests.

```sh
./build/nex check examples/web/main.nex
./build/nex test examples/web/main.nex --target web
./build/nex build examples/web/main.nex --target web --profile release -o deploy/web --json
```

The build installs the locked packages with `npm ci --ignore-scripts`, checks TypeScript and runs Vite. Its JSON reports `directory` for local development and `dist` for deployment, plus `revision`, `build_key`, profile and cache status. `-o deploy/web` copies the distribution to a new or empty directory. A `release` distribution contains HTML, compiled JS and CSS, runtime assets and third-party notices. Source files, source maps, tests, project configuration and development dependencies stay outside the distribution. Route URLs require a fallback to `index.html` on the static host. For local preview, run `npm --prefix DIRECTORY run preview` using the reported development directory.

For an editable generated project without installing/building dependencies:

```sh
./build/nex web examples/web/main.nex --directory build/generated-web
cd build/generated-web
npm ci --ignore-scripts
npm run dev
```

Generation requires a new or empty directory. Make program changes in NEX and regenerate. The default CSS is a small application stylesheet; a project may replace it with `web/app.css` (up to 262144 bytes). A project may also replace the generated document with `web/index.html` (up to 262144 bytes); it must load the Vite entry module used by the default page. Files under `web/public/` are copied to the generated `public/` tree (at most 256 files, 1 MiB each, 4 MiB total; symlinks and collisions are rejected). Both participate in generated file hashes. A project may replace `src/components.tsx` with `web/components.tsx` (up to 262144 bytes) and export a `components` map from tag names to React components. Unknown view tags render through that map.

Use `web/public/` for files the deployed browser app needs by URL, such as images, fonts, JSON and `.well-known/` files. Release builds preserve those relative URLs, including files fetched at runtime, and filter recognized source files, maps, development files and hidden entries outside `.well-known/`. Put the site's entry document in `web/index.html`.

The build cache checks every produced asset's hash. Added, modified or missing assets trigger a rebuild. Stored-revision builds use the archived NEX source bundle. Browser builds additionally need the matching installed web adapter, Node/npm and locked development packages. `NEX_NODE` selects the Node tool used for TypeScript tests, `NEX_NPM` selects npm, and `NEX_NPM_CACHE` selects its package cache. Browser runtime needs none of those development tools. `debug` disables minification. `profile` and `release` use default production minification. `debug` and `profile` emit source maps for generated TypeScript. The profile mode does not add a profiler.

On POSIX, Node's module loader and Vite cannot use a project path containing a
literal backslash. Compiler-managed tests and builds execute identical generated
files in an owned temporary directory for those paths, including physical paths
reached through aliases. Generated sources, maps, dependencies and completed
assets remain in the reported project/cache directory; temporary execution files
are removed on success or failure. For direct npm development/preview of an
editable generated project, choose a directory without a literal backslash.
Compiler temporary staging also falls back to the system `/tmp` when the
physical `TMPDIR` contains `%`, which LLVM treats as a filename template marker.
Compiler-launched native build tools receive the same safe temporary base in
that case; application execution keeps the caller's environment.

## Application functions

The entry module defines four ordinary functions:

```nex
module counter;
import "std/web.nex" as web;

struct State { count: i64; }

client fn title() -> str { return "NEX Counter"; }
client fn initial() -> State { return State(0); }

client fn update(state: State, event: web::Event) -> State {
  if event.name == "increment" { return State(state.count + 1); }
  return state;
}

client fn view(state: State) -> web::View {
  return web::element("main", [], [], [
    web::element("h1", [], [], [web::text(title())]),
    web::element("p", [web::attr("role", "status")], [], [web::text(str(state.count))]),
    web::button("Increment", "increment")
  ]);
}
```

For pure immutable applications, the following synchronous contract applies.
Source030 entries with cells/tasks use [the persistent contract](persistent-ui.md).

`initial()` returns any non-unit state type. `update(State, std::web::Event) -> State`, `view(State) -> std::web::View`, and `title() -> str` must have exactly these signatures, empty declared effects, and a `shared` or `client` realm. They need not be public. Test functions cannot be application entries. The compiler checks the standard web types' layouts before generating the adapter; a mismatched overridden library is rejected. State/view generation and updates are synchronous and pure. The adapter owns browser event handling, rendering and the optional request commands described below.

The larger `examples/web/main.nex` exercises local text input, forms, immutable updates/deletion and routing. It remains a memory-only example. `examples/fullstack/client.nex` and `server.nex` use a shared `model.nex` for persistent authenticated tasks.

`examples/numbers-web.nex` uses finite `f64` state, generic arithmetic and a
captured callback. JSON input decodes through `decode_json<f64>`; rejected input
retains the previous value/history. Build it with the same web commands, then
run `python3 tests/numbers_browser.py GENERATED_PROJECT --browsers-path CACHE`
for its opt-in production Chromium/Firefox/WebKit interaction checks. The
installed SDK acceptance workflow requires this project's native/TypeScript
transitions and, with `--browser`, its locked production build.

`examples/bytes-web.nex` exercises immutable byte state, generic concatenation,
captured binary callbacks, retained slices and strict base64/UTF-8 edits. Rejected
base64 preserves the current value and history. Build it with the same commands;
`python3 tests/bytes_web_browser.py GENERATED_PROJECT --browsers-path CACHE`
checks its production UI in Chromium, Firefox and WebKit. The SDK acceptance
workflow includes its native/TypeScript transitions and optional production build.

## Request commands and responses

Import `std/net.nex` and optionally define this fifth pure client/shared entry:

```nex
client fn commands(before: State, after: State, event: web::Event) -> list<net::Command> {
  if event.name == "refresh" {
    return [net::request("unique-request-id", "GET", "/api/tasks", "", after.token, "response", 5000)];
  }
  return [];
}
```

The state type must match `initial`. Programs without `commands` retain their existing behavior. The adapter processes events serially: `update` computes the next state, `commands` computes its outgoing batch, and the host validates/executes the batch. React rendering does not replay commands. The initial `route` event may describe startup work. Language evaluation/tests only construct these values; they never perform network I/O. The compiler validates the exact library layouts:

```nex
pub struct Command {
  kind: str; id: str; method: str; path: str; body: str;
  token: str; action: str; timeout_ms: i64;
}
pub struct Response { id: str; status: i64; body: result<str>; }
```

Use `net::request(id, method, path, body, token, action, timeout_ms)`, `net::cancel(id)` or `net::cancel_all()`. IDs must be nonempty, at most 128 UTF-8 bytes and unique among outstanding/queued work. Use a monotonically increasing state counter and ignore responses whose ID is no longer current. A command batch has at most 64 entries and at most 32 requests may be pending. The entire batch is checked before any external action; invalid descriptors raise `E_REQUEST`. Canceling an absent ID does nothing.

Requests permit GET/HEAD/POST/PUT/PATCH/DELETE/OPTIONS, same-origin `/api/` paths up to 2048 bytes, 1..60000 millisecond timeouts and a 1 MiB body limit. GET/HEAD bodies must be empty. Ordinary requests forbid redirects, omit cookies, skip the response cache and can carry a bearer token from runtime state. The explicit [ui::session_request](sdk29.md#oidc-and-keycloak) command uses same-origin cookies and an X-NEX-CSRF header. It rejects external API origins. It decodes response streams with strict UTF-8 and a 1 MiB byte limit. It never converts wire i64 values through JavaScript Number. The response event envelope must also fit the strict JSON wire limits; escaping can make that limit smaller than the raw response limit.

Completion dispatches `Event(action, encoded_response, current_path)`. `net::response(event)` returns `result<net::Response>` using the standard strict codec. Check the envelope, request ID, `body` result and HTTP `status`; then decode the body as the shared application model with `decode_json<T>`. HTTP 4xx/5xx are ordinary responses with their status/body. Transport failures produce body errors: `E_NETWORK`, `E_TIMEOUT`, `E_CANCELED`, `E_UTF8` or `E_LIMIT`. Their messages omit URLs, tokens and native error details. A response is delivered at most once. Unmount aborts work and suppresses late events; sign-out should clear state and issue `cancel_all`.

Cancellation/timeouts are cooperative at the server and do not prove a mutation was rolled back: it may have committed before the connection ended. Refresh to determine the durable result. The adapter does not automatically retry mutations. Out-of-order response handling belongs in the pure update function; the example checks IDs across cancellation/logout/re-entry. Tokens are entered at runtime and retained only in page memory in the example; reload requires sign-in again. Never put credentials in NEX client source or static assets. Account registration and cookie sessions remain pending. An operator can configure
one explicit HTTPS API origin through the trusted host metadata described in
[mobile API configuration](mobile-api.md); request commands cannot choose hosts.

Build both sides and serve them from the native host:

```sh
./build/nex test examples/fullstack/client.nex --target web
./build/nex build examples/fullstack/client.nex --target web --profile release --json
./build/nex build examples/fullstack/server.nex --target server --profile release --json
./build/nex token --user alice --auth /private/tmp/nex-auth.json --json
SERVER --auth /private/tmp/nex-auth.json --database /private/tmp/nex-data.sqlite --static DIST --port 8080
```

Use the reported server executable and browser `dist` paths. Open its local address and enter the issued token. TLS is configured with `--cert/--key`. The example supports creation, replacement text, completion, deletion, URL filtering, cancel/refresh, sign-out and re-entry with distinct users. Both entry files import the same public models; the server independently decodes/checks all requests and uses its injected principal partition. `examples/api` additionally generates the server dispatcher and typed client helpers from endpoint declarations. Its typed commands validate successful payloads against generated wire schemas before delivering application events; see `docs/api.md` for setup, pure helpers and schema limits.

## Views, attributes and events

`std/web.nex` exports ordinary NEX structures:

```nex
pub struct Attribute { name: str; value: str; }
pub struct Binding { event: str; action: str; }
pub struct Event { name: str; value: str; path: str; }
pub struct View {
  tag: str;
  text: str;
  attributes: list<Attribute>;
  events: list<Binding>;
  children: list<View>;
}
```

Helpers are `attr(name, value)`, `on(event, action)`, `text(value)`, `element(tag, attributes, events, children)`, `button(label, action)`, `link(label, path)`, and `input(id, value, action)`. Their signatures are also available through source/graph context.

Text nodes use `tag == "text"`; elements carry text as child text nodes. HTML text is escaped by React. The adapter accepts a defined set of semantic HTML tags, form controls and table elements. It rejects script/style/iframe/object elements, arbitrary handler attributes and inline styles. Attributes include common identifiers, form values, accessibility (`aria-*`) and `data-*` attributes; `class`/`for` map to React's `className`/`htmlFor`. Boolean attributes use `"true"` or `"false"`; integer attributes require safe integer text. URLs use HTTP(S), with `mailto:`/`tel:` additionally permitted for links. See `web/renderer.tsx` for the complete current allowlist. Unsupported tags, attributes, duplicate attributes/handlers and malformed descriptors produce `E_UI`. Rendering is limited to 10,000 nodes and depth 256 with `E_UI_LIMIT`.

Bindings support `click`, `input`, `change`, `submit` and `navigate`. The adapter sends `Event(action, value, path)` to `update`. Text controls send their current value; checkbox/radio controls send `"true"`/`"false"`. Submit prevents the browser's default form navigation. Controlled inputs update synchronously through the state function. A value without a change handler is read-only.

`link` binds `navigate` to the `route` action. Same-origin navigation updates history and dispatches the new pathname/query/hash without reloading; modifier keys, alternate targets and external origins retain normal browser behavior. Initial route, back/forward and hash changes dispatch a `route` event. An application's `update` decides how to interpret that path.

## Semantics, isolation and diagnostics

The mobile project adapter in toolchain0.62 uses the same checked View values.
On an exact `capacitor://localhost` iOS origin, relative routes and asset paths
are allowed. Explicit custom-scheme URLs, authority-relative paths and other
opaque origins remain rejected. Navigation compares this full local origin;
two URL.origin values of `null` do not establish same origin. Browser HTTP(S)
and mail/tel link behavior is unchanged. Without explicit API host configuration, network commands require an HTTP(S)
application origin. Toolchain0.63 adds an explicit HTTPS API origin, checked
independently of commands, for mobile and separately hosted clients. It retains
strict streaming limits, cancellation, redirects and credentials policy. See [mobile projects](mobile.md) for the separate native steps.

NEX `i64` becomes TypeScript `bigint` with explicit range checks on arithmetic. BigInt is never converted to a JavaScript number for arithmetic. Division/remainder, left-to-right operand evaluation, short-circuiting, lexical scope, Unicode scalar indexing/slicing, nominal equality and immutable aggregate behavior follow the reference interpreter. Conversion to JavaScript array indices happens only after bounds checking. Browser input rejects unpaired UTF-16 surrogates at the boundary. Managed values use frozen arrays/records and the JavaScript garbage collector; native reference-counted handles are a backend detail.

The emitter traverses only the functions reachable from selected client/shared entries. Server functions cannot be emitted as entries; the checker also rejects direct cross-realm calls. Unreachable definitions and their literals do not enter generated TypeScript or its source maps. Full archived sources remain local development artifacts and are not copied into browser assets. This is code separation; it does not implement server authorization or secret management.

Arithmetic, assertions and collection failures throw `NexError` with a code and original NEX file/line/column. The application boundary displays render/update failures. Vite's diagnostic source maps expose generated TypeScript. `nex-map.json` maps generated function/statement lines to NEX source coordinates and function content hashes; debugger-consumable chained maps directly to NEX and graph-attributed browser profiles are pending.

For a standalone checked module:

```sh
./build/nex emit examples/data.nex --kind typescript --entry main --directory build/ts-module
```

The result contains `program.ts`, `nex-runtime.ts`, `nex-bytes.ts` and mapping
metadata. The selected function is exported as `entry`, with other emitted names
qualified through the compiler's native-symbol encoding. This does not install
React or require an application contract. A module without reachable task effects
keeps ordinary synchronous exports; its map records `execution: "synchronous"`.
An unused task declaration does not change that contract.

If a reachable function or callable has the `task` effect, the module also
contains `nex-task-runtime.ts` and its map records `execution: "task-generator"`.
Exports return `task.Step<T>` generators, including pure helpers in that closure.
A pure factory returning a task callable therefore selects this execution mode.
The trusted JavaScript/TypeScript host starts and awaits the scheduler explicitly:

```typescript
import { entry } from './program.ts';
import * as task from './nex-task-runtime.ts';

const controller = new AbortController();
const result = await task.run(task.call(() => entry()), {
  signal: controller.signal,
});
```

For a parameterized export, pass the same immutable inputs both to `entry` and
as `task.call`'s second argument, for example
`task.call(() => entry(input), [input])`, so the host boundary validates them.
Calling a generator export alone does not execute its body. The scheduler
preserves scopes, futures, FIFO channels, result-propagation boundaries and
cooperative cancellation. Generated statement/loop checkpoints let host timers
and an AbortSignal run during a long pure helper. Cancellation unwinds generated
function cleanup and drains owned descendants before the run completes.
JavaScript owns managed heap reclamation; this scheduler does not provide OS
thread parallelism or asynchronous file/network/FFI authority. Standalone task
execution alone does not enable task entries in synchronous React entries
or establish browser UI/platform acceptance. Toolchain0.120 has a separate
dedicated task-worker host, described in browser-workers.md and advertised
by browser_workers.structured_tasks; it accepts task-only compute with wire
input/output and does not grant external IO.

## Tests

Language 0.15 external functions require the server realm and `ffi`. Browser
generation rejects reaching them and excludes unused server declarations,
library/export identifiers and manifest pins from emitted client code. Use a
checked HTTP endpoint to call server functionality from a browser. A browser
test receives no native-library authority from `--foreign`.

`nex test --target web` runs reachable-project shared/client tests in the interpreter and in generated TypeScript using Node, comparing successful exit/output. Language0.19 task tests use the independent asynchronous reference scheduler and await `task.run` for the generated module; they retain source yields and structured waits. Server tests are explicitly reported as skipped. This checks language semantics and is distinct from browser UI tests. Native tests remain `nex test` without the web target; a client test is not a native entry.

Language 0.4's result<T> and typed JSON also compile to the browser backend. Wire i64 values use canonical decimal strings; decode_json<T> reconstructs BigInt/nominal immutable values and returns recoverable errors. Strict duplicate-key, Unicode, field-shape and resource checks match the native/interpreter codec. The request adapter uses this boundary; codecs themselves remain pure.

Every generated application includes a Playwright smoke test. After installing matching browsers with `npx playwright install`, `npm test` checks mounting on Chromium, Firefox and WebKit. The repository also provides opt-in real-build and application interaction checks:

```sh
python3 tests/web_build.py ./build/nex --npm-cache /path/to/npm-cache
python3 tests/web_browser.py RETURNED_BUILD_DIRECTORY --browsers-path /path/to/playwright-browsers
python3 tests/fullstack_browser.py ./build/nex FULLSTACK_BUILD_DIRECTORY --browsers-path /path/to/playwright-browsers
```

The second command targets the built `examples/web` project. It checks production assets in all three browser engines, then exercises renderer rejection cases against the development module. The third targets built `examples/fullstack/client.nex` output, compiles its matching native server and verifies actual multi-user CRUD/reload/re-entry plus injected network/schema/Unicode/size/timeout/cancellation failures and persistence after server restart. A test-only forwarding proxy supplies a real same-origin redirect because WebKit's interception cannot synthesize a 302; normal API/static requests are forwarded to the compiled server. Headless engine checks do not establish support for every released browser, device or assistive technology.

On macOS WebKit the keyboard scenario uses Option+Tab for full link traversal under the default focus preference, followed by Enter activation and keyboard form submission. This follows [WebKit's documented link-focus preference](https://developer.apple.com/documentation/webkit/wkpreferences/tabfocuseslinks); the application does not override the user's browser navigation settings.

Toolchain 0.15 adds deterministic operation sites to the TypeScript map and as an optional fourth item of runtime error locations. Only emitted reachable client/shared functions receive operation-site tables. This metadata is not a browser debugger source-map implementation; native/browser execution semantics, package lock and third-party dependencies are unchanged. See [operations.md](operations.md).

Language 0.6 permits enums as application state and data. `examples/enums/web.nex` uses typed cases and exhaustive match statements for update/view. The TypeScript emitter narrows a private symbol discriminator; wire case/fields wrappers are validated at typed request boundaries. Existing web Event/View/Command library layouts remain the adapter contract.

Language 0.9 emits concrete generic specializations rather than JavaScript generic dispatch. `examples/generics/web.nex` uses bounded State<T: add>, a parametric transition helper an integer-constrained counter helper and a record-pattern update match; the standard application signatures and browser dependency lock remain unchanged. Build it with --target web, then run `python3 tests/generics_browser.py BUILD_DIRECTORY --browsers-path PATH` for the opt-in three-engine interaction check.

Language 0.10 also permits immutable function values in application state.
`examples/functions/web.nex` stores a captured counter callback and invokes it
from pure updates; native/reference/TypeScript semantics and the actual
Chromium/Firefox/WebKit transitions are exercised. The existing DOM event
contract still uses web::Event/action strings. Callback values do not become
JSON payloads or direct client/server calls. See the function guide for exact
signatures, snapshot captures, identity, effects/realms and wire bounds.
# Candidate027 source-error ownership development

Version-selected027 task exports use `task.enterTyped` and must be run through
`task.runTypedSourceErrors(task.call(() => program.entry()), program.sourceErrorContracts)`.
The compiler emits only the concrete error contracts needed by included
client/shared code. The driver copies and bounds the contracts, rejects unknown
keys, and validates outgoing payload graphs before retiring a scope. A local
scope, future, channel or captured local capability cannot escape in an error.
Public error metadata contains only code/message/site. File and external
resources, server code and browser UI/Worker027 delivery remain excluded.

The source-error and task helper modules share private capability brand checks.
Generated adapters include both transitive helpers when either is needed;
synchronous source exports retain ordinary synchronous signatures. Cache keys
include both helper sources. No npm dependency or runtime notice changes are
required for this implementation.

## Project npm packages and checked browser adapters

Use the generated React/Vite application as the starting point. Before
creating a project npm manifest, run `nex web --directory generated-web`
in the project. In that generated directory, use
`npm install --package-lock-only --ignore-scripts --save-exact PACKAGE@VERSION`
to add packages. Copy the resulting v3 lock to `web/package-lock.json` in the
NEX project and carry forward the third-party notices under
`web/npm-notices.txt`.

Declare each package and the browser adapters actually used by the
application in `web/npm.json`.

```json
{
  "schema": "nex.web-npm/1",
  "dependencies": {"@radix-ui/react-switch": "1.2.6"},
  "bindings": [
    {"tag": "binding-switch", "source": "switch.tsx", "export": "ChartSwitch", "events": ["change"]}
  ]
}
```

Place the module in `web/bindings/`. A TypeScript export accepts
`BrowserBindingProps` from `../binding-contract.ts`. JavaScript adapters can
use the same type through JSDoc. The generated registration checks the export
against the adapter type. Attach it with
`web::element("binding-switch", attributes, [web::on("change", "toggle")], children)`.
Attributes arrive as readonly strings and the component can call
`emit("change", value)` to dispatch to the NEX update function. The adapter
is a normal React component and can release external resources in its cleanup
function.

The browser build uses `npm ci --ignore-scripts` and the exact lockfile. The
manifest, lock, adapter modules and notices contribute to build identity.
Bindings are browser modules. The native server does not load them and the
compiler still excludes server-only NEX functions from the emitted client.
The example uses Chart.js for a live visualization and Radix for a controlled
switch. See [the event room](web-realtime.md).
