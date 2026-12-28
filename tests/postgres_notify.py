"""Opt-in PostgreSQL 15+ checks. Use a disposable DB owned by the test role."""
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import uuid

sdk = Path(sys.argv[1]).resolve()
root = Path(__file__).resolve().parents[1]
dsn = os.environ.get('NEX_PG_TEST_DSN')
env = dict(os.environ, NEX_POSTGRES_DSN=dsn or '', NEX_POSTGRES_POOL_SIZE='1')
unique = uuid.uuid4().hex
listing = 'LISTEN "probe_' + unique + '"'
query = "FROM pg_stat_activity WHERE datname=current_database() AND usename=current_user AND query=$1"
# The target is exclusively the session just created for this random test channel.
broken = '''
module disconnect;
import "std/sql.nex" as sql;
server fn main() -> unit !{task,db} {
  let listener = unwrap(sql::postgres_listen("probe_@ID@", 2000));
  let result_rows = unwrap(sql::postgres_query_async("SELECT pg_terminate_backend(pid) AS ended @QUERY@", [sql::Value::Text(@LISTEN@)], 2000));
  assert(len(result_rows) == 1 && unwrap(sql::boolean(result_rows[0], "ended")));
  assert(error_code(sql::notification_next(listener, 1000)) == "E_SQL_CONNECT");
  assert(unwrap(sql::close_listener(listener, 1000)));
}
'''
cancelled = '''
module cancellation;
import "std/sql.nex" as sql;
server fn main() -> unit !{task,db,throw} {
  with_tasks(2, server fn(scope: task_scope) -> unit !{task,db,throw} {
    let ready = channel_new<bool>(scope, 1);
    let child = task_spawn(scope, server fn() -> unit !{task,db,throw} {
      let listener = unwrap(sql::postgres_listen("probe_@ID@", 2000));
      assert(task_send(ready, true));
      discard: sql::notification_next(listener, 20000);
    });
    assert(unwrap(task_recv(ready)));
    discard: unwrap(sql::postgres_query_async("SELECT pg_sleep(0.10)", [], 1000));
    assert(task_cancel(child));
    task_wait(child);
  });
}
'''
invalid = '''
module invalid;
import "std/sql.nex" as sql;
server fn main() -> unit !{task,db} {
  assert(error_code(sql::postgres_listen("1bad", 10)) == "E_SQL_CHANNEL");
  assert(error_code(sql::postgres_listen("", 10)) == "E_SQL_CHANNEL");
  assert(error_code(sql::postgres_listen("quotes;", 10)) == "E_SQL_CHANNEL");
  assert(error_code(sql::postgres_listen("valid", 0)) == "E_SQL_TIMEOUT");
}
'''
with tempfile.TemporaryDirectory(prefix='nex-listen-') as tmp:
    cases = [('invalid', invalid), ('notify', (root/'examples/postgres-notifications/main.nex').read_text()),
             ('parallel', (root/'tests/fixtures/pg-pair.nex').read_text()),
             ('cancelled', cancelled), ('disconnect', broken)]
    for name, source in cases:
        entry = name + '.nex'
        source = source.replace('@ID@', unique).replace('@QUERY@', query).replace('@LISTEN@', json.dumps(listing))
        source = source.replace('Demo_events', 'events_'+unique).replace('parallel_test', 'pair_'+unique)
        (Path(tmp)/entry).write_text(source, encoding='utf-8')
        modes = [['eval',entry], ['run',entry,'--profile','release']] if dsn or name=='invalid' else [['check',entry]]
        for command in modes:
            result = subprocess.run([sdk, *command, '--json'], env=env, cwd=tmp,
                                    timeout=420, capture_output=True, text=True)
            response = json.loads(result.stdout)
            if name=='cancelled' and command[0]!='check':
                assert 'E_CANCELLED' in result.stdout and result.returncode, result.stdout[-1200:]
            else:
                assert not result.returncode and response['ok'], (result.stdout[-1200:],result.stderr[-300:])
            print(name, command[0], 'passed', flush=True)
