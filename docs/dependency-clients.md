# S3, Valkey and JetStream packages

These packages version independently of the compiler. From a project
using language 0.30, install the required versions from the SDK's
local registry.

```sh
nex dep add nex_s3@0.1.0 --registry "$NEX_SDK/share/nex/registry"
nex dep add nex_valkey@0.1.0 --registry "$NEX_SDK/share/nex/registry"
nex dep add nex_jetstream@0.1.0 --registry "$NEX_SDK/share/nex/registry"
nex dep verify
```

Use `nex doc --kind project --include-packages` to inspect the installed
public signatures and their comments. Keep the dependency pins and the
referenced vendor sources with the application for offline builds.

## S3 objects

Import `"nex_s3/objects.nex"`. Supply an HTTPS URL presigned for the
specific GET or PUT by your storage provider or signer. Configure the
NEX HTTP provider with the storage authority and required methods.

- `get` opens an object with an explicit total byte limit and timeout.
  Read its `body` with `std/http_stream.nex`.
- `get_range` opens one inclusive interval. It requires an HTTP 206
  response and applies the same stream limit.
- `put` accepts one request body up to 512 KiB, subject to the HTTP
  provider's combined budget. Pass any headers required by the signer.

The package covers presigned object I/O. Signing, bucket lifecycle and
multipart uploads remain application integrations.

## Valkey

Import `"nex_valkey/kv.nex"` and provide a `std/tcp.nex` client configured
for the Valkey endpoint. It uses one bounded RESP2 exchange per operation.
`get` returns `Option<bytes>`, `put` optionally takes an expiration in
seconds, and `remove` reports whether the key existed. Values support
arbitrary bytes up to 256 KiB. Use a local endpoint or a protected tunnel
suited to your deployment. This version covers a single server, with
credentials and TLS termination supplied by the deployment as needed.

## JetStream

Import `"nex_jetstream/queue.nex"`. Use the included C adapter to prepare a
provider on macOS or Linux. It requires a static, position-independent
nats.c build with TLS enabled. Provision streams, subject permissions and
durable pull consumers on the NATS server before application deployment.

For an isolated local service, a provider catalogue can use this shape.

```json
{"schema":"nex.jetstream-endpoints/1","endpoints":{"jobs":{"url":"nats://127.0.0.1:4222"}}}
```

Remote endpoints use `tls://host:port` and an absolute `ca` path.
An optional `credentials` path selects a NATS user credentials file.
Keep these operator-side inputs on the runtime host.

```sh
python3 "$NEX_SDK/share/nex/tools/jetstream_provider/prepare.py" \
  --compiler "$NEX_SDK/bin/nex" --resources "$NEX_SDK/share/nex" \
  --nats /opt/nats-c --nats-license /opt/nats-c/LICENSE \
  --endpoints endpoints.json --output jetstream-app
```

Import the generated `bindings.nex` to get a typed `Queue`. `publish`
returns the sequence confirmed by JetStream and takes a deduplication ID.
`pull` creates an owned delivery for one message. `body` reads its binary
payload and `ack` waits for the server's acknowledgment. Commit application
work before calling `ack`, then `close` the delivery. Closing a delivery
without acknowledgment makes it eligible for server redelivery. The server
controls both the deduplication window and acknowledgment deadline.
