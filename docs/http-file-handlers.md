# Native HTTP file handlers

Import `std/http_files.nex` and build a synchronous server entry on macOS or
Linux. A file handler uses `http::Request` and `http::Response` from this module.
The regular `std/http.nex` entry keeps its original text contract.

The application defines its routes. The operator grants a prefix and a
dedicated file root. The optional FFmpeg grant enables media jobs.
[Example source](../examples/http-files/main.nex)

```sh
cd examples/http-files
nex build --target server --profile release -o ./file-server
./file-server --host 127.0.0.1 --port 8080 \
  --auth /srv/app/auth.json --database /srv/app/state.sqlite \
  --files-root /srv/app/downloads --http-files-prefix /u \
  --http-files-limit 350485760 --http-files-origin https://example.org \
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
1,073,741,824 bytes. A multipart body can contain up to 32 parts, with each
non-file field at most 64 KiB. The total multipart text field data and
URL-encoded bodies are capped at 128 KiB. Size and count violations return 413.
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

## Forms and Apache

Point Apache at the native listener and match its body limit to NEX.

```apache
ProxyRequests Off
ProxyPass /u http://127.0.0.1:8080/u nocanon
ProxyPassReverse /u http://127.0.0.1:8080/u
<Location /u>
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
the input has audio. One worker runs at a time and up to eight jobs can
wait. The supervisor limits elapsed time, CPU time and output size. Linux
caps address space at 512 MiB. On macOS it samples resident memory and
terminates a process that exceeds 512 MiB. Set the deadline in seconds
with `--http-files-media-timeout`.

## Integration test

The test can launch a temporary Apache proxy, verify a 435 MiB legacy file,
exercise browser-form HTTP requests and restart after an interrupted upload.
Set `NEX_TEST_APACHE_MODULES` if Apache's modules are in a different directory
and `NEX_TEST_FFPROBE` if ffprobe is separate from FFmpeg.

```sh
NEX_TEST_APACHE=/usr/sbin/httpd NEX_TEST_FFMPEG=/usr/bin/ffmpeg \
  ctest --test-dir build -R '^http_file_transfers$' --output-on-failure
```
