# S3, Valkey and JetStream packages

SDK 2.2 adds optional [native transport adapters](tensor.md#data-transport)
for larger binary values, SigV4 and Milvus. The versioned 0.1.0 packages
retain the bounds described below.

For JetStream import the generated `bindings.nex` from the [native kit](#jetstream). The existing Queue adapter is unchanged.

| Binding | Contract |
| --- | --- |
| `consumer_raw` | add, update or get an explicit-ack durable pull consumer with a filter, ACK wait in ms, max deliveries and pending limit. The six counters are ACK floor, pending ACKs, backlog, wait, max deliveries and pending limit. |
| `publish_headers_raw` | Alternating ASCII key/value strings and a message ID. Returns stream sequence and duplicate flag (0 or 1). |
| `fetch_raw`, `count_raw`, `payload_at_raw` | One subscription for a batch of 1–16 messages. Index from zero. Close the batch after settling individual messages. |
| `header_raw`, `metadata_raw` | Read a header or stream sequence, consumer sequence, delivery count and pending count. |
| `settle_raw` | ack, progress, nak (optional delay in ms) or term. A missing ACK confirmation reports E_JETSTREAM_ACK_UNKNOWN. Reconcile by sequence. |
| `kv_create_raw`, `kv_write_raw`, `kv_revision_raw`, `kv_read_raw` | TTL in ms, value cap up to 256 KiB and conditional update by revision. Revision zero selects an unconditional write or latest read. |

[Smoke example](../tools/jetstream_provider/smoke.nex) expects an empty
`SDK` stream for the subject `jobs` on the endpoint named `local`. Use a
disposable broker. The test creates its own consumer and KV bucket.
The provider reuses connections per configured endpoint and keeps a separate timeout context for each call.
The application owns retry policy. Existing operator endpoint rules still apply.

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

### Native kit for SDK 2.3

On Linux or macOS extract a matching prebuilt kit or build it locally.
The SDK, a C++20 compiler, Bash, standard system utilities and a static
position-independent TLS-enabled nats.c installation are required for
rebuilding. The kit contains its queue source, bindings, provider, license
notices and foreign host grant. The native build does not call Python or
fetch packages. A system OpenSSL is used unless OPENSSL_LIB points to
static libraries and OPENSSL_LICENSE_FILE supplies the corresponding notice.

```sh
export NEX="$NEX_SDK/bin/nex"
export NATS_ROOT=/opt/nats-c NATS_LICENSE=/opt/nats-c/LICENSE
bash "$NEX_SDK/share/nex/tools/jetstream_provider/build.sh" kit
cd kit
export NEX_JETSTREAM_ENDPOINTS=/etc/myapp/endpoints.json
"$NEX" build main.nex --profile release -o worker
./worker --nex-foreign "$PWD/foreign.json"
```

Place the application entry in the kit before building. To integrate it
into another project, copy bindings.nex and the nex_jetstream directory,
register the relative library path as in the kit's nex.json and keep the
matching foreign grant and bundle together. Only the executable, notices,
host grant, bundle and operator configuration are needed at runtime.

An operator can explicitly opt into plaintext with a single DNS service
label on a private Compose network. This example does not expose a host port.

```json
{"schema":"nex.jetstream-endpoints/1","endpoints":{"local":{"url":"nats://nats:4222","transport":"compose","pool":2}}}
```

The service name is an operator assertion. The adapter cannot establish
that the DNS resolver or network is private. Do not use this setting across
trust boundaries. It rejects inline credentials, IP addresses and dotted
names. Use TLS and a CA for remote access. The numeric loopback and TLS
entries shown below still work. A valid catalogue is read on first use,
then retained for the lifetime of the module. Restart the process to
change endpoints without recompiling. A named endpoint has 1–8 pooled
connections (default 2). Concurrent requests can share a connection and
each batch retains its subscription until closed.

The [Compose test](../tools/jetstream_provider/compose/compose.yaml) runs
a separate provisioner and an application in a network with no published
ports. On Linux use `bash tools/jetstream_provider/compose/stage.sh NEW_DIR`
with the build variables above. In NEW_DIR run the following commands.

```sh
docker build --network=none -t nex-jetstream-check:2.3-local .
docker compose -p nex23probe up -d --wait nats
docker compose -p nex23probe run --rm --no-deps seed
docker compose -p nex23probe run --rm --no-deps check
docker compose -p nex23probe down
```

### Earlier pinned catalogue workflow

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
The native adapter allows three reconnect attempts, 100 ms apart, with
a 512 KiB reconnect buffer. Fetch waits in slices of at most 200 ms to
poll cancellation without extending the original deadline. A lost publish
or acknowledgment response may leave the outcome unknown. Reconcile by ID
before resubmission. See [the running example](../tools/jetstream_provider/smoke.nex).
