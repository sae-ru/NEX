"""The 0.30 project boundary and historical 0.28/0.29 graph access."""

import hashlib
import json
from pathlib import Path
import sqlite3
import subprocess
import sys
import tempfile
import unittest


NEX = Path(sys.argv.pop(1)).resolve()
FIXTURES = Path(__file__).with_name('fixtures') / 'language-030-migration'


def cli(project, *args, succeeds=True):
    result = subprocess.run([NEX, *args, '--json'], cwd=project, capture_output=True, text=True, timeout=90)
    assert (result.returncode == 0) == succeeds, (args, result.returncode, result.stdout, result.stderr)
    return json.loads(result.stdout)


class ProjectLanguage(unittest.TestCase):
    def test_omitted_language_is_030(self):
        with tempfile.TemporaryDirectory(prefix='nex 030 default ') as temporary:
            project = Path(temporary)
            source = project / 'main.nex'
            source.write_text('module example;fn main()->i64!{state}{return cell_read(cell_new(42));}\n')
            standalone = cli(project, 'check', source)['revision']
            manifest = project / 'nex.json'
            manifest.write_text('{"schema":"nex.project/1","entry":"main.nex"}\n')
            self.assertEqual(cli(project, 'check')['revision'], standalone)
            self.assertEqual(cli(project, 'graph')['language'], '0.30')
            self.assertEqual(cli(project, 'eval')['value'], 42)
            self.assertEqual(cli(project, 'describe', '--field', 'project_languages')['value'], ['0.30'])
            self.assertEqual(cli(project, 'describe', '--field', 'archived_project_languages')['value'], ['0.28', '0.29'])

    def test_retained_graphs_are_readable_and_require_explicit_migration(self):
        cases = json.loads((FIXTURES / 'manifest.json').read_bytes())['cases']
        for language in ('0.28', '0.29'):
            with self.subTest(language=language), tempfile.TemporaryDirectory(prefix='nex legacy ') as temporary:
                project = Path(temporary)
                manifest = project / 'nex.json'
                physical = json.dumps({'schema': 'nex.project/1', 'entry': 'main.nex', 'language': language})
                manifest.write_text(physical)
                source = project / 'main.nex'
                source.write_text('module origin;fn main()->unit!{io}{print(42);}')
                self.assertEqual(cli(project, 'check', succeeds=False)['code'], 'E_LANGUAGE_VERSION')
                self.assertFalse((project / '.nex').exists())

                sql = (FIXTURES / f'{language}.sql').read_bytes()
                self.assertEqual(hashlib.sha256(sql).hexdigest(), cases[language]['sql_sha256'])
                database = project / '.nex' / 'graph.db'
                database.parent.mkdir()
                with sqlite3.connect(database) as connection:
                    connection.executescript(sql.decode())
                previous, original = cases[language]['revisions']
                self.assertEqual(cli(project, 'graph')['revision'], original)
                shown = cli(project, 'context', '--kind', 'brief', '--symbol', 'main', '--revision', previous)
                self.assertEqual((shown['language'], shown['revision']), (language, previous))
                self.assertEqual(cli(project, 'eval', '--revision', original, succeeds=False)['code'], 'E_LANGUAGE_VERSION')
                manifest.unlink()
                self.assertEqual(cli(project, 'check', succeeds=False)['code'], 'E_LANGUAGE_VERSION')
                self.assertEqual(cli(project, 'graph')['revision'], original)
                manifest.write_text(physical)
                self.assertEqual(cli(project, 'migrate', '--language-version', '0.29', succeeds=False)['code'], 'E_OPTION')

                plan = cli(project, 'migrate', '--kind', 'plan')
                self.assertEqual((plan['origin_language'], plan['target_language'], plan['origin_verified']),
                                 (language, '0.30', True))
                self.assertEqual(cli(project, 'graph')['revision'], original)
                migrated = cli(project, 'migrate', '--expected-revision', original)
                self.assertEqual((migrated['language'], migrated['revision']), ('0.30', plan['target_revision']))
                self.assertEqual(manifest.read_text(), physical)
                self.assertEqual(cli(project, 'graph', '--revision', original)['language'], language)
                self.assertEqual(cli(project, 'eval', '--revision', 'HEAD')['stdout'], '42\n')
                target = project / 'current'
                cli(project, 'export', '--directory', target)
                self.assertEqual(cli(target, 'check')['revision'], migrated['revision'])
                self.assertEqual(cli(target, 'eval')['stdout'], '42\n')


if __name__ == '__main__':
    unittest.main()
