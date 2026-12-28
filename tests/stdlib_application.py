"""Exercise the application SDK through real project entry points."""
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time
import unittest


NEX = Path(sys.argv.pop(1)).resolve()
LANGUAGE = {"schema": "nex.project/1", "language": "0.30", "entry": "main.nex"}


class ApplicationSDK(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory(prefix="nex-stdlib-application-")
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.write("nex.json", json.dumps(LANGUAGE))

    def write(self, name, content):
        path = self.root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(content, encoding="utf-8")
        return path

    def run_program(self, *args, expected=0, input_data=b"", env=None):
        result = subprocess.run([NEX, *args], cwd=self.root, input=input_data,
                                capture_output=True, env={**os.environ, **(env or {})}, timeout=180)
        self.assertEqual(result.returncode, expected, (result.stdout, result.stderr))
        return result

    def test_console_and_file_operations(self):
        self.write("main.nex", """
module command;
import "std/cli.nex" as cli;
import "std/fs.nex" as fs;
server fn main() -> unit !{io,fs} {
  let args: list<str> = unwrap(cli::args());
  let schema: list<cli::Flag> = [cli::Flag("--format", cli::Mode::Value()), cli::Flag("--quiet", cli::Mode::Switch())];
  let parsed: cli::Parsed = unwrap(cli::parse(args, schema));
  assert(parsed.options[0].value == "я");
  assert(parsed.options[1].name == "--quiet");
  assert(parsed.positional == ["in.txt", "--literal"]);
  assert(error_code(cli::parse(["--format"], schema)) == "E_CLI_FLAG");
  assert(unwrap(fs::mkdir("scratch")));
  assert(!unwrap(fs::mkdir("scratch")));
  let temporary: str = unwrap(fs::temp_file("scratch"));
  assert(unwrap(fs::stat(temporary)).size == 0);
  let payload: bytes = unwrap(cli::read_stdin(65536));
  assert(unwrap(file_write_bytes(temporary, payload)));
  assert(error_code(fs::remove_dir("scratch")) == "E_DIRECTORY_NOT_EMPTY");
  assert(unwrap(fs::rename(temporary, "scratch/renamed")));
  assert(!unwrap(fs::remove_file(temporary)));
  let second: str = unwrap(fs::temp_file("scratch"));
  assert(error_code(fs::rename(second, "scratch/renamed")) == "E_FILE_EXISTS");
  assert(unwrap(fs::remove_file(second)));
  let saved: bytes = unwrap(file_read_bytes("scratch/renamed"));
  assert(unwrap(fs::remove_file("scratch/renamed")));
  assert(unwrap(fs::remove_dir("scratch")));
  assert(!unwrap(fs::remove_dir("scratch")));
  assert(unwrap(cli::write_stdout(saved)) == len(payload));
  assert(unwrap(cli::write_stderr(utf8_bytes("stderr"))) == 6);
}
""")
        build = json.loads(self.run_program("build", "--json").stdout)
        payload = b"line\r\n\xff\x00"
        root = self.root / "sandbox"
        root.mkdir()
        result = subprocess.run([build["executable"], "in.txt", "--format=я", "--quiet", "--", "--literal"],
                                input=payload, cwd=self.root, capture_output=True, timeout=30,
                                env={**os.environ, "NEX_FILES_ROOT": str(root), "NEX_FILES_WRITE": "1"})
        self.assertEqual((result.returncode, result.stdout, result.stderr), (0, payload, b"stderr"))
        self.assertEqual(list(root.iterdir()), [])

    def test_option_numbers_and_buffer(self):
        self.write("main.nex", """
module numbers;
import "std/option.nex" as opt;
import "std/float_math.nex" as math;
import "std/float32.nex" as f32;
import "std/integers.nex" as ints;
import "std/buffer.nex" as buffer;
fn main() -> unit !{io,state} {
  let val: opt::Option<i64> = opt::Option::Some(10);
  assert(opt::value_or(opt::map(val, fn(x: i64) -> i64 { return x + 1; }), 0) == 11);
  assert(opt::value_or(opt::Option<i64>::None(), 7) == 7);
  assert(unwrap(math::sqrt(81.0)) == 9.0);
  assert(unwrap(math::sin(0.0)) == 0.0);
  assert(unwrap(math::log(1.0)) == 0.0);
  assert(error_code(math::sqrt(-2.0)) == "E_FLOAT_RANGE");
  let narrow: f32::F32 = unwrap(f32::from_f64(16777217.0));
  assert(unwrap(f32::to_f64(narrow)) == 16777216.0);
  assert(error_code(ints::multiply(ints::Width::U32(), 4294967295, 4294967295)) == "E_RANGE");
  let max: ints::U64 = unwrap(ints::parse_u64("18446744073709551615"));
  assert(unwrap(ints::format_u64(max)) == "18446744073709551615");
  assert(error_code(ints::add_u64(max, ints::U64(0, 1))) == "E_RANGE");
  let handle: buffer::Buffer = unwrap(buffer::allocate(3));
  let alias: buffer::Buffer = handle;
  assert(unwrap(buffer::at(handle, 1)) == 0);
  assert(unwrap(buffer::put(alias, 1, 255)));
  assert(unwrap(buffer::at(handle, 1)) == 255);
  assert(error_code(buffer::put(alias, 1, 256)) == "E_RANGE");
  assert(unwrap(buffer::freeze(handle)) == unwrap(bytes([0, 255, 0])));
  assert(error_code(buffer::put(alias, 1, 7)) == "E_BUFFER_CLOSED");
  assert(error_code(buffer::allocate(-1)) == "E_BUFFER_LIMIT");
  print("numbers-ok");
}
""")
        for case in ["eval", "run"]:
            result = self.run_program(case, "--json")
            self.assertEqual(json.loads(result.stdout)["stdout"], "numbers-ok\n")
        node = os.environ.get("NEX_NODE") or shutil.which("node")
        if node:
            self.run_program("emit", "--kind", "typescript", "--directory", "ts", "--json")
            self.write("ts/package.json", '{"type":"module"}')
            entry = self.write("ts/verify.mjs", "import {entry} from './program.ts'; await entry();\n")
            result = subprocess.run([node, "--experimental-strip-types", entry], capture_output=True, timeout=60)
            self.assertEqual((result.returncode, result.stdout), (0, b"numbers-ok\n"), result.stderr)
            tsc = os.environ.get("NEX_TSC")
            if tsc:
                subprocess.run([tsc, "--noEmit", "--strict", "--target", "ES2022", "--module", "NodeNext",
                                "--allowImportingTsExtensions", str(self.root / "ts/program.ts")], check=True, timeout=60)

    def test_exact_dependencies(self):
        self.write("main.nex", """
module consumer;
import "rate/value.nex" as rate;
fn main() -> i64 { return rate::value(); }
""")
        self.write("registry/unit/1.0.0/nex-package.json",
                   '{"schema":"nex.package/1","name":"unit","version":"1.0.0"}')
        self.write("registry/unit/1.0.0/value.nex", "module unit_pkg; pub fn count() -> i64 { return 42; }")
        self.write("registry/rate/2.1.0/nex-package.json",
                   '{"schema":"nex.package/1","name":"rate","version":"2.1.0","dependencies":{"unit":"1.0.0"}}')
        source = self.write("registry/rate/2.1.0/value.nex",
                            'module rate; import "unit/value.nex" as unit_value; pub fn value() -> i64 { return unit_value::count(); }')
        added = json.loads(self.run_program("dep", "add", "rate@2.1.0", "--registry", "registry", "--json").stdout)
        self.assertEqual(sorted(added["packages"]), ["rate", "unit"])
        self.run_program("dep", "--kind", "verify")
        self.run_program("check", "--json")
        self.run_program("lock", "--json")
        self.run_program("check", "--json")
        manifest = (self.root / "nex.json").read_bytes()
        shutil.rmtree(self.root / "vendor")
        self.run_program("dep", "--kind", "restore", "--registry", "registry")
        self.assertEqual((self.root / "nex.json").read_bytes(), manifest)
        self.run_program("dep", "--kind", "verify")
        self.run_program("check", "--json")
        shutil.rmtree(self.root / "vendor")
        source.write_text("module changed;", encoding="utf8")
        denied = json.loads(self.run_program("dep", "--kind", "restore", "--registry", "registry", "--json", expected=1).stdout)
        self.assertFalse(denied["ok"])
        self.assertEqual((self.root / "nex.json").read_bytes(), manifest)

    def test_bundled_versioned_packages(self):
        self.write("main.nex", """
module consumer;
import "nex_s3/objects.nex" as objects;
import "nex_valkey/kv.nex" as cache;
import "nex_jetstream/queue.nex" as queue;
fn main() -> i64 { return 0; }
""")
        registry = Path(__file__).resolve().parents[1] / "registry"
        for package in ("nex_s3", "nex_valkey", "nex_jetstream"):
            self.run_program("dep", "add", package + "@0.1.0", "--registry", str(registry))
        self.run_program("check", "--json")
        manifest = (self.root / "nex.json").read_bytes()
        libraries = json.loads(manifest)["libraries"]
        self.run_program("test", str(Path(libraries["nex_s3"]) / "objects.nex"), "--json")
        self.run_program("test", str(Path(libraries["nex_valkey"]) / "kv.nex"), "--json")
        shutil.rmtree(self.root / "vendor")
        self.run_program("dep", "restore", "--registry", str(registry))
        self.assertEqual((self.root / "nex.json").read_bytes(), manifest)
        self.run_program("dep", "verify")
        self.run_program("check", "--json")

    def test_sqlite_parameters_rows_and_migration(self):
        program = """
module ledger;
import "std/sql.nex" as sql;
struct Invoice { name: str; amount: i64; paid: bool; }
fn decode(row: list<sql::Column>) -> result<Invoice> {
  let name: str = sql::text(row, "name")?;
  let amount: i64 = sql::integer(row, "amount")?;
  let paid: bool = sql::boolean(row, "paid")?;
  return ok(Invoice(name, amount, paid));
}
server fn main() -> unit !{db,io} {
  let definition: list<str> = ["CREATE TABLE invoices(name TEXT PRIMARY KEY, amount INTEGER NOT NULL, paid INTEGER, raw BLOB, nullable TEXT)"];
  assert(unwrap(sql::sqlite_migrate(1, definition)));
  assert(!unwrap(sql::sqlite_migrate(1, definition)));
  assert(error_code(sql::sqlite_migrate(1, ["CREATE TABLE renamed(n INTEGER)"])) == "E_SQL_MIGRATION");
  assert(!is_ok(sql::sqlite_migrate(2, ["CREATE TABLE probe(id INTEGER)", "INSERT INTO missing VALUES (1)"])));
  assert(unwrap(sql::sqlite_migrate(2, ["CREATE TABLE probe(id INTEGER)"])));
  let key: str = "O'Brien";
  let record: list<sql::Value> = [sql::Value::Text(key), sql::Value::Integer(9223372036854775807),
      sql::Value::Boolean(true), sql::Value::Blob(unwrap(bytes([0,255]))), sql::Value::Null()];
  assert(unwrap(sql::sqlite_execute("INSERT INTO invoices VALUES(?,?,?,?,?)", record)) == 1);
  assert(error_code(sql::sqlite_query("SELECT 1; SELECT 2", [])) == "E_SQL_STATEMENT");
  assert(error_code(sql::sqlite_query("SELECT ?", [])) == "E_SQL_PARAM");
  let result: list<list<sql::Column>> = unwrap(sql::sqlite_query("SELECT name,amount,paid,raw,nullable FROM invoices WHERE name=?", [sql::Value::Text(key)]));
  assert(unwrap(sql::decode_rows(result, decode))[0] == Invoice(key, 9223372036854775807, true));
  assert(unwrap(sql::blob(result[0], "raw")) == unwrap(bytes([0,255])));
  assert(unwrap(sql::is_null(result[0], "nullable")));
  print("sql-ok");
}
"""
        self.write("main.nex", program)
        for mode in ["eval", "run"]:
            env = {"NEX_SQLITE_DATABASE": str(self.root / (mode + ".db"))}
            result = self.run_program(mode, "--json", env=env)
            self.assertEqual(json.loads(result.stdout)["stdout"], "sql-ok\n")

    def test_async_sqlite_query_deadline_and_cancellation(self):
        self.write("main.nex", """
module query;
import "std/async_io.nex" as io;
import "std/sql.nex" as sql;
server fn main() -> unit !{task,db,throw} {
  let rows: list<list<sql::Column>> = with_tasks(2, server fn(scope: task_scope) -> list<list<sql::Column>> !{task,db,throw} {
    let fast: task<result<list<list<sql::Column>>>> = task_spawn(scope, server fn() -> result<list<list<sql::Column>>> !{task,db} {
      return io::query(io::Database::SQLite(), "SELECT ? AS answer", [sql::Value::Integer(42)], 2000);
    });
    let slow: task<result<list<list<sql::Column>>>> = task_spawn(scope, server fn() -> result<list<list<sql::Column>>> !{task,db} {
      return io::query(io::Database::SQLite(), "WITH RECURSIVE n(x) AS (VALUES(1) UNION ALL SELECT x+1 FROM n WHERE x<50000000) SELECT sum(x) FROM n", [], 25);
    });
    let outcome: list<list<sql::Column>> = unwrap(task_wait(fast));
    assert(error_code(task_wait(slow)) == "E_SQL_TIMEOUT");
    let ready: channel<bool> = channel_new<bool>(scope, 0);
    let pending: task<result<list<list<sql::Column>>>> = task_spawn(scope, server fn() -> result<list<list<sql::Column>>> !{task,db} {
      assert(task_send(ready, true));
      return io::query(io::Database::SQLite(), "WITH RECURSIVE n(x) AS (VALUES(1) UNION ALL SELECT x+1 FROM n WHERE x<100000000) SELECT sum(x) FROM n", [], 3000);
    });
    assert(unwrap(task_recv(ready)));
    task_yield();
    assert(task_cancel(pending));
    return outcome;
  });
  assert(unwrap(sql::integer(rows[0], "answer")) == 42);
}
""")
        env = {"NEX_SQLITE_DATABASE": str(self.root / "async.db")}
        for mode in ["eval", "run"]:
            self.run_program(mode, "--json", env=env)

    def test_postgres_parameters_and_task_query(self):
        configuration = os.environ.get("NEX_PG_TEST_DSN")
        if not configuration:
            self.skipTest("isolated PostgreSQL test DSN was not supplied")
        template = """
module pg;
import "std/async_io.nex" as io;
import "std/sql.nex" as sql;
server fn main() -> unit !{task,db,throw} {
  unwrap(sql::postgres_execute("CREATE SCHEMA @SCHEMA@", []));
  let migration: list<str> = ["CREATE TABLE @SCHEMA@.invoice(title text, amount bigint, paid bool, raw bytea, rate double precision)"];
  assert(unwrap(sql::postgres_migrate(@VERSION@, migration)));
  assert(!unwrap(sql::postgres_migrate(@VERSION@, migration)));
  let vals: list<sql::Value> = [sql::Value::Text("O'Brien"), sql::Value::Integer(9223372036854775807),
      sql::Value::Boolean(true), sql::Value::Blob(unwrap(bytes([0,255]))), sql::Value::Real(1.5)];
  assert(unwrap(sql::postgres_execute("INSERT INTO @SCHEMA@.invoice VALUES($1,$2,$3,$4,$5)", vals)) == 1);
  let rows: list<list<sql::Column>> = with_tasks(1, server fn(scope: task_scope) -> list<list<sql::Column>> !{task,db,throw} {
    let query: task<result<list<list<sql::Column>>>> = task_spawn(scope, server fn() -> result<list<list<sql::Column>>> !{task,db} {
      return io::query(io::Database::PostgreSQL(), "SELECT * FROM @SCHEMA@.invoice", [], 2500);
    });
    let slow: result<list<list<sql::Column>>> = io::query(io::Database::PostgreSQL(), "SELECT pg_sleep(1)", [], 100);
    assert(error_code(slow) == "E_SQL_TIMEOUT" || error_code(slow) == "E_SQL_CANCELLED");
    return unwrap(task_wait(query));
  });
  assert(unwrap(sql::text(rows[0], "title")) == "O'Brien");
  assert(unwrap(sql::integer(rows[0], "amount")) == 9223372036854775807);
  assert(unwrap(sql::boolean(rows[0], "paid")));
  assert(unwrap(sql::blob(rows[0], "raw")) == unwrap(bytes([0,255])));
  assert(unwrap(sql::real(rows[0], "rate")) == 1.5);
  let floats: list<list<sql::Column>> = unwrap(sql::postgres_query(
      "SELECT '-1.25'::real AS single, '1.5e100'::double precision AS scientific", []));
  assert(unwrap(sql::real(floats[0], "single")) == -1.25);
  assert(unwrap(sql::real(floats[0], "scientific")) > 1.0);
  assert(error_code(sql::postgres_query("SELECT 'Infinity'::double precision", [])) == "E_SQL_TYPE");
}
"""
        # Other SDK examples may already have applied migrations 1 and 2.
        # Use fresh names and increasing versions as in sql_resource_workload.
        for version, mode in enumerate(["eval", "run"], time.time_ns()):
            source = template.replace("@SCHEMA@", f"test_{mode}_{version}").replace("@VERSION@", str(version))
            self.write("main.nex", source)
            self.run_program(mode, "--json", env={"NEX_POSTGRES_DSN": configuration,
                                                  "NEX_POSTGRES_POOL_SIZE": "2"})

    def sql_resource_workload(self, postgres):
        dsn = os.environ.get("NEX_PG_TEST_DSN")
        if postgres and not dsn:
            self.skipTest("isolated PostgreSQL test DSN was not supplied")
        template = """
module pooled_sql;
import "std/sql.nex" as sql;

server fn verify_pool(engine: sql::Database) -> unit !{task,db} {
  @POOL@
}

server fn main() -> unit !{task,db,throw} {
  let engine: sql::Database = sql::Database::@ENGINE@();
  @SETUP@
  let schema: list<str> = ["CREATE TABLE @TABLE@(id INTEGER PRIMARY KEY, title TEXT NOT NULL)"];
  assert(unwrap(sql::@DRIVER@_migrate_async(@VERSION@, schema, 2000)));
  assert(!unwrap(sql::@DRIVER@_migrate_async(@VERSION@, schema, 2000)));
  let bad_migration: list<str> = ["CREATE TABLE @TABLE@_scratch(id INTEGER)", "INSERT INTO @TABLE@_missing VALUES(0)"];
  assert(!is_ok(sql::@DRIVER@_migrate_async(@NEXT@, bad_migration, 2000)));
  assert(unwrap(sql::@DRIVER@_migrate_async(@NEXT@, ["CREATE TABLE @TABLE@_scratch(id INTEGER)"], 2000)));
  let insert: str = "INSERT INTO @TABLE@ VALUES(@PARAMS@)";
  let first: list<sql::Value> = [sql::Value::Integer(1), sql::Value::Text("Eintrag O'Brien")];
  let second: list<sql::Value> = [sql::Value::Integer(2), sql::Value::Text("two")];
  assert(unwrap(sql::@DRIVER@_execute_async(insert, first, 2000)) == 1);
  let tx: sql::Transaction = unwrap(sql::begin(engine, 2000));
  assert(unwrap(sql::tx_execute(tx, insert, second, 2000)) == 1);
  let own: list<list<sql::Column>> = unwrap(sql::tx_query(tx, "SELECT COUNT(*) AS n FROM @TABLE@", [], 2000));
  assert(unwrap(sql::integer(own[0], "n")) == 2);
  assert(unwrap(sql::rollback(tx, 2000)));
  let after: list<list<sql::Column>> = unwrap(sql::@DRIVER@_query_async("SELECT COUNT(*) AS n FROM @TABLE@", [], 2000));
  assert(unwrap(sql::integer(after[0], "n")) == 1);

  let committed: sql::Transaction = unwrap(sql::begin(engine, 2000));
  assert(unwrap(sql::tx_execute(committed, insert, second, 2000)) == 1);
  assert(unwrap(sql::commit(committed, 2000)));
  assert(!is_ok(sql::commit(committed, 2000)));

  let broken: sql::Transaction = unwrap(sql::begin(engine, 2000));
  let third: list<sql::Value> = [sql::Value::Integer(3), sql::Value::Text("three")];
  assert(unwrap(sql::tx_execute(broken, insert, third, 2000)) == 1);
  assert(error_code(sql::tx_execute(broken, insert, second, 2000)) == "E_SQL_CONSTRAINT");
  assert(!is_ok(sql::commit(broken, 2000)));
  with_tasks(1, server fn(scope: task_scope) -> unit !{task,db,throw} {
    let abandoned: sql::Transaction = unwrap(sql::begin(engine, 2000));
    assert(unwrap(sql::tx_execute(abandoned, insert, third, 2000)) == 1);
    return;
  });
  let check: list<list<sql::Column>> = unwrap(sql::@DRIVER@_query_async("SELECT COUNT(*) AS n FROM @TABLE@", [], 2000));
  assert(unwrap(sql::integer(check[0], "n")) == 2);
  verify_pool(engine);

  let series: str = "WITH RECURSIVE nums(n) AS (VALUES(1) UNION ALL SELECT n+1 FROM nums WHERE n<5001) SELECT n FROM nums ORDER BY n";
  let cursor: sql::Cursor = unwrap(sql::open_cursor(engine, series, [], 2000));
  assert(error_code(sql::cursor_next(cursor, 129, 2000)) == "E_SQL_LIMIT");
  var consumed: i64 = 0;
  var done: bool = false;
  while !done {
    let rows: list<list<sql::Column>> = unwrap(sql::cursor_next(cursor, 73, 2000));
    assert(len(rows) <= 73);
    var i: i64 = 0;
    while i < len(rows) {
      consumed = consumed + 1;
      assert(unwrap(sql::integer(rows[i], "n")) == consumed);
      i = i + 1;
    }
    done = len(rows) == 0;
  }
  assert(consumed == 5001);
  assert(len(unwrap(sql::cursor_next(cursor, 1, 2000))) == 0);
  assert(unwrap(sql::close_cursor(cursor, 2000)));

  let opened: sql::Cursor = unwrap(sql::open_cursor(engine, "SELECT title FROM @TABLE@ WHERE id=@ARG@", [sql::Value::Integer(1)], 2000));
  let single: list<list<sql::Column>> = unwrap(sql::cursor_next(opened, 1, 2000));
  assert(unwrap(sql::text(single[0], "title")) == "Eintrag O'Brien");
  assert(unwrap(sql::close_cursor(opened, 2000)));
  assert(!is_ok(sql::cursor_next(opened, 1, 2000)));
  assert(is_ok(sql::@DRIVER@_query_async("SELECT 1 AS n", [], 2000)));
}
"""
        pool = """
  let a: list<list<sql::Column>> = unwrap(sql::postgres_query_async("SELECT pg_backend_pid() AS pid, current_setting('application_name') AS app", [], 2000));
  let borrowed: sql::Transaction = unwrap(sql::begin(engine, 2000));
  assert(error_code(sql::postgres_query_async("SELECT 1", [], 2000)) == "E_SQL_BUSY");
  assert(is_ok(sql::tx_query(borrowed, "SELECT set_config('application_name','sdk-test',false) AS name", [], 2000)));
  assert(unwrap(sql::commit(borrowed, 2000)));
  let data = unwrap(sql::begin(engine, 2000));
  unwrap(sql::tx_execute(data, "CREATE TEMP TABLE nex_returning (id BIGINT PRIMARY KEY, doc JSONB, payload BYTEA, stamp TIMESTAMPTZ, ref UUID) ON COMMIT DROP", [], 2000));
  let args = [sql::Value::Integer(9007199254740993), sql::Value::Text("{}"), sql::Value::Blob(utf8_bytes("abc")), sql::Value::Text("2026-12-14T00:00:00.123456Z"), sql::Value::Text("ab25b33c-8a82-4314-8c20-8833752b9983")];
  let changed = unwrap(sql::postgres_returning(data, "INSERT INTO nex_returning VALUES($1,$2::jsonb,$3,$4::timestamptz,$5::uuid) ON CONFLICT (id) DO UPDATE SET doc=EXCLUDED.doc RETURNING id,doc,payload,ref,extract(microseconds from stamp)::bigint AS micros", args, 2000));
  assert(unwrap(sql::integer(changed[0], "id")) == 9007199254740993);
  assert(unwrap(sql::integer(changed[0], "micros")) == 123456);
  assert(unwrap(sql::commit(data, 2000)));
  let b: list<list<sql::Column>> = unwrap(sql::postgres_query_async("SELECT pg_backend_pid() AS pid, current_setting('application_name') AS app", [], 2000));
  assert(unwrap(sql::integer(a[0], "pid")) == unwrap(sql::integer(b[0], "pid")));
  assert(unwrap(sql::text(a[0], "app")) == unwrap(sql::text(b[0], "app")));
"""
        driver, engine, params, argument = ("postgres", "PostgreSQL", "$1,$2", "$1") if postgres else ("sqlite", "SQLite", "?,?", "?")
        base_version = time.time_ns()
        for index, (mode, profile) in enumerate([("eval", []), ("run", ["--profile", "debug"]),
                                                 ("run", ["--profile", "release"])]):
            namespace = f"sql_sdk_resources_{base_version}_{index}"
            table = namespace + ".entries" if postgres else "entries"
            setup = (f'discard: unwrap(sql::postgres_execute_async("CREATE SCHEMA {namespace}", [], 2000));'
                     if postgres else "")
            version = base_version + 2 * index
            replacements = {"DRIVER": driver, "ENGINE": engine, "PARAMS": params, "ARG": argument, "TABLE": table,
                            "SETUP": setup, "POOL": pool if postgres else "", "VERSION": str(version),
                            "NEXT": str(version+1)}
            source = template
            for name, value in replacements.items():
                source = source.replace(f"@{name}@", value)
            self.write("main.nex", source)
            environment = ({"NEX_POSTGRES_DSN": dsn, "NEX_POSTGRES_POOL_SIZE": "1"} if postgres else
                           {"NEX_SQLITE_DATABASE": str(self.root / f"resource-{index}.db")})
            self.run_program(mode, "--task-timeout-ms", "20000", *profile, "--json", env=environment)

    def test_sqlite_transactions_and_live_cursor(self):
        self.sql_resource_workload(False)

    def test_postgres_pool_transactions_and_live_cursor(self):
        self.sql_resource_workload(True)

    def test_task_file_adapter(self):
        self.write("data.txt", "a₿z")
        self.write("main.nex", """
module transfer;
import "std/async_io.nex" as io;
server fn main() -> unit !{task,fs,throw} {
  let stream: file = unwrap(file_open_read("data.txt"));
  let result: bytes = with_tasks(1, server fn(scope: task_scope) -> bytes !{task,fs,throw} {
    let future: task<bytes> = task_spawn(scope, server fn() -> bytes !{task,fs} {
      let first: io::Chunk = unwrap(io::read_file(stream, 4));
      let second: io::Chunk = unwrap(io::read_file(stream, 4));
      let end: io::Chunk = unwrap(io::read_file(stream, 4));
      assert(!first.done && !second.done && end.done);
      return first.data + second.data;
    });
    return task_wait(future);
  });
  assert(result == utf8_bytes("a₿z"));
  assert(file_close(stream));
}
""")
        for mode in ["eval", "run"]:
            self.run_program(mode, "--json", env={"NEX_FILES_ROOT": str(self.root)})


if __name__ == "__main__":
    unittest.main()
