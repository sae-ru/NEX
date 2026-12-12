"""Git/provenance and failure controls; not complete SDK qualification."""
import importlib.util
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch
from zipfile import ZipFile

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('nex_sdk_build', ROOT / 'tools/sdk_build.py')
tool = importlib.util.module_from_spec(spec); spec.loader.exec_module(tool)
spec = importlib.util.spec_from_file_location('nex_mac_distribution', ROOT / 'tools/macos/bundle.py')
mac = importlib.util.module_from_spec(spec); spec.loader.exec_module(mac)


class Workflow(unittest.TestCase):
    @unittest.skipUnless(os.environ.get('NEX_TEST_AGENT_INSTALL_BUILD'), 'requires a configured CMake build')
    def test_sdk_installs_the_same_agent_tools_as_the_codex_distribution(self):
        plugin = ROOT / 'plugins/nex/plugin.json'
        version = json.loads(plugin.read_bytes())['version']
        archive = ROOT / f'plugins/releases/nex-developer-tools-{version}-codex.zip'
        with tempfile.TemporaryDirectory(prefix='nex agent tools ') as temporary, ZipFile(archive) as distribution:
            prefix = Path(temporary)
            subprocess.run([os.environ['NEX_TEST_AGENT_INSTALL_CMAKE'], '--install',
                            os.environ['NEX_TEST_AGENT_INSTALL_BUILD'], '--prefix', str(prefix),
                            '--component', 'AgentTools'], check=True, capture_output=True)
            resources = prefix / 'share/nex'
            installed = {path.relative_to(resources).as_posix() for path in resources.rglob('*') if path.is_file()}
            expected = set(distribution.namelist()) - {'README.md'}
            claude = '.claude-plugin/marketplace.json'
            self.assertEqual(installed, expected | {claude})
            self.assertEqual((resources / claude).read_bytes(), (ROOT / claude).read_bytes())
            for name in expected:
                self.assertEqual((resources / name).read_bytes(), distribution.read(name), name)

    def fixture(self, root):
        source = root / 'source'; source.mkdir()
        def git(*args):
            return subprocess.check_output(['git', '-C', str(source), *args], stderr=subprocess.PIPE)
        git('init', '-q')
        for name, text in {
            'CMakeLists.txt': 'project(NEX VERSION 0.165.0 LANGUAGES C CXX)\n',
            'llm/language-pack.json': '{"language_version":"0.28"}',
            'include/nex/language.h': 'languageVersion = "0.28";',
            'tools/sdk_build.py': '# fixture, never executed as a compiler\n',
            'LICENSE': 'fixture only\n'}.items():
            path = source / name; path.parent.mkdir(parents=True, exist_ok=True); path.write_text(text)
        git('add', '.')
        git('-c', 'user.name=SDK fixture', '-c', 'user.email=sdk-fixture@example.invalid',
            '-c', 'commit.gpgsign=false', 'commit', '-qm', 'source snapshot')
        config = root / 'config.json'
        config.write_text('{"schema":"nex.sdk-build/1","target":"linux-amd64"}')
        return source, config, git

    def planned(self, config, source, output):
        # Validate Git provenance here, without claiming Docker availability/execution.
        with patch.object(tool, 'selected_tool', return_value=sys.executable):
            return tool.plan(config, source, output)

    def test_real_git_snapshot_excludes_private_untracked_and_rejects_changes(self):
        with tempfile.TemporaryDirectory(prefix='nex SDK source % 🧠 ') as temporary:
            root = Path(temporary); source, config, git = self.fixture(root)
            (source / 'private-data.txt').write_text('untracked, not exported')
            planned = self.planned(config, source, root / 'out')
            self.assertFalse((root / 'out').exists())
            files = tool.export_source(source, planned['source_commit'], root / 'source.tar', root / 'snapshot')
            self.assertEqual(len(files), planned['tracked_files']); self.assertNotIn('private-data.txt', files)
            tool.verify_source(root / 'snapshot', files)
            (root / 'snapshot/LICENSE').write_text('changed')
            with self.assertRaisesRegex(ValueError, 'snapshot changed'):
                tool.verify_source(root / 'snapshot', files)
            (source / 'LICENSE').write_text('uncommitted')
            with self.assertRaisesRegex(ValueError, 'commit tracked'):
                self.planned(config, source, root / 'out')
            git('add', 'LICENSE')
            with self.assertRaisesRegex(ValueError, 'commit tracked'):
                self.planned(config, source, root / 'out')

    def test_pins_schema_metadata_and_output_are_fail_closed(self):
        with tempfile.TemporaryDirectory(prefix='nex SDK plan ') as temporary:
            root = Path(temporary); source, config, git = self.fixture(root)
            original = json.loads(config.read_bytes())
            for changed in [dict(original, expected_commit='0' * 40), dict(original, jobs=True),
                            dict(original, jobs=0), dict(original, target='windows-native'),
                            dict(original, typo=True), dict(original, live=True), dict(original, cmake_definitions={})]:
                config.write_text(json.dumps(changed))
                with self.subTest(changed=changed), self.assertRaises(ValueError):
                    self.planned(config, source, root / 'out')
            config.write_text('{"schema":"nex.sdk-build/1","schema":"nex.sdk-build/1"}')
            with self.assertRaisesRegex(ValueError, 'duplicate'):
                self.planned(config, source, root / 'out')
            config.write_text(json.dumps(original)); (root / 'out').mkdir()
            with self.assertRaisesRegex(ValueError, 'output must be new'):
                self.planned(config, source, root / 'out')
            (root / 'out').rmdir()
            (source / 'llm/language-pack.json').write_text('{"language_version":"0.27"}'); git('add', '.')
            git('-c', 'user.name=SDK fixture', '-c', 'user.email=sdk-fixture@example.invalid',
                '-c', 'commit.gpgsign=false', 'commit', '-qm', 'mismatched fixture metadata')
            with self.assertRaisesRegex(ValueError, 'metadata disagree'):
                self.planned(config, source, root / 'out')

    def test_actual_failed_phase_keeps_exact_streams_and_cannot_be_overwritten(self):
        with tempfile.TemporaryDirectory(prefix='nex SDK failed phase ') as temporary:
            root = Path(temporary); build = tool.Build({'output': str(root / 'out')})
            with self.assertRaisesRegex(RuntimeError, 'failed'):
                build.command('failure', [sys.executable, '-I', '-B', '-c',
                    'import os;os.write(1,b"partial\\0\\xc3\\xa9");os.write(2,b"failed");raise SystemExit(7)'])
            self.assertEqual((root / 'out/failure.stdout').read_bytes(), b'partial\0\xc3\xa9')
            self.assertEqual((root / 'out/failure.stderr').read_bytes(), b'failed')
            report = json.loads((root / 'out/report.json').read_bytes()); self.assertFalse(report['ok'])
            self.assertEqual(report['phases'][0]['exit_code'], 7)
            self.assertEqual(report['phases'][0]['status'], 'failed')
            with self.assertRaises(FileExistsError): tool.Build({'output': str(root / 'out')})

    def test_combined_build_packages_the_committed_plugin_and_records_both_outputs(self):
        with tempfile.TemporaryDirectory(prefix='nex SDK and plugins ') as temporary:
            root = Path(temporary); source, config, git = self.fixture(root)
            for name in ('tools/package_codex_plugin.py', '.agents/plugins/marketplace.json',
                         '.claude-plugin/marketplace.json', 'docs/codex-plugin-install.md'):
                file = source / name
                file.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(ROOT / name, file)
            shutil.copytree(ROOT / 'plugins/nex', source / 'plugins/nex')
            shutil.copyfile(ROOT / 'LICENSE', source / 'LICENSE')
            git('add', '.')
            git('-c', 'user.name=SDK fixture', '-c', 'user.email=sdk-fixture@example.invalid',
                '-c', 'commit.gpgsign=false', 'commit', '-qm', 'committed plugin source')
            output = root / 'out'
            with patch.object(tool, 'selected_tool', return_value=sys.executable):
                planned = tool.plan(config, source, output, with_plugins=True)
            self.assertFalse(output.exists())
            build = tool.Build(planned)
            run_command = build.command
            commands = []

            def execute(name, argv):
                commands.append(name)
                if name == 'plugin-packages':
                    run_command(name, argv)
                elif name == 'source-and-installed':
                    linux = output / 'linux'; linux.mkdir()
                    (linux/'verification.json').write_text('{"ok":true,"tier":"full","ctest":{"ok":true}}')
                    (linux/'environment.json').write_text('{"image_id":"fixture-image"}')
                elif name == 'distribution':
                    directory = output / 'distribution'; directory.mkdir()
                    archive = directory / 'fixture-sdk.tar.gz'; archive.write_bytes(b'sdk fixture')
                    (directory/'verification.json').write_text(json.dumps({'ok': True,
                        'archive': {'path': str(archive), 'sha256': tool.digest(archive)}}))
                else:
                    self.fail('unexpected phase: ' + name)

            with patch.object(build, 'command', side_effect=execute):
                result = build.run()
            self.assertTrue(result['ok'])
            self.assertEqual(commands, ['plugin-packages', 'source-and-installed', 'distribution'])
            self.assertEqual(len(result['plugin_packages']['files']), 7)
            self.assertEqual(result['plugin_packages']['version'], planned['plugin_version'])
            self.assertEqual(result['archive']['sha256'], tool.digest(result['archive']['path']))

    def test_native_windows_wires_selected_dependencies_to_the_build_and_distributor(self):
        with tempfile.TemporaryDirectory(prefix='nex Windows build plan ') as temporary:
            root = Path(temporary)
            openssl = root / 'openssl'; (openssl / 'bin').mkdir(parents=True)
            (openssl / 'bin/openssl.exe').touch()
            for name in ('wasm-ld.exe', 'lldb.exe', 'lldb-dap.exe', 'node.exe', 'npm-cli.js', 'cmake.exe', 'notices.json'):
                (root / name).touch()
            settings = {'openssl_prefix': 'openssl', 'wasm_linker': 'wasm-ld.exe',
                        'lldb': 'lldb.exe', 'lldb_dap': 'lldb-dap.exe'}
            with self.assertRaisesRegex(ValueError, 'missing Windows inputs'):
                tool.windows_inputs({'openssl_prefix': 'openssl'}, root, True)
            windows = tool.windows_inputs(settings, root, True)
            self.assertEqual(windows['openssl_prefix'], str(openssl.resolve()))
            source = root / 'source'; (source/'web').mkdir(parents=True)
            for name in ('package.json', 'package-lock.json'):
                (source/'web'/name).write_text('{}')
            notice = root / 'notices.json'
            build = tool.Build({'output': str(root/'out'), 'windows': windows, 'python': sys.executable,
                'options': {'live': True}, 'jobs': 4, 'notices': str(notice), 'notices_sha256': tool.digest(notice),
                'cmake': str(root/'cmake.exe'), 'node': str(root/'node.exe'), 'npm': str(root/'npm-cli.js'),
                'npm_cache': str(root/'npm-cache')})
            with patch.object(build, 'command') as command:
                build.build_native(source)
            phases = {name: list(map(str, words)) for name, words in (call.args for call in command.call_args_list)}
            self.assertIn('Ninja', phases['configure'])
            self.assertEqual(phases['locked-web'][:2], [str(root/'node.exe'), str(root/'npm-cli.js')])
            self.assertEqual(phases['source-tests'][-1], str(root/'ctest.exe'))
            self.assertIn(str(source/'tools/windows/sdk_distribution.py'), phases['distribution'])
            self.assertIn('--live', phases['distribution'])
            self.assertIn(windows['lldb_dap'], phases['distribution'])

    def test_assembler_notice_loader_is_read_only_and_requires_actual_UTF8_licenses(self):
        with tempfile.TemporaryDirectory(prefix='nex SDK notice inputs ') as temporary:
            root = Path(temporary); (root/'dependency').mkdir(); license = root/'dependency/LICENSE'
            license.write_text('complete local fixture notice')
            notices = root/'notices.json'
            notices.write_text(json.dumps({'schema':'nex.sdk-notices/1','components':[
                {'name':'fixture','version':'1','url':'https://example.invalid/fixture',
                 'roots':['dependency'],'license_files':['dependency/LICENSE']}]}))
            result = tool.notice_inputs(notices, root/'output')
            self.assertEqual(result, {str(license.resolve()):tool.digest(license)})
            self.assertFalse((root/'output').exists())
            license.write_bytes(b'\xff')
            with self.assertRaises(UnicodeError): tool.notice_inputs(notices, root/'output')
            license.unlink()
            with self.assertRaises(FileNotFoundError): tool.notice_inputs(notices, root/'output')

    def test_explicit_mac_read_controls_cover_source_build_and_sdk(self):
        with tempfile.TemporaryDirectory(prefix='nex SDK read controls ') as temporary:
            root = Path(temporary); source, build, sdk = [root / name for name in ('source', 'build', 'sdk')]
            source.mkdir(); build.mkdir(); (sdk / 'bin').mkdir(parents=True)
            for path in (source / 'LICENSE', build / 'CMakeCache.txt', sdk / 'bin/nex'):
                path.write_text('owned read control')
            notices = root / 'notices.json'; notices.write_text('{"components":[]}')
            roots = [source.resolve(), build.resolve(), sdk.resolve()]
            selected = mac.read_probes(sdk, notices, roots, [source / 'LICENSE', build / 'CMakeCache.txt'])
            self.assertEqual(selected, [(source / 'LICENSE').resolve(),
                                        (build / 'CMakeCache.txt').resolve(), (sdk / 'bin/nex').resolve()])
            with self.assertRaisesRegex(ValueError, 'negative-control'): mac.read_probes(sdk, notices, roots)
            outside = root / 'outside'; outside.write_text('not inside any denied root')
            with self.assertRaisesRegex(ValueError, 'inside a denied root'):
                mac.read_probes(sdk, notices, roots, [outside])

    def test_macos_inventory_resolves_custom_linker_and_solver_once(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary).resolve()
            sdk = root/'installed'
            sdk.mkdir()
            compiler, linker, solver = sdk/'nex', root/'wasm-ld', root/'libz3.dylib'
            for file in (compiler, linker, solver):
                file.touch()
            alias = sdk/'..'/solver.name
            manifest = {'files': {'bin/nex': {'source': str(compiler)},
                                  'bin/wasm-ld': {'source': str(linker)},
                                  'lib/z3': {'source': str(alias)},
                                  'lib/z3-copy': {'source': str(solver)}, 'generated': {}}}
            self.assertEqual(mac.component_inputs(manifest, [sdk]), sorted((linker, solver)))
            self.assertEqual(mac.component_inputs(manifest, [root]), [])


if __name__ == '__main__': unittest.main(verbosity=2)
