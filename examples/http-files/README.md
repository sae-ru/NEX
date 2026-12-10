# HTTP file server

Start at `handle` in `main.nex` to see how requests select a route.
`receive` publishes staged uploads. `collection_page` lists public files.
The compatibility route `/files/dl/<name>` returns a legacy download
response. The native HTTP runtime resolves that response and handles
`HEAD` and byte ranges when it serves the file.

Open this directory as a trusted VS Code workspace with NEX Language Tools.
**Tasks: Run Test Task** runs the legacy route test. It checks that the
handler passes the requested name to the download response. To run it in
the terminal:

```sh
nex test main.nex --symbol upload_example::legacy_download_route --json
```

For a full server test, `tests/http_file_transfers.py` in the NEX
repository exercises multipart uploads and downloads over HTTP.
