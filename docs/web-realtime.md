# Native real-time web applications

A native server built from `std/http_files.nex` can serve short HTTP requests,
WebSocket connections, server-sent events (SSE), long polls and background jobs.
It also serves a prebuilt browser application with `--static`. Deploy the
native binary and static files on macOS or Linux. Node.js runs the browser
build. Apache can terminate TLS and forward the requests to the native server.

[The event room example](../examples/web-bindings/) combines server-rendered
forms, two signed-in users, an event stream, a Chart.js chart, a Radix switch,
WebSocket messages and a persistent job in one project.

## Routes and sessions

Use a checked `server fn handle(request: http::Request) -> http::Response`.
Route by method and path and put common authorization logic before application
routes. Use `request.user` for the authenticated principal. The existing
native session cookie, Basic sign-in, Bearer credentials, Origin validation
and form CSRF checks continue to apply. Topics are application-defined. Select
a topic only after checking that the principal may subscribe to it. A topic is
shared among the subscribers your routes authorize for that exact name.

Enable subscriptions with `--http-realtime on` and the external
`--http-files-origin`. Bind the plaintext backend to a private interface behind
the reverse proxy. WebSocket browsers send the configured Origin. Direct
WebSocket API clients can authenticate with Bearer credentials and omit Origin.

## Subscribe, stream and send

A prospective subscriber arrives with `request.event.kind == "subscribe"`.
Return `http::subscribe("room")` to admit it. WebSocket uses HTTP Upgrade,
SSE uses `Accept: text/event-stream` and a long poll uses
`Accept: application/x-nex-poll+json`. Set the same URL for all three if their
authorization is shared.

- WebSocket dispatches `open`, `message` and `close` events in order for each
  connection. Read `event.peer`, `event.topic`, `event.text`, `event.binary`
  and `event.data`. Return `http::send_text` or `http::send_bytes` from an
  open or message handler to reply to the same connection. A close handler can
  perform application cleanup or broadcast that a peer left. A disconnected
  peer cancels its outstanding work and gets a final close callback.
- `http::broadcast(topic, text)` sends text to the active subscribers on that
  topic. A successful response accepts the event into the server queue.
  An SSE event has an `id` and a JSON `data` record with `id` and `data`.
  Heartbeats arrive every five seconds. On reconnect the browser supplies
  `Last-Event-ID`. The process keeps the most recent 128 broadcasts. A stale
  cursor or server restart produces a `reset` event. Fetch an application
  snapshot before consuming more updates if the application needs one.
- A long poll returns the next matching event as the same JSON record, or
  `204` after at most 25 seconds. Send the cursor in `Last-Event-ID` or the
  `cursor` query parameter. A stale cursor produces `409` so the client can
  reload its snapshot. Closing the request releases its subscription.
- The runtime parks established connections in a nonblocking socket loop
  separate from the HTTP worker pool. WebSocket callbacks run on a separate
  worker with the compiled handler's request budget. The default limits are
  128 peers, 32 KiB per message, 96 KiB of queued wire output per peer and
  five seconds without write progress. A slow peer is disconnected. The
  server completes ordinary requests while idle subscriptions are parked.

The broadcast journal is local to one server process and lives in memory.
A clustered application can use a durable application log and a shared broker.

## Durable background jobs

Enable jobs with `--http-jobs on`. From an authenticated write handler, return
`http::enqueue(name, key, payload)`. Names and keys use lowercase ASCII letters,
digits, periods, underscores or hyphens, with a maximum length of 80. The
payload is text up to 32 KiB. The response contains the durable job ID. Reusing
the same key, name and principal returns the original ID and preserves its
original payload. The queue allows 4,096 outstanding jobs per application.

The native host persists work in SQLite and claims a job under a lease.
The checked handler receives `request.event.kind == "job"`, the queue name in
`event.topic`, the job ID in `event.job_id`, the payload in `event.text` and
the one-based attempt in `event.attempt`. The job keeps the submitter's storage
principal. Return a 2xx response to complete it. Other responses and handler
errors retry with 1, 2, 4 and 8 second delays, up to five attempts. A restarted
worker can reclaim work after its lease expires. Job states are exposed in
`request.jobs` for the authenticated owner. Completed and failed entries,
including their idempotency keys, are retained for at least seven days.

Delivery is at least once. Use the job ID or a business key to make effects
idempotent. A handler's database commit, a job acknowledgement and delivery
to a peer are separate operations. Use an application transaction and its
own durable data for effects that must survive a crash.

## Build and proxy the example

From `examples/web-bindings` with the NEX SDK on PATH

```bash
nex build --target web --profile release -o dist
nex build server.nex --target server --profile release -o event-server
mkdir -p var/objects
nex token --user alice --auth var/auth.json
nex token --user bob --auth var/auth.json
./event-server --host 127.0.0.1 --port 8080 --static dist \
  --auth var/auth.json --database var/events.sqlite --files-root var/objects \
  --http-files-prefix /events --http-files-origin http://127.0.0.1:8000 \
  --http-realtime on --http-jobs on
```

On Apache 2.4.47 or newer enable `mod_proxy` and `mod_proxy_http`. Route the
upgrade endpoint before the catch-all. Keep TLS and authentication configuration
appropriate to the deployment. [Apache protocol upgrade](https://httpd.apache.org/docs/2.4/mod/mod_proxy.html#protoupgrade).

```apache
ProxyPass /events/live http://127.0.0.1:8080/events/live upgrade=websocket
ProxyPass / http://127.0.0.1:8080/
ProxyPassReverse / http://127.0.0.1:8080/
ProxyTimeout 30
```

Open `/events/login` and use the username and its generated token as the
credentials. Sign in as a second user in another browser context. Open the
chart as one user and publish a message or submit a job as the other. Use
`ctest --test-dir build -R '^http_realtime$' --output-on-failure` from the NEX
repository for the native checks. Set `NEX_TEST_APACHE` to the Apache
executable to include the proxy. Set `NEX_TEST_PLAYWRIGHT` to the installed
Playwright module path to include Chromium. `NEX_TEST_CHROME` can select a
system Chrome executable. `NEX_NPM_CACHE` can point to a prefilled npm cache.
