---
status: current
applies_to: "language 0.30, development SDK 2.9.0"
owner: repository
---

# Web apps, server commands and OIDC in SDK 2.9

Generate the pieces that you want to own in your project. The applications
below use React, TypeScript and Ant Design in the browser and a compiled NEX
handler on the server. Ordinary NEX projects keep their existing web lock.
The native generator, compiled server and OIDC login run without Python.
Building the front end needs Node 22.18 or newer and npm. Deploy its static
files alongside the server. The optional PDF helper uses Node and Chromium.

## First run

Use the 2.9 development binary on your PATH. From a source checkout run
`cmake --build build -j 4` and `export PATH="$PWD/build:$PATH"` after
[configuring CMake](../README.md#build-and-use). Start with a new directory.

```sh
nex ui starter --directory demo
cd demo
nex test main.nex --target web --json
nex web main.nex --directory browser
(cd browser && npm ci --ignore-scripts && npm run build)
nex build server.nex --target server --profile release -o "$PWD/editor"
```

Put authentication and the database outside the web root and outside version control.
On a local test machine use a new private directory. Copy the generated token into
the sign-in field at `http://127.0.0.1:8080/`. Treat the token as a password.

```sh
state=$(mktemp -d)
nex token --user demo --auth "$state/auth.json" --json
NEX_STORAGE_OWNER=demo NEX_DATABASE="$state/store.sqlite" nex run provision.nex --quiet
./editor --auth "$state/auth.json" --database "$state/store.sqlite" --port 8080 --static browser/dist
```

Choose `demo`, change its title, and save. `archive` is read-only. Changing the
language preserves the edit. Overview loads the chart and map on demand.
Commit the NEX sources, `nex.json`, adapters, CSS, exact package lock, notices
and tests. Keep local databases, authentication files, generated web builds,
secrets, node_modules, caches and reports out of source control.

## Bind a React library

`nex ui widgets.json --directory adapters` generates `ui_bindings.nex` and
`web/` from reviewed named exports. A minimal `widgets.json` follows.

```json
{
  "schema": "nex.ui/1",
  "components": [
    {"name": "toggle", "package": "antd", "export": "Switch",
     "props": {"checked": "bool"}, "events": {"onChange": "bool"}}
  ]
}
```

Import `"./ui_bindings.nex" as widgets` in the new project. Use
`widgets::toggle(state.enabled, "toggled")` in a view. The action carries
`"true"` or `"false"`. Props are positional in manifest order, followed by
event names and optional `list<web::View>` children. Supported properties
are `str`, `bool` and `i64` in the JavaScript safe integer range. Event
adapters handle `click`, `input` from a text field, `str` and `bool`.
Complex objects, refs, custom renderers and nonstandard callback shapes need
a reviewed TypeScript adapter as described in [web.md](web.md#project-npm-packages-and-checked-browser-adapters).

For another package add `"dependencies":{"your-package":"1.2.3"}`.
Supply the complete v3 `package-lock.json` and `npm-notices.txt` alongside
the specification. Preserve the browser and preset pins. Generation never
runs npm or overwrites a directory. Generate to a new directory, review the
changes and run `nex web` followed by the locked TypeScript build. The
manifest describes trusted dependencies. The generator cannot infer that a
third-party component implements its declared behavior.

## Components and discovery

```sh
nex find "Ant Design таблица" --limit 1
nex find "React форма" --limit 1
nex find "offline queue" --limit 1
nex find "Keycloak" --limit 1
nex describe --field browser_bindings.ui --json
```

| Module | Use |
| --- | --- |
| [std/ui](stdlib-api.md#stdui) | Controlled table, server page and filter events, validated forms, drafts, exact routes, chart, map, queue, printing and session requests |
| [std/i18n](stdlib-api.md#stdi18n) | Locale selection, message fallback and completeness checks for application catalogs |
| [std/commands](stdlib-api.md#stdcommands) | A native handler with per-principal records, edit rules and receipts |
| [std/geo](stdlib-api.md#stdgeo) | WGS84 point validation, SQL parameters, distance and containment with PostGIS |

The starter includes English, Russian and Armenian application messages and
matching Ant Design locales. To add another locale, extend the message list,
selection list and Ant Design imports together. Route links use browser
history. Page responses have request IDs, so an older result cannot replace a
newer view. The demo filters a small per-user SQLite collection on the server.
For a large collection implement indexed pagination in the database.

MapLibre accepts local raster tile templates such as
`/tiles/{z}/{x}/{y}.png`. Supply the tile service through your reverse proxy.
The starter uses an empty background and a point, with no external tile requests.
The marker list and chart data remain readable if graphics are unavailable.

Use the server's `NEX_POSTGRES_DSN` with a PostgreSQL database that already
has PostGIS enabled. Install [libpq](stdlib-application.md) on the host.
Coordinates are longitude then latitude. `geo::distance` returns metres.
`geo::within` accepts a nonnegative radius in metres. Both use bound values
and geographic coordinates. See [ST_MakePoint](https://postgis.net/docs/ST_MakePoint.html)
and [ST_DWithin](https://postgis.net/docs/ST_DWithin.html).

## The server decides which changes to accept

The browser may be completely replaced. The native server derives the user
from a verified bearer credential or a native OIDC session. Mount
`commands::serve(request, accept)` directly as the handler. Keep the original
host-supplied request and return its response unchanged. The callback in
`server.nex` supplies the application's pure rule for a title change.

| Route | Server contract |
| --- | --- |
| `GET /api/session` | Returns the server-selected principal |
| `POST /api/page` | Accepts a bounded page index, size up to 50 and a filter up to 120 characters |
| `POST /api/change` | Accepts one field of an existing writable record in that principal's storage |

```json
{"actor":"demo","operation":"local-1","target":"demo","expected":"1","value":"Revised title"}
```

NEX wire `i64` values are canonical decimal strings. The API checks the 4 KiB
command limit, exact schema, duplicate fields, actor, identifiers, ownership,
write grant, version and business rule. The actor in the payload only detects
a stale or switched session. It cannot grant access. Only the offline
`provision.nex` command creates records or chooses their initial grants.

The native POST transaction commits the change and its receipt together.
An identical retry returns the previous receipt. Reusing an operation ID
with different data or editing an old version returns 409. Concurrent writers
must reread after a conflict. The ledger retains submitted values. Plan its
retention, capacity and backup together with the application data.

These rules apply to the generated handler. Each additional route needs its
own object permissions and business rules. A valid user can submit a plausible
but false value. For irreversible actions, calculate authoritative values on
the server and require an independent confirmation or approval. Apply request
size and rate limits at ingress. See the OWASP guides on
[authorization](https://cheatsheetseries.owasp.org/cheatsheets/Authorization_Cheat_Sheet.html)
and [REST APIs](https://cheatsheetseries.owasp.org/cheatsheets/REST_Security_Cheat_Sheet.html).

## OIDC and Keycloak

The compiled server is the confidential OpenID Connect client. It serves the
browser bundle, handles login and enforces API access in the same process.
Generate a new project and keep its private configuration outside the checkout.

```sh
nex ui oidc --directory portal
cd portal
nex web main.nex --directory browser
(cd browser && npm ci --ignore-scripts && npm run build)
nex build server.nex --target server --profile release -o "$PWD/editor"
nex build provision.nex -o "$PWD/provision"
state=$(mktemp -d)
cp oidc.example.json "$state/oidc.json"
nex token --user operator --auth "$state/auth.json" --json
```

Keep the operator token private. The server uses the auth file for administrative
access such as metrics. This token cannot log a user into the OIDC application.

1. In [Keycloak](https://www.keycloak.org/securing-apps/oidc-layers) create a
   confidential OpenID Connect client with client authentication and standard
   flow enabled. Set the exact redirect URI to `https://portal.example.org/oidc/callback`.
   Require PKCE S256 and use RS256 for ID tokens. Disable direct access grants.
2. Add a multivalued role mapper to the **ID token**. For example, map realm
   roles to `nex_roles` and assign `edit` to writers only. The server also
   accepts `roles_claim` set to `realm_access.roles` or the literal
   `resource_access.client.roles` for the configured client. The default
   client scope must include the mapper.
3. Edit the private copy of the configuration. Set the HTTPS browser origin,
   exact issuer without a trailing slash, client ID, and absolute path to a
   private file holding the client secret. Keep this file readable only by the
   server account. Keep the database, keys and all configuration outside the
   static directory. Use `ca_file` for a private issuer CA.

```json
{
  "schema": "nex.oidc/1",
  "origin": "https://portal.example.org",
  "issuer": "https://login.example.org/realms/example",
  "client_id": "portal",
  "client_secret_file": "/etc/portal/client.secret",
  "write_role": "edit",
  "roles_claim": "nex_roles",
  "auto_refresh": true,
  "refresh_before_seconds": 30,
  "session_max_seconds": 28800,
  "read_only_posts": ["/api/page"]
}
```

Use a matching certificate and private key for direct TLS. Set the public
origin and callback to include the port if it differs from 443.

```sh
./editor --port 8443 --cert "$state/tls.crt" --key "$state/tls.key" \
  --auth "$state/auth.json" --database "$state/store.sqlite" \
  --static browser/dist --oidc "$state/oidc.json"
```

Alternatively, terminate HTTPS at a trusted reverse proxy and bind the server
to `127.0.0.1` without certificate flags. Preserve the public Host and route
`/`, `/api/` and `/oidc/` to this process. Exclude authorization codes, cookies
and callback query strings from logs. Do not enable CORS, proxy identity,
custom API routing, file handlers or handler-managed authentication in this profile.
For isolated tests only, `loopback_test: true` in the JSON configuration allows
HTTP with explicit ports on 127.0.0.1 for both the issuer and the site.

Sign in before provisioning example data. Read the authenticated actor from
the response to `GET /api/session` in the browser's network inspector.
Use that server-assigned actor when seeding the example in a second shell
with the same private directory and the server's database.

```sh
NEX_STORAGE_OWNER="$ACTOR" NEX_DATABASE="$state/store.sqlite" ./provision
```

Refresh the page to see the demo rows. The actor is `oidc-` plus the lowercase
SHA-256 digest of the compact ASCII JSON pair `[issuer,sub]`. The server binds
records to that identity. A write requires both the configured role and the
application's grant for that particular object. Missing roles give read access
only. `read_only_posts` names exact POST query paths such as `/api/page`.
The native request store is read-only on those paths even for a writer.
Use pure queries there and keep all external side effects on write routes.

| Route | Server behavior |
| --- | --- |
| `GET /oidc/login` | Issues an encrypted browser challenge valid for five minutes without creating a session |
| `GET /oidc/callback` | Exchanges the authorization code, validates the ID token and redirects to `/` |
| `GET /oidc/session` | Returns `csrf` and `can_write` for the session. The UI uses these hints to enable controls |
| `POST /oidc/logout` | Revokes the local session and expires its cookie |

The server performs [discovery](https://openid.net/specs/openid-connect-discovery-1_0.html)
at startup. Discovery endpoints must share the issuer origin. It uses
[authorization code flow](https://openid.net/specs/openid-connect-core-1_0.html#CodeFlowAuth)
with [PKCE S256](https://www.rfc-editor.org/rfc/rfc7636), client_secret_basic,
state and nonce. The supported profile requires a signed RS256 ID token with
a key ID and the application as sole audience. The server verifies the
signature against cached issuer JWKS, issuer, audience, authorized party when
present, nonce and timestamps. The browser receives an opaque HttpOnly,
Secure, SameSite=Lax session cookie. It sends `X-NEX-CSRF` for API requests
and logout. The server checks the exact Origin for mutations.

### Automatic renewal

When the issuer supplies a refresh token, the server renews the session on
the first authenticated request near or after token expiry. No browser timer,
token endpoint or background polling is required in the application. The
renewal window defaults to 30 seconds and is capped at a third of the current
token lifetime. The absolute lifetime defaults to eight hours from login.
A shorter issuer refresh lifetime can expire a session sooner.

| Option | Default | Meaning |
| --- | --- | --- |
| `auto_refresh` | `true` | Use the refresh grant if the provider issued one |
| `refresh_before_seconds` | `30` | Start renewal this many seconds early, from 1 to 300 |
| `session_max_seconds` | `28800` | Hard limit from the original callback, from 1 to 86400 |

Enable [refresh token rotation in Keycloak](https://www.keycloak.org/docs/latest/server_admin/index.html#_timeouts)
with **Revoke Refresh Token** and **Refresh Token Max Reuse** set to zero.
The server saves the replacement token. When a provider omits the replacement,
the existing refresh token is retained. Each renewal must include a newly
signed ID token with the same issuer, audience and subject. A nonce, if
present, must match the original login. The server re-evaluates the write
role and keeps the browser cookie and CSRF value stable. Providers that omit
the ID token on renewal require `auto_refresh: false` in this profile.
See [OpenID Connect Core §12](https://openid.net/specs/openid-connect-core-1_0.html#RefreshTokens).

With renewal disabled or no refresh token, the session ends at the earliest
of token expiry, 15 minutes or the configured hard limit. An unsuccessful
exchange invalidates the local session and requires sign-in again. The server
never authorizes a request using expired claims. Signing out revokes the
application session. The provider's own SSO session is separate.

### Multiple server instances

The default in-memory store belongs to a single process. For multiple
instances use a regular server build, [libpq](stdlib-application.md) and a
dedicated PostgreSQL database. A standalone binary supports the in-memory
store only. Keep application data and credentials separate from the session
database. Configure shared application storage separately for a multi-host
deployment.

1. Apply the generated `oidc-postgres.sql` once as database owner. Grant the
   service role SELECT, INSERT, UPDATE and DELETE on
   `public.nex_oidc_sessions_v1`. Keep schema creation privileges with the
   owner. Configure each server to use the same writable primary.
2. Create a server-only libpq connection file and a separate random 32-byte
   binary key. Distribute exactly the same key to all replicas through your
   secret manager. Keep both files outside the checkout and web root. Use
   [verify-full](https://www.postgresql.org/docs/current/libpq-ssl.html) and
   a trusted CA for a remote PostgreSQL server.
3. Add the following member to the private OIDC JSON on each replica.
   Configure the same public origin, issuer, client, policy and lifetimes.
   Both the callback and regular API requests can reach either server.

```json
{
  "session_store": {
    "driver": "postgres",
    "dsn_file": "/etc/portal/sessions.dsn",
    "key_file": "/etc/portal/sessions.key"
  }
}
```

For example, provision the schema and key once in a private directory.
`SESSION_ADMIN_SERVICE` identifies a configured libpq service with ownership
of this dedicated database. The application uses its own restricted role.

```sh
psql "service=$SESSION_ADMIN_SERVICE" -v ON_ERROR_STOP=1 -f oidc-postgres.sql
(umask 077 && set -C && openssl rand 32 > "$state/sessions.key")
```

The DSN file contains one libpq connection string such as
`host=pg.example.org dbname=portal_sessions user=portal_runtime sslmode=verify-full sslrootcert=/etc/portal/ca.crt passfile=/etc/portal/pgpass`.
If libpq is installed in a private location set `NEX_LIBPQ_PATH` to its
absolute library path on each server. The session pool has up to eight
connections per process, independent of the application pool.

Only authenticated users have stored sessions. Opening the page as a guest
creates no NEX cookie or server record. Starting login issues a five-minute
HttpOnly challenge cookie encrypted with AES-256-GCM and bound to the OIDC
state. Either replica can validate it. The callback clears that cookie, and
only a successful exchange of a one-use code and a verified ID token can
create a session. Cancelling login leaves no row. Both authenticated readers
and writers receive a session. Only writers with an object grant may edit.

The store keeps hashed handles and AES-256-GCM encrypted session data.
Expired rows stop authorizing requests and
are removed on subsequent logins. If you rotate the key, stop all replicas,
clear the dedicated session table and deploy the new key to all replicas
before restarting. Users must sign in again. Keep server clocks synchronized.

Concurrent requests share one refresh. A conditional update claims the
token for up to 30 seconds while the provider handles it. Other requests wait
up to 12 seconds. A failed process leaves a short-lived claim and requires
a new sign-in. Logout deletes even a pending claim, so a late refresh cannot
restore a deleted session. If the session database is unavailable, requests
fail with HTTP 503. There is no local fallback. Use the same origin behind
the load balancer and preserve the public Host.

## Offline delivery and Android

The bearer starter works with [the Android project generator](mobile.md).
Use the actual HTTPS API origin and allow the exact WebView origin with
the server's `--cors-origin` setting.

```sh
python3 -B tools/mobile_project.py demo/main.nex --nex build/nex \
  --platform android --directory build/phone --app-id dev.example.workspace \
  --name Workspace --artifact-cache build/phone-cache --api-origin https://api.example.org
(cd build/phone/android && ./gradlew :app:assembleDebug)
```

Form drafts use session storage keyed by origin, principal, record and
version. An empty draft key disables storage. The durable queue uses IndexedDB
partitioned by API origin and principal. It stores no bearer credential or
cookie. It holds one change per object and at most 128 per partition. A
network failure retains the original operation ID. Startup, foreground
network recovery and a bounded retry timer resume delivery while signed in.
Only a matching receipt removes a pending change automatically. Conflicts
and denials stay blocked until reviewed and explicitly discarded.

This is foreground synchronization. A closed app resumes after login. Local
storage can be cleared by the user or OS. Only opt in for data suitable for
local persistence. A shared browser profile cannot isolate locally stored
data from other scripts running on the same origin.

## Printing and testing

Use `ui::print_button` for the current page. For a standalone A4 PDF, run
`node report.mjs browser report.json output.pdf` after installing the locked
browser dependencies. Provide Chrome via `NEX_CHROME` or install Playwright
Chromium. The helper creates a new file, inserts strings as text in an offline
page and accepts at most 5,000 rows. Install fonts for the required scripts.

```json
{"title":"Records","columns":["ID","Title"],"rows":[["demo","Sample"]]}
```

Run these checks from a source checkout. Use absolute paths for new screenshot
directories. The first check is part of CTest. The additional checks require
a disposable PostGIS database, Chrome or Docker as indicated.

```sh
ctest --test-dir build -R '^sdk29_ui$' --output-on-failure
python3 -B tests/sdk29.py build/nex --visual "$PWD/build/ui-shots"
NEX_POSTGRES_DSN="$TEST_DSN" python3 -B tests/sdk29.py build/nex --postgis
NEX_CHROME="/Applications/Google Chrome.app/Contents/MacOS/Google Chrome" \
  node tests/sdk29_keycloak.mjs build/nex --tls
NEX_CHROME="/Applications/Google Chrome.app/Contents/MacOS/Google Chrome" \
  node tests/sdk29_keycloak.mjs build/nex --cluster
```

The visual check runs twice with separately seeded accounts and compares
four screenshots byte for byte. It writes NEW and NEW-repeat. Add
`--baseline /absolute/approved` to compare against an earlier capture as well.
The Keycloak check creates a temporary realm and two test accounts. It
requires Docker access to the temporary directory, Chrome, Node, npm and
OpenSSL for the ephemeral TLS fixture. The test runs the native server with
an empty executable search path. Omit `--tls` for the loopback-only test.
The `--cluster` test uses HTTPS, two native servers, one disposable PostgreSQL
container and a test load balancer. It checks callback routing, restart,
concurrent rotation, storage failure and logout during a delayed renewal. For visual regression
against an approved capture, use a freshly seeded test instance and run
`node visual.mjs browser http://127.0.0.1:PORT NEW BASELINE` with
`NEX_UI_TOKEN` set. The test modifies the demo record. Keep fonts, browser,
viewport and initial data identical when comparing captures.
