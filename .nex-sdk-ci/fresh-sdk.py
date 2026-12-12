"""Validate an NEX SDK archive in an empty host profile."""
import argparse
import hashlib
import json
import os
from pathlib import Path
from zipfile import ZipFile
import subprocess
import sys

SQL = """module fresh_sql;
import "std/sql.nex" as sql;
server fn main() -> unit !{db,task,io,throw} {
  let table: i64 = unwrap(sql::sqlite_execute("CREATE TABLE amounts (value INTEGER)", []));
  let tx: sql::Transaction = unwrap(sql::begin(sql::Database::SQLite(), 3000));
  let inserted: i64 = unwrap(sql::tx_execute(tx, "INSERT INTO amounts VALUES (20), (22)", [], 3000));
  assert(inserted == 2 && unwrap(sql::commit(tx, 3000)));
  let cursor: sql::Cursor = unwrap(sql::open_cursor(sql::Database::SQLite(), "SELECT value FROM amounts ORDER BY value", [], 3000));
  let first: list<list<sql::Column>> = unwrap(sql::cursor_next(cursor, 1, 3000));
  let second: list<list<sql::Column>> = unwrap(sql::cursor_next(cursor, 1, 3000));
  let end: list<list<sql::Column>> = unwrap(sql::cursor_next(cursor, 1, 3000));
  assert(len(first) == 1 && len(second) == 1 && len(end) == 0);
  let closed: bool = unwrap(sql::close_cursor(cursor, 3000));
  assert(closed);
  print(unwrap(sql::integer(first[0], "value")) + unwrap(sql::integer(second[0], "value")));
}
"""

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('archive','scratch','tools','output'):
        parser.add_argument('--'+name,required=True,type=Path)
    for name in ('sha256','commit','host'):
        parser.add_argument('--'+name,required=True)
    parser.add_argument('--registry')
    parser.add_argument('--plugin', type=Path, required=True)
    args = parser.parse_args()
    sys.path.insert(0,str(args.tools.resolve()))
    from sdk_archive import restore
    root=args.scratch.resolve()
    root.mkdir(parents=True,exist_ok=False)
    working, profile=root/'workspace',root/'new-user'
    working.mkdir()
    profile.mkdir()
    sdk=restore(args.archive.resolve(),root/'Fresh install, % SDK',args.sha256)
    resources=sdk/'share/nex'
    manifest=json.loads((resources/'plugins/nex/plugin.json').read_text(encoding='utf-8'))
    assert manifest['version']=='0.1.14', manifest
    with ZipFile(args.plugin) as codex:
        for name in set(codex.namelist())-{'README.md'}:
            assert (resources/name).read_bytes()==codex.read(name), name
    evidence=json.loads((resources/'docs/evidence/codex-parcel-repair-skill-0.1.14.json').read_text(encoding='utf-8'))
    assert evidence['candidate']['acceptance']['ok'] and evidence['candidate']['total_including_cached']==136510
    windows=os.name=='nt'
    nex=sdk/'bin'/('nex.exe' if windows else 'nex')
    if windows:
        system=Path(os.environ['SystemRoot'])
        search=[system/'System32',system]
    else:
        search=[Path('/usr/bin'),Path('/bin'),Path('/usr/sbin'),Path('/sbin')]
    env={k:v for k,v in os.environ.items() if k.upper() in
         ('SYSTEMROOT','WINDIR','COMSPEC','SDKROOT','LANG','LC_ALL','LC_CTYPE')}
    env.update(PATH=os.pathsep.join(map(str,search)),HOME=str(profile),USERPROFILE=str(profile),
               LOCALAPPDATA=str(profile/'AppData'/'Local'),APPDATA=str(profile/'AppData'/'Roaming'),
               XDG_CONFIG_HOME=str(profile/'config'),XDG_CACHE_HOME=str(profile/'cache'),
               TEMP=str(working),TMP=str(working),TMPDIR=str(working),
               NEX_PYTHON=sys.executable,PYTHONUTF8='1')
    for folder in (profile/'AppData'/'Local',profile/'AppData'/'Roaming'):
        folder.mkdir(parents=True)

    def call(*command,cwd=working,json_output=True):
        argv=[str(nex),*map(str,command)]
        proc=subprocess.run(argv,env=env,cwd=cwd,capture_output=True,text=True,
                            encoding='utf-8',errors='replace',timeout=300)
        if proc.returncode:
            raise RuntimeError((argv[1:],proc.returncode,proc.stdout[-3200:],proc.stderr[-3200:]))
        return json.loads(proc.stdout) if json_output else proc.stdout

    doctor=call('doctor','--json')
    assert doctor['version']=='1.4.0' and doctor['host'].startswith(args.host),doctor
    for key in ('runtime','native_compiler','native_archiver','wasm_linker'):
        path=Path(doctor[key]).resolve(strict=True)
        assert path.is_relative_to(sdk),(key,path)
    starter=working/'hello'
    assert call('init',starter,'--json')['ok']
    assert json.loads((starter/'nex.json').read_text())['language']=='0.30'
    tests=call('test','--json',cwd=starter)
    assert any(row['name']=='app::sum_test' and row['ok'] and row['native'] for row in tests['tests'])
    assert call('run','--json',cwd=starter)['stdout'].strip()=='55'
    helper=resources/'plugins/nex/skills/nex-programming/scripts/api.py'
    tool_env=dict(env, PATH=str(sdk/'bin')+os.pathsep+env['PATH'])
    skill=subprocess.run([sys.executable, '-B', str(helper), '--project', 'cli.read_stdin'],
                         cwd=starter, env=tool_env, capture_output=True, text=True,
                         encoding='utf-8', errors='replace', timeout=60)
    assert skill.returncode==0 and 'read_stdin' in skill.stdout, (skill.stdout, skill.stderr)
    sqlite=working/'sqlite'
    sqlite.mkdir()
    (sqlite/'nex.json').write_text('{"schema":"nex.project/1","entry":"main.nex","language":"0.30"}',encoding='utf-8')
    (sqlite/'main.nex').write_text(SQL,encoding='utf-8')
    env['NEX_SQLITE_DATABASE']=str(sqlite/'test.sqlite')
    assert call('run','--json',cwd=sqlite)['stdout'].strip()=='42'
    assert '--from-trace' in call('prompt','--help',json_output=False)
    lookup = call("find", "convert ISO 8601 timestamp to UTC preserving trailing zeros", "--limit", "1", "--json", cwd=starter)
    match = lookup["results"][0]
    assert match["imports"] == ["std/time_format.nex"], match
    assert any("normalize_iso8601_utc" in declaration["signature"] for declaration in match["declarations"]), match
    example = match["example"]
    (starter / example["file"]).write_text(example["source"], encoding="utf8")
    assert call("test", example["file"], "--json", cwd=starter)["ok"]
    package = call("find", "durable PostgreSQL job queue", "--limit", "1", "--json", cwd=starter)
    assert package["results"][0]["package"]["id"] == "workboard_jobs@0.1.0", package
    assert call("doctor", "--json", cwd=starter)["project_language"] == "0.30"

    if args.registry:
        for name in ('workboard_pg','workboard_jobs'):
            assert call('dep','add',name+'@0.1.0','--registry',args.registry,'--json',cwd=starter)['ok']
        assert call('dep','verify','--json',cwd=starter)['ok']
    digest=hashlib.sha256()
    with nex.open('rb') as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b''):
            digest.update(chunk)
    compiler_hash=digest.hexdigest()
    result={'schema':'nex.sdk-fresh-install/1','ok':True,'source_commit':args.commit,
            'sdk_version':doctor['version'],'host':doctor['host'],'project_language':'0.30',
            'archive':args.archive.name,'archive_sha256':args.sha256,'compiler_sha256':compiler_hash,
            'checks':['relocated_sdk_resources','empty_user_profile','nex_init','native_starter_test',
                      'native_starter_run_55','sqlite_transactions_cursor_42','trace_prompt_cli',
                      'task_api_lookup_timestamp','native_timestamp_example','offline_registry_lookup','project_language'],
            'offline_registry_install':bool(args.registry), 'plugin_version':manifest['version'], 'offline_plugin_zip_match':True, 'skill_helper':True, 'benchmark_evidence':True}
    args.output.write_text(json.dumps(result,indent=2)+'\n',encoding='utf-8')
    print(json.dumps(result))

if __name__=='__main__':
    main()
