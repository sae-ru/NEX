# NEX Workboard

One language0.30 project combines a persistent browser controller, a native
HTTP server, SQLite, file export/restore and a dedicated summary Worker.
Run the example with SDK 1.0. Its installed acceptance includes this application.
The application's compiled native server and browser assets run without an LLM.

Copy this directory to your own workspace. Keep `.nex` build/graph state and
the private `var` directory out of Git; commit the `.nex` sources, `nex.json`,
this `.gitignore` and any custom `web` assets. Run from the copied directory:

```sh
nex check client.nex --json
nex check server.nex --json
nex test client.nex --target web --json
nex build client.nex --target web --profile release --json
nex build server.nex --target server --profile release --json
mkdir -p var/exports
nex token --user demo --auth var/auth.json --json
```

Use the executable and browser `dist` paths reported by the two builds:

```sh
SERVER --auth "$PWD/var/auth.json" --database "$PWD/var/workboard.sqlite" \
  --files-root "$PWD/var/exports" --files-write 1 --static DIST --port 8080
```

Open `http://127.0.0.1:8080`, enter the generated token, add a task and mark it
complete. **Calculate summary** sends copied items to a separate browser Worker;
its result counts Unicode scalars. **Export file** writes a per-user JSON file;
**Restore export** replaces that user's database snapshot from the file.
Restarting the server or reloading the page preserves saved tasks. Sign in again
after a reload: the example deliberately keeps the bearer token only in memory.

The model supports up to500 tasks of1..2000 scalars. IDs are consecutive; imported
snapshots are checked against the same model. File names encode the authenticated
principal's UTF-8 bytes, with a96-byte principal limit for export/restore.
Existing1MiB JSON/storage/file limits also apply; not every combination of the
item-count and text-length upper bounds fits in one snapshot.
SQLite transactions and file publication are separate: exporting a file does
not become part of a database rollback. Restore is an explicit replacement,
not a merge. The SQLite example has no registration, collaborative editing or
detached server job queue. The server's child task joins before its HTTP response; the
browser Worker is the independently running background computation.

## Build, run and test in VS Code

Start with `server.nex` for the HTTP routes and `model.nex` for snapshot
validation. The browser actions and summary Worker are in `client.nex`.
Both the SQLite entry point in `server.nex` and the PostgreSQL entry point
in `server_postgres.nex` use `handle_with_storage` for the item and export
routes. The two entry points supply their own read and write operations.

Open this directory as a trusted VS Code workspace after
[installing NEX Language Tools](../../editor/vscode/README.md#install-the-extension).

1. Run **NEX: Build Project**, choose `debug` or `release`, then **Server and Web**.
2. Run **NEX: Run Project**. VS Code launches the built SQLite server with
   the built browser assets and opens Workboard in the default browser.
3. Run **NEX: Copy Development Token**, or click **Copy Login Token** on the
   startup notification. Paste the token in Workboard and sign in.
4. Run **NEX: Stop Project** when finished.

The development database and exported files live in VS Code workspace
storage and survive server restarts. Each launch issues a new token.
**NEX Build** lists the executable and the web `dist` directory.
**NEX Run** shows the local URL and server logs.

Run **Tasks: Run Test Task** to check the filenames used by `/api/export`
and `/api/restore`. The same check runs in the terminal:

```sh
nex test server.nex --symbol workboard::server_app::principal_export_names --json
```

## Optional PostgreSQL storage

From the example copy, install both pinned packages from the HTTPS root of
an exported registry:

```sh
nex dep add workboard_pg@0.1.0 --registry "$REGISTRY"
nex dep add workboard_jobs@0.1.0 --registry "$REGISTRY"
```

A local source-directory registry also works. Place each package from
`packages/` in `REGISTRY/NAME/0.1.0/` and set `REGISTRY` to its directory.
Keep the project manifest and package pins with the project. To pin the
deployable server specifically, run `nex lock server_postgres.nex --json`.

Point `NEX_POSTGRES_DSN` at a dedicated application database with a compatible
`libpq` installed. Run `nex check postgres_migrate.nex --json` and
`nex run postgres_migrate.nex`, then build `server_postgres.nex` using the same
`--target server --profile release` and launch options as above. HTTP
authentication still uses the operator's bearer-token file. The storage package
uses the authenticated principal as its key and checks the previously read
snapshot on updates. A concurrent change returns `409 snapshot_changed`, and
the client can refresh before retrying. The host's SQLite path remains required
by the native HTTP host; Workboard state in this mode goes to PostgreSQL.

A POST to `/api/jobs` queues a summary of the current snapshot. An authenticated
GET lists up to 20 recent jobs for the current user. Schedule
`nex run postgres_worker.nex` on a development installation or compile the
worker and schedule its binary in production. Each invocation processes at
most one job. An unfinished attempt is eligible again after its lease expires.
The database commits the result only for the current, live lease; the worker
must keep computation free of external side effects. After five expired
attempts the next worker marks the job failed.

Run the PostgreSQL fixture against a dedicated test database with
`NEX_WORKBOARD_TEST_DSN` set. An optional `--previous-server PATH` uses a built
PostgreSQL server from before the queue migration to exercise the upgrade and
rollback while preserving the same stored items.

```sh
python3 tests/workboard_postgres.py /absolute/path/to/nex --output /new/output
```

### Run the PostgreSQL server from VS Code

Open a copy of this directory with the NEX editor extension installed and
configured to use the same SDK as the shell. Restore the pinned dependencies,
apply the migrations, and generate the operator auth file with `nex token`.
Keep the auth file and database in a local `var/` directory.

Add a NEX launch configuration to `.vscode/launch.json` and select it
in Run and Debug.

```json
{
  "type": "nex",
  "request": "launch",
  "name": "Debug Workboard",
  "source": "${workspaceFolder}/server_postgres.nex",
  "cwd": "${workspaceFolder}",
  "target": "server",
  "args": ["--auth", "var/auth.json", "--database", "var/http.sqlite", "--port", "8080"]
}
```

Start VS Code from a shell that has the application's `NEX_POSTGRES_DSN`.
In CI, check the migration format with `nex fmt postgres_migrate.nex --check`.
Run the storage fixture against a disposable database with
`--previous-server PATH` to check update and rollback. Use
`tests/workboard_latency.py` for the load and trace exercise on Linux;
it stages its own project, injects a reproducible slow query, verifies the
linked source and test, and runs the packaged repair.

For browser sign-in through an OIDC provider and S3-compatible attachments,
run the optional [Workboard gateway](gateway/README.md).

Client state contains typed cells retained by one application owner. Published
views and outgoing commands are copied values. Each event carries its outgoing
command batch, so ordinary edits do not resend a previous request. Responses
are matched to the pending request/job; sign-out clears those identities and
cancels outstanding work. Server/database/filesystem code stays outside the
client's reachable browser graph.

Run the retained integration fixture from a source checkout:

```sh
python3 tests/workboard_application.py /absolute/path/to/nex --output /new/output
```

It checks native Debug/Release HTTP behavior, actual database restart and file
contents, generated TypeScript execution and a production web build. Actual
browser UI interaction and portable SDK/platform qualification are separate
evidence scopes.

По-русски: это один прикладной проект, объединяющий интерфейс, сервер, SQLite,
файлы и фоновый Worker. Исходники и манифест кладите в Git; `.nex/` и `var/` —
локальные данные. Токен вводится после каждой загрузки страницы. Экспорт
сохраняет файл, восстановление явно заменяет сохранённый список. Серверная
задача завершается в пределах запроса; Worker считает сводку отдельно от UI.
