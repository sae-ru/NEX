# Native HTTP file handlers

Import `std/http_files.nex` and build a native server entry on macOS or
Linux. A file handler uses `http::Request` and `http::Response` from this module.
The regular `std/http.nex` entry keeps its original text contract.

A file handler can declare the `task` effect and use structured tasks,
streaming file operations or asynchronous SQL. Configure the application
database with `NEX_SQLITE_DATABASE` or the [PostgreSQL grant](stdlib-application.md#sqlite-and-postgresql)
alongside the file catalog database. Tasks inherit the HTTP request deadline
and disconnect cancellation. The runtime joins their physical work and
releases the request scopes before finishing the response. Returning a file
action still streams from an open file with HEAD and Range support.

The application defines its routes. The operator grants a prefix and a
dedicated file root. The optional FFmpeg grant enables media jobs.
[Example source](../examples/http-files/main.nex)

```sh
cd examples/http-files
nex build --target server --profile release -o ./file-server
./file-server --host 127.0.0.1 --port 8080 \
  --auth /srv/app/auth.json --database /srv/app/state.sqlite \
  --files-root /srv/app/downloads --http-files-prefix /files \
  --http-files-limit 350485760 --http-files-origin https://example.org \
  --http-files-guest-collection /files/shared \
  --http-files-ffmpeg /usr/bin/ffmpeg
```

The root must exist, be writable by the server and contain only files it may
serve. Keep it separate from the static root, database and credentials.
Source code can read files through the grant. Use `--files-write 1` if trusted
application code also needs direct filesystem writes. Use the runtime's
publication operations to preserve the file catalog.

## Uploads and downloads

POST accepts `application/octet-stream`, `multipart/form-data` and
`application/x-www-form-urlencoded`. The request limit defaults to 350,485,760
bytes, including multipart overhead. `--http-files-limit` accepts 1 through
1,073,741,824 bytes. A multipart body can contain 32 files plus 64 non-file
fields. Each text field is at most 64 KiB and their combined limit is 128 KiB.
URL-encoded forms allow up to 116 fields within 128 KiB. Size and count
violations return 413.
The network inactivity limit is five seconds, and
`--http-files-timeout-ms` controls the transfer deadline (five minutes by
default). The handler executes after the host finishes receiving the body
in bounded chunks.

For file uploads, `request.parts` supplies metadata, an ID and the
`staged_path` relative to the file root. A URL-encoded form populates
`request.fields` without file parts. A non-file multipart part has an empty
ID, and an octet-stream body has one file part with an empty field and name.
Use `file_open_read`, `file_read` and `file_close` to inspect staged bytes.
A plain response discards the upload. Return `http::publish` to publish
the file parts together, or `http::publish_and_redirect` for a form.
Interrupted requests and handler failures clean up their temporary files.

`http::download(id, type)` sends a published object.
`http::download_legacy(name, type)` opens one regular file by its existing
name directly inside the root, without traversing subdirectories. Put
existing flat files in the root and map their old URL prefix in the
application. Both responses support GET, HEAD and single closed, open-ended
and suffix byte ranges. Unsatisfiable ranges return 416 with the file size.
Other range units, multiple ranges and `If-Range` fall back to a full response.
File responses include UTF-8 attachment names. An authenticated owner can
return `http::remove` for DELETE or `http::remove_and_redirect` for POST.
Already-open downloads can finish after the deletion.

Use `http::remove_many(ids)` for a selection of up to 100 IDs or
`http::remove_many_and_redirect(ids, location)` for a browser form. If an
ID is unavailable to the caller, the whole selection stays visible. All
selected catalog rows are removed in one SQLite transaction. Disk cleanup
follows the commit and resumes on restart. A confirmation form should pass
the displayed IDs so that files arriving later are retained.

## SQLite catalog and recovery

The dedicated catalog tables in `--database` store ID, owner, original name,
size, SHA-256 and media type. SHA-256 is computed as upload bytes arrive.
The runtime syncs the files and their directory before one SQLite transaction
makes every file in the batch visible. Deletion removes the catalog row
before unlinking the data. Application `store_*` calls have their own
transaction.

Startup locks the root and reconciles catalog entries and files. It removes
uncommitted temporary files, finishes interrupted deletions, and drops
entries for missing files. Existing ready uploads with generated IDs are
imported once. Files addressed by legacy names remain outside reconciliation.
Back up the file root and its SQLite database together. The root retains its
catalog identity and refuses to open with an unrelated empty database.
Recovery has been exercised by killing the server process during an upload.

GET and HEAD can read up to 100 entries for the authenticated user from
`request.objects`, ordered by ID. Use `?after=<last-id>` for the next page.
Anonymous requests get an empty list and can use any downloads the
application chooses to expose.

To expose a public catalog, return `http::public_catalog()` from an
application-selected GET or HEAD route. Each page contains up to 100 objects
with ID, name, size in bytes and content type. Use the last ID as `?after=`.
`http::publish_public` and `http::publish_public_and_redirect` publish both
the files and their public listing. An authenticated owner can call
`http::set_public(id, visible)` to change an existing object's visibility.
`http::download_public(id)` applies the same visibility policy to downloads.
Objects published through `http::publish` start private.

A handler that renders HTML or its own API response can query the same catalog
inside a server function with the `db` effect. Each `PublicObject` has
`id`, `name`, `content_type` and `size` (an `i64` byte count).

- `http::public_objects("")` reads the first page. Pass the last entry's
  ID to fetch up to 100 entries after it, in ascending ID order.
- `http::public_by_id(id)` returns the metadata for one public file.
- `http::public_by_name(name)` matches the exact display name, including
  case and Unicode. Duplicate names return the public entry with the
  smallest ID. Resolve the name through the catalog and pass the returned
  ID to `http::download_public` so visibility is checked when opening.
  Both lookup functions return `NOT_FOUND` for missing or private files.

Use `http::respond_bytes(status, body, content_type)` for an ordinary HTTP
response containing up to 1 MiB of bytes, such as a generated icon or
thumbnail. HEAD sends the metadata without a body. Use the streaming
download helpers for stored files and `http::send_bytes` for WebSocket
replies.

## Forms and Apache

Point Apache at the native listener and match its body limit to NEX.

```apache
ProxyRequests Off
ProxyPass /files http://127.0.0.1:8080/files nocanon
ProxyPassReverse /files http://127.0.0.1:8080/files
<Location /files>
    LimitRequestBody 350485760
</Location>
```

Scripts can use an existing NEX Bearer token for mutations. To support
browser forms, set `--http-files-origin` to the exact public origin. A GET
route can use `http::sign_in(location)` to request Basic login with the NEX
username and token as the password. The runtime issues an opaque, one-hour
session cookie with HttpOnly, SameSite=Lax, prefix-scoped Path and Secure
when the public origin uses HTTPS. Use HTTPS between the browser and Apache.

Render `request.csrf` in a hidden field called `_csrf`. The runtime checks
it and the configured Origin for browser mutations. A same-origin script
can also send `X-CSRF-Token`. Sessions live in memory and require signing in
again after a restart. The application sees selected lowercase headers,
parsed cookies and form fields as lists of pairs. Use
`http::field(pairs, name)` to read a value. The Authorization header and
reserved session cookie stay private to the runtime. Use `http::with_cookie`
to set an application cookie. Redirect helpers issue status 303 and a
validated Location under the configured prefix.

## Passwordless file forms

To allow one exact route to list, upload and delete shared guest files,
set `--http-files-guest-collection /files/shared` and the exact external
`--http-files-origin`. Any visitor who can reach that route can start a
guest session. GET exposes the guest page through `request.objects`
(`?after=` works for subsequent pages) and provides `request.csrf` for
the forms. POST requires the route's session cookie, the configured
Origin and the CSRF token. It can publish uploads or remove selected
guest IDs. Account-owned files are outside that collection.

For a bulk confirmation, include the IDs actually shown in the form and
pass those submitted IDs to `http::remove_many` or
`http::remove_many_and_redirect`. The runtime validates all IDs against
the collection before deleting the selection atomically. Files uploaded
after the confirmation page was generated are outside that selection.

Set `--http-files-guest-upload` to one exact route beneath the file prefix.
GET issues a route-scoped guest session. POST requires that session,
its CSRF token and the configured external Origin. The NEX handler receives
the token and renders the form. The guest session can publish uploads into
the shared guest collection and the application chooses their visibility.

For deletion from the shared collection, set a distinct
`--http-files-manage` route. Pass `--http-files-link-digest` the absolute
path of a private file containing the lowercase SHA-256 hash of a 32-byte
hex secret. Prepare the digest before starting the server.

```sh
umask 077
nex_file_link=$(openssl rand -hex 32)
printf '%s' "$nex_file_link" | openssl dgst -sha256 -r | cut -d' ' -f1 > /absolute/private/file-link.sha256
printf 'https://example.org/files/manage#%s\n' "$nex_file_link"
unset nex_file_link
```

For that URL use `--http-files-prefix /files`,
`--http-files-origin https://example.org`, `--http-files-guest-upload /files/upload`,
`--http-files-manage /files/manage` and
`--http-files-link-digest /absolute/private/file-link.sha256`.

The browser exchanges the fragment secret over a same-origin POST for
an hour-long, route-scoped cookie. The bootstrap page removes the fragment
before sending the POST. Keep the link and the `X-NEX-File-Link` request
header private. Replace the digest and restart the server to revoke the link
and its sessions. The checked management handler gets the shared page and
its CSRF token. Deletion uses POST. Account-owned files are in separate
collections.

## FFmpeg jobs

With the `--http-files-ffmpeg` grant, a POST can queue
`http::thumbnail(id)` or `http::transcode(id)` for a file owned by its
authenticated caller. It receives 202 and a job ID. GET can read
`request.jobs` for that owner and look up the generated file's ID when a
job completes. Generated files use the same catalog and download API.
The pending queue and job status live in memory.

The runtime supplies an absolute executable, fixed arguments and two
authorized file descriptors without a shell. FFmpeg needs the `fd`
protocol and the selected demuxers and encoders. The current profiles
produce a JPEG thumbnail or an MP4 with MPEG-4 video and AAC audio when
the input has audio. `http::transcode_video(id)` selects a browser profile
with H.264, `yuv420p`, optional AAC audio and `faststart`. It requires an
FFmpeg build with `libx264` and the `pad` filter.
`http::transcode_audio(id)` produces AAC in an audio-only M4A with
`faststart`. It supports WAV, FLAC, MP3, Ogg, AAC and M4A inputs when the
configured FFmpeg supplies their demuxers and decoders. Both profiles
finish a seekable output in the private staging directory before publication.
[FFmpeg MP4 muxer documentation](https://ffmpeg.org/ffmpeg-formats.html)

Use `http::play_media(id)` with an application-authorized route or
`http::play_public_media(id)` to require public visibility. These operations
serve supported media inline with `HEAD` and single byte ranges.

For public playback the SDK checks MP3 and MP4 headers on the opened file.
Files stored with an empty MIME type or `application/octet-stream` can be
served as `audio/mpeg` or `video/mp4` based on their contents. Existing
records are checked at request time. Unsupported or unconfirmed formats
return `415`.

For an application-selected public video route, return
`http::prepare_public_video(id)`. An MP4 with a recognized header plays
directly. Public AVI and MKV sources use the browser-video FFmpeg profile
and its cached `video/mp4` result.

Return `http::public_thumbnail(id)` from a public thumbnail route. The SDK
checks JPEG and GIF headers and streams those images directly using
`image/jpeg` and `image/gif`. AVI, MKV and MP4 use the JPEG thumbnail
profile, with one queued job and cached result per source. The source
can have both a thumbnail and a prepared video.

While a conversion is pending, GET returns `202 Accepted`,
`Retry-After: 2` and the shared job ID. HEAD checks readiness without
starting a job. A failed conversion returns `422` while the attempt remains
in the bounded job history. Poll the route before assigning the video URL
to the player.

Completed conversions survive server restarts. Opening the output and
publishing a conversion both require the source to be public. A private or
deleted source returns `404`. Deleting the source removes both cached
variants, and startup recovery finishes an interrupted deletion.

One worker runs at a time and up to eight jobs can
wait. The supervisor limits elapsed time, CPU time and output size. Linux
caps address space at 512 MiB. On macOS it samples resident memory and
terminates a process that exceeds 512 MiB. Set the deadline in seconds
with `--http-files-media-timeout`.

## Integration test

The test can launch a temporary Apache proxy, verify a 435 MiB legacy file,
exercise browser-form HTTP requests and restart after interrupted upload and
deletion. With Playwright and FFmpeg, it also checks the guest forms in Chrome,
converts AVI, MKV and WAV, and verifies playback and seeking. The suite also
checks filtering and pagination in the typed public catalog, binary GET and
HEAD responses, guest selection deletion, and reuse of converted public
videos after restart.
Set `NEX_TEST_APACHE_MODULES` if Apache's modules are in a different directory
and `NEX_TEST_FFPROBE` if ffprobe is separate from FFmpeg.

```sh
NEX_TEST_APACHE=/usr/sbin/httpd NEX_TEST_FFMPEG=/usr/bin/ffmpeg \
  NEX_TEST_PLAYWRIGHT=/absolute/path/to/playwright \
  ctest --test-dir build -R '^http_file_transfers$' --output-on-failure
```

Set `NEX_TEST_CHROME` to the Google Chrome executable to test that installation.
Set `NEX_TEST_FULL_UPLOAD_LIMIT=1` to also upload at the 350,485,760-byte
default limit and check rejection one byte above it through Apache.
