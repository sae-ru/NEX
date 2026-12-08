"""Check a pinned language 0.30 project from a clean source tree and a baseline snapshot."""
import json
from pathlib import Path
import shutil

from nex_dep import package, publish
from sdk_compat_snapshot import cli, digest, require


def check_locked_project(baseline, candidate, root):
    work = Path(root) / 'locked-project-compatibility'
    original, clean, registry = (work / name for name in ('baseline', 'checkout', 'registry'))
    original.mkdir(parents=True)
    release = registry / 'rate' / '1.0.0'
    release.mkdir(parents=True)
    (release / 'nex-package.json').write_text('{"schema":"nex.package/1","name":"rate","version":"1.0.0"}', encoding='utf8')
    (release / 'value.nex').write_text('module rate; pub fn value() -> i64 { return 42; }\n', encoding='utf8')
    pin, _, files = package(release, 'rate', '1.0.0')
    relative = f'vendor/rate-{pin}'
    publish(original / relative, files, 'rate', '1.0.0', pin)
    (original / 'nex.json').write_text(json.dumps({'schema': 'nex.project/1', 'language': '0.30', 'entry': 'main.nex',
        'libraries': {'rate': relative}, 'packages': {'rate': {'version': '1.0.0', 'sha256': pin}}}), encoding='utf8')
    (original / 'main.nex').write_text('''module locked_project;
import "./report.nex" as report;
fn main() -> unit !{io} { print(report::total()); }
test fn previous_total() -> unit { assert(report::total() == 42); }
''', encoding='utf8')
    (original / 'report.nex').write_text('''module report;
import "rate/value.nex" as rate;
pub fn total() -> i64 { return rate::value(); }
''', encoding='utf8')
    cli(baseline, original, 'lock')
    revision = cli(baseline, original, 'check')['revision']
    old_tests = cli(baseline, original, 'test')['tests']
    archive = work / 'history'
    saved = cli(baseline, original, 'snapshot', '--directory', archive)

    clean.mkdir()
    sources = ('main.nex', 'report.nex', 'nex.json', 'nex.lock.json')
    before = {name: digest((original / name).read_bytes()) for name in sources}
    for name in sources:
        shutil.copyfile(original / name, clean / name)
    cli(candidate, clean, 'dep', 'restore', '--registry', registry)
    cli(candidate, clean, 'dep', 'verify')
    require(package(clean / relative, 'rate', '1.0.0')[0] == pin, 'restored package differs from the baseline')
    require(cli(candidate, clean, 'check')['revision'] == revision, 'candidate changed the project revision')
    tests = cli(candidate, clean, 'test')['tests']
    require(tests and all(test['ok'] and test['native'] for test in tests)
            and {test['name'] for test in tests} == {test['name'] for test in old_tests}, 'old tests differ')
    recovered = work / 'recovered'
    restored = cli(candidate, work, 'recover', archive, '--directory', recovered)
    require(restored['head'] == revision and restored['database_sha256'] == saved['database_sha256'],
            'candidate changed the baseline snapshot')
    require(cli(candidate, recovered, 'run', '--revision', revision).get('stdout') == '42\n',
            'candidate could not run the recovered revision')
    require(before == {name: digest((clean / name).read_bytes()) for name in sources}, 'source or lock bytes changed')
    return {'ok': True, 'language': '0.30', 'revision': revision, 'project_files': before,
            'package_sha256': pin, 'tests': [test['name'] for test in tests], 'history_restored': True}
