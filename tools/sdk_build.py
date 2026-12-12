"""Build an SDK and optionally its plugin and skill archives from one commit.

plan is read-only. run requires a new output directory, retains failed phases,
and never publishes a release or retries/replaces earlier evidence.
"""
import argparse
from contextlib import contextmanager
import hashlib
import importlib.util
import json
import os
from pathlib import Path, PurePosixPath
import platform
import re
import shutil
import stat
import subprocess
import sys
import tarfile
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]


def digest(path):
    result = hashlib.sha256()
    with Path(path).open('rb') as stream:
        for block in iter(lambda: stream.read(1048576), b''):
            result.update(block)
    return result.hexdigest()


def decode(raw):
    def pairs(items):
        result = {}
        for key, value in items:
            if key in result:
                raise ValueError('duplicate configuration key: ' + key)
            result[key] = value
        return result
    def invalid(value):
        raise ValueError('nonfinite JSON constant: ' + value)
    return json.loads(raw.decode('utf-8'), object_pairs_hook=pairs, parse_constant=invalid)


def git(source, *args):
    return subprocess.check_output(['git', '-C', str(source), *args], stderr=subprocess.PIPE, env=git_environment())


def git_environment():
    return dict(os.environ, GIT_NO_LAZY_FETCH='1', GIT_NO_REPLACE_OBJECTS='1',
                GIT_TERMINAL_PROMPT='0', GIT_OPTIONAL_LOCKS='0')


def selected_tool(value):
    if not isinstance(value, str) or not value or '\0' in value:
        raise ValueError('select a nonempty executable path/name')
    found = shutil.which(str(value))
    if not found:
        raise ValueError('selected executable is unavailable: ' + str(value))
    return str(Path(found).resolve(strict=True))


def notice_inputs(path, output):
    # Reuse the assembler's pure provenance loader; do not create bundle files.
    spec = importlib.util.spec_from_file_location('nex_build_notices', ROOT/'tools/sdk_bundle.py')
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    selected = module.Bundle(output/'installed', output/'distribution', path)
    licenses = {}
    for component in selected.components['components']:
        for name in component['license_files']:
            license = Path(name)
            license.read_text(encoding='utf-8', errors='strict')
            licenses[str(license)] = digest(license)
    return licenses


def plan(config, source, output, *, with_plugins=False):
    config, source, output = Path(config).resolve(strict=True), Path(source).resolve(strict=True), Path(output).resolve()
    if output.exists():
        raise ValueError('output must be new; previous attempts are retained')
    raw = config.read_bytes()
    value = decode(raw)
    keys = {'schema', 'target', 'jobs', 'cmake', 'cmake_definitions', 'notices', 'npm_cache',
            'deny_read', 'node', 'npm', 'live', 'skip_image_build', 'image', 'expected_commit', 'windows'}
    if not isinstance(value, dict) or value.get('schema') != 'nex.sdk-build/1' or set(value) - keys:
        raise ValueError('expected nex.sdk-build/1 with known configuration keys')
    target = value.get('target')
    if target not in ('macos-native', 'windows-native', 'linux-arm64', 'linux-amd64'):
        raise ValueError('select macos-native, windows-native, linux-arm64 or linux-amd64')
    if target == 'macos-native' and platform.system() != 'Darwin':
        raise ValueError('macos-native requires a macOS host')
    if target == 'windows-native' and (os.name != 'nt' or platform.machine().lower() not in ('amd64', 'x86_64')):
        raise ValueError('windows-native requires a native Windows x64 host')
    if target != 'windows-native' and 'windows' in value:
        raise ValueError('windows options require windows-native')
    jobs = value.get('jobs', 4)
    if type(jobs) is not int or not 1 <= jobs <= 8:
        raise ValueError('jobs must be1..8')
    for flag in ('live', 'skip_image_build'):
        if flag in value and type(value[flag]) is not bool:
            raise ValueError(flag + ' must be boolean')
    if target.startswith('linux') and value.get('live'):
        raise ValueError('portable Linux workflow does not qualify a live debugger')
    git_root = Path(git(source, 'rev-parse', '--show-toplevel').decode().strip()).resolve(strict=True)
    if git_root != source or not git_root.samefile(source):
        raise ValueError('source must be the Git checkout root')
    commit = git(source, 'rev-parse', 'HEAD').decode().strip()
    if not re.fullmatch('[0-9a-f]{40}', commit):
        raise ValueError('expected a committed SHA1 Git source identity')
    if git(source, 'diff', '--no-ext-diff', '--no-textconv', '--name-only', 'HEAD', '--'):
        raise ValueError('commit tracked source changes before building an SDK')
    if value.get('expected_commit', commit) != commit:
        raise ValueError('source differs from expected_commit')
    entries = git(source, 'ls-tree', '-rz', commit).split(b'\0')
    tracked = []
    for entry in entries:
        if not entry:
            continue
        metadata, name = entry.split(b'\t', 1)
        if metadata.split()[0] not in (b'100644', b'100755'):
            raise ValueError('source snapshot requires regular tracked files, without symlinks/submodules')
        key = name.decode('utf-8', errors='strict')
        path = PurePosixPath(key)
        if path.is_absolute() or any(p in ('', '.', '..') for p in key.split('/')) or '\\' in key:
            raise ValueError('source path is not portable: ' + key)
        tracked.append(key)
    required = {'CMakeLists.txt', 'llm/language-pack.json', 'include/nex/language.h', 'tools/sdk_build.py'}
    if not required <= set(tracked) or len(tracked) > 100000:
        raise ValueError('source is not the current NEX SDK-build checkout')
    cmake = git(source, 'show', commit + ':CMakeLists.txt').decode('utf-8')
    try:
        version_text = git(source, 'show', commit + ':VERSION').decode('utf-8').strip()
        version = (version_text, version_text) if re.fullmatch(r'[0-9]+\.[0-9]+\.[0-9]+', version_text) else None
    except subprocess.CalledProcessError:
        version = re.search(r'project\(NEX VERSION ([0-9.]+)', cmake)
    pack = decode(git(source, 'show', commit + ':llm/language-pack.json'))
    header = git(source, 'show', commit + ':include/nex/language.h').decode('utf-8')
    language = re.search(r'languageVersion\s*=\s*"([^"]+)"', header)
    if not version or not language or pack.get('language_version') != language[1]:
        raise ValueError('committed compiler and language metadata disagree')
    result = {'schema': 'nex.sdk-build-plan/1', 'source': str(source), 'source_commit': commit,
              'source_tree': git(source, 'rev-parse', commit + '^{tree}').decode().strip(),
              'tracked_files': len(tracked), 'toolchain': version[1], 'language': language[1],
              'target': target, 'jobs': jobs, 'output': str(output), 'config': str(config),
              'config_sha256': hashlib.sha256(raw).hexdigest(), 'options': value,
              'python': str(Path(sys.executable).resolve()), 'no_network_during_plan': True,
              'release_qualification': False}
    if with_plugins:
        plugin_inputs = {'tools/package_codex_plugin.py', 'plugins/nex/plugin.json',
                         '.agents/plugins/marketplace.json', '.claude-plugin/marketplace.json',
                         'docs/codex-plugin-install.md'}
        if not plugin_inputs <= set(tracked):
            raise ValueError('committed source lacks the plugin packaging inputs')
        plugin = decode(git(source, 'show', commit + ':plugins/nex/plugin.json'))
        plugin_version = plugin.get('version') if isinstance(plugin, dict) else None
        if not isinstance(plugin_version, str) or not re.fullmatch(r'[0-9]+\.[0-9]+\.[0-9]+', plugin_version):
            raise ValueError('committed NEX plugin needs a release version')
        result['plugin_version'] = plugin_version
    if not target.startswith('linux'):
        if {'image', 'skip_image_build'} & value.keys():
            raise ValueError('container options are Linux-only')
        result['cmake'] = selected_tool(value.get('cmake', 'cmake'))
        result['node'] = selected_tool(value.get('node', 'node'))
        # Keep npm's launcher spelling: npm can be a script whose sibling node is used.
        npm = value.get('npm', 'npm')
        if not isinstance(npm, str) or not npm or '\0' in npm:
            raise ValueError('select a nonempty npm launcher path/name')
        result['npm'] = str(Path(shutil.which(npm) or npm).absolute())
        if not Path(result['npm']).is_file():
            raise ValueError('selected npm launcher is unavailable')
        definitions = value.get('cmake_definitions', {})
        if not isinstance(definitions, dict):
            raise ValueError('cmake_definitions must be an object')
        for key, text in definitions.items():
            if (not isinstance(key, str) or not re.fullmatch('[A-Za-z_][A-Za-z_0-9]*', key) or not isinstance(text, str) or '\0' in text or
                    key in ('CMAKE_INSTALL_PREFIX', 'CMAKE_HOME_DIRECTORY', 'CMAKE_BUILD_TYPE')):
                raise ValueError('invalid/reserved CMake definition: ' + key)
        roots = value.get('deny_read', [])
        if target == 'windows-native' and 'deny_read' in value:
            raise ValueError('deny_read is a macOS-only option')
        if not isinstance(roots, list) or any(not isinstance(p, str) for p in roots):
            raise ValueError('deny_read must be a path list')
        result['deny_read'] = []
        for root in roots:
            path = (config.parent / root).resolve(strict=True)
            if not path.is_dir() or path == Path(path.anchor):
                raise ValueError('deny_read requires existing non-root directories')
            result['deny_read'].append(str(path))
        for name in ('notices', 'npm_cache'):
            text = value.get(name)
            if not isinstance(text, str) or not text:
                raise ValueError(target + ' requires ' + name)
            path = (config.parent / text).resolve(strict=True)
            if not (path.is_file() if name == 'notices' else path.is_dir()):
                raise ValueError('invalid ' + name)
            result[name] = str(path)
        result['notices_sha256'] = digest(result['notices'])
        result['notice_license_sha256'] = notice_inputs(Path(result['notices']), output)
        if target == 'macos-native':
            denied = [source, output/'source', output/'build', output/'installed', *map(Path, result['deny_read'])]
            for name in ('python', 'node', 'npm'):
                tool = Path(result[name]).resolve(strict=True)
                if any(tool == root or root in tool.parents for root in denied):
                    raise ValueError(name + ' must be outside source/build/dependency read-denial roots')
        else:
            result['windows'] = windows_inputs(value.get('windows'), config.parent, value.get('live', False))
            if Path(result['npm']).suffix.lower() in ('.bat', '.cmd'):
                npm_cli = Path(result['npm']).parent / 'node_modules/npm/bin/npm-cli.js'
                if not npm_cli.is_file():
                    raise ValueError('Windows npm requires its installed npm-cli.js')
                result['npm'] = str(npm_cli)
    else:
        if set(value) & {'cmake', 'cmake_definitions', 'notices', 'npm_cache', 'deny_read', 'node', 'npm'}:
            raise ValueError('Linux uses the pinned container rather than native host dependency options')
        result['docker'] = selected_tool('docker')
        if 'image' in value and (not isinstance(value['image'], str) or not value['image'] or value['image'].startswith('-')):
            raise ValueError('image must be an explicit Docker image reference')
    return result


def windows_inputs(value, directory, live):
    paths = {'openssl_prefix', 'wasm_linker', 'host_runtime_bin', 'lldb', 'lldb_dap'}
    if not isinstance(value, dict) or set(value) - paths:
        raise ValueError('expected Windows distribution inputs')
    required = {'openssl_prefix', 'wasm_linker'} | ({'lldb', 'lldb_dap'} if live else set())
    if not required <= value.keys():
        raise ValueError('missing Windows inputs: ' + ', '.join(sorted(required - value.keys())))
    result = {}
    for name in sorted(paths & value.keys()):
        if not isinstance(value[name], str) or not value[name]:
            raise ValueError('expected a path for Windows ' + name)
        path = (directory / value[name]).resolve(strict=True)
        check = path.is_dir() if name in ('openssl_prefix', 'host_runtime_bin') else path.is_file()
        if not check or (name == 'openssl_prefix' and not (path/'bin/openssl.exe').is_file()):
            raise ValueError('invalid Windows ' + name + ': ' + str(path))
        result[name] = str(path)
    return result


def export_source(source, commit, archive, destination):
    with Path(archive).open('xb') as stream:
        subprocess.run(['git', '-C', str(source), 'archive', '--format=tar', commit],
                       stdout=stream, check=True, env=git_environment())
    destination = Path(destination)
    destination.mkdir()
    files = {}
    with tarfile.open(archive, 'r:') as contents:
        for item in contents:
            parts = item.name.rstrip('/').split('/')
            if (item.name.startswith('/') or any(p in ('', '.', '..') for p in parts) or
                    '\\' in item.name or item.mode & 0o7000 or not (item.isdir() or item.isfile())):
                raise ValueError('unsupported source archive member: ' + item.name)
            target = destination.joinpath(*parts)
            if item.isdir():
                target.mkdir(parents=True, exist_ok=True)
            else:
                target.parent.mkdir(parents=True, exist_ok=True)
                with contents.extractfile(item) as original, target.open('xb') as copied:
                    shutil.copyfileobj(original, copied)
                target.chmod(0o755 if item.mode & 0o111 else 0o644)
                files['/'.join(parts)] = {'bytes': item.size, 'sha256': digest(target),
                                         'executable': bool(item.mode & 0o111)}
    return files


def verify_source(root, files):
    observed = {p.relative_to(root).as_posix() for p in Path(root).rglob('*') if p.is_file() or p.is_symlink()}
    if observed != set(files):
        raise ValueError('snapshot file inventory changed')
    for name, row in files.items():
        path = Path(root) / name
        metadata = path.lstat()
        if (not stat.S_ISREG(metadata.st_mode) or metadata.st_size != row['bytes'] or
                (os.name != 'nt' and bool(metadata.st_mode & 0o111) != row['executable']) or
                digest(path) != row['sha256']):
            raise ValueError('snapshot changed: ' + name)


@contextmanager
def windows_temp(output, environment):
    # Fixture projects under the operator's checkout must not inherit its manifest.
    directory = output / 'windows-temp'
    directory.mkdir()
    drive = next((letter + ':' for letter in 'ZYXWVUTSRQPONMLKJIHGFED' if not Path(letter + ':/').exists()), None)
    if drive is None:
        raise ValueError('no Windows drive letter is free for isolated build fixtures')
    subst = Path(os.environ['SystemRoot']) / 'System32/subst.exe'
    subprocess.run([subst, drive, directory], check=True)
    try:
        environment.update({key: drive + '\\' for key in ('TMP', 'TEMP', 'TMPDIR', 'TEMPDIR')})
        yield
    finally:
        subprocess.run([subst, drive, '/d'], check=True)


class Build:
    def __init__(self, selected):
        self.plan = selected
        self.output = Path(selected['output'])
        self.output.mkdir(parents=True, exist_ok=False)
        self.report = {'schema': 'nex.sdk-build/1', 'ok': False, 'plan': selected, 'phases': [],
                       'release_qualification': False, 'physical_devices_qualified': False}
        self.environment = {k: v for k, v in os.environ.items() if not k.startswith(
            ('NEX_', 'PYTHON', 'DYLD_', 'LD_', 'CTEST_', 'CMAKE_')) and k not in ('DESTDIR', 'CC', 'CXX')}
        self.environment['PYTHONDONTWRITEBYTECODE'] = '1'
        self.save()

    def save(self):
        (self.output / 'report.json').write_text(json.dumps(self.report, indent=2) + '\n', encoding='utf-8')

    def command(self, name, argv):
        row = {'name': name, 'command': list(map(str, argv)), 'status': 'running'}
        self.report['phases'].append(row)
        self.save()
        started = time.monotonic()
        try:
            with (self.output / (name + '.stdout')).open('wb') as stdout, \
                 (self.output / (name + '.stderr')).open('wb') as stderr:
                result = subprocess.run(row['command'], cwd=self.output, env=self.environment,
                                        stdout=stdout, stderr=stderr)
            row.update(exit_code=result.returncode, status='passed' if result.returncode == 0 else 'failed')
            if result.returncode:
                raise RuntimeError(name + ' failed; inspect retained stdout/stderr')
        except BaseException as error:
            row.update(status='failed', error=type(error).__name__ + ': ' + str(error))
            raise
        finally:
            row['seconds'] = round(time.monotonic() - started, 3)
            self.save()

    def package_plugins(self, source):
        version = self.plan['plugin_version']
        directory = self.output / 'plugins'
        self.command('plugin-packages', [self.plan['python'], '-B', source / 'tools/package_codex_plugin.py',
                                         '--output', directory])
        stem = 'nex-developer-tools-' + version
        archives = [stem, stem + '-codex', 'nex-programming-' + version]
        files = {name + suffix for name in archives for suffix in ('.zip', '.sha256')}
        files.add(stem + '.inventory.json')
        if {file.name for file in directory.iterdir()} != files:
            raise ValueError('plugin package output does not match the selected version')
        inventory = {name: {'bytes': (directory/name).stat().st_size, 'sha256': digest(directory/name)}
                     for name in sorted(files)}
        for name in archives:
            archive = name + '.zip'
            checksum = inventory[archive]['sha256'] + '  ' + archive + '\n'
            if (directory / (name+'.sha256')).read_text(encoding='ascii') != checksum:
                raise ValueError('plugin checksum does not match ' + archive)
        self.report['plugin_packages'] = {'version': version, 'directory': str(directory), 'files': inventory}
        self.save()

    def build_native(self, source):
        windows = self.plan.get('windows')
        python = self.plan['python']
        options = self.plan['options']
        build, installed = self.output / 'build', self.output / 'installed'
        if digest(self.plan['notices']) != self.plan['notices_sha256']:
            raise ValueError('notice catalogue changed after planning')
        definitions = {**options.get('cmake_definitions', {}), 'CMAKE_BUILD_TYPE': 'Release',
                       'Python3_EXECUTABLE': python, 'NEX_PACKAGE_NOTICES_FILE': self.plan['notices']}
        configure = [self.plan['cmake'], '-S', source, '-B', build]
        native_path = [Path(self.plan['node']).parent]
        if windows:
            configure += ['-G', 'Ninja']
            native_path.extend([Path(windows['openssl_prefix']) / 'bin',
                                Path(windows.get('host_runtime_bin', Path(windows['wasm_linker']).parent))])
            for name in ('lldb', 'lldb_dap'):
                if name in windows:
                    self.environment['NEX_' + name.upper()] = windows[name]
            self.environment.update(NEX_PYTHON=python, PYTHONUTF8='1')
            self.environment['PATH'] = os.pathsep.join([*map(str, native_path), self.environment.get('PATH', '')])
        configure += ['-D' + key + '=' + text for key, text in sorted(definitions.items())]
        self.command('configure', configure)
        self.command('build', [self.plan['cmake'], '--build', build, '-j', self.plan['jobs']])
        dependencies = self.output / 'web-dependencies'
        dependencies.mkdir()
        for name in ('package.json', 'package-lock.json'):
            shutil.copyfile(source / 'web' / name, dependencies / name)
        npm = [self.plan['npm']]
        if windows and Path(self.plan['npm']).suffix.lower() in ('.js', '.cjs', '.mjs'):
            npm.insert(0, self.plan['node'])
        if not windows:
            self.environment['PATH'] = str(native_path[0]) + os.pathsep + self.environment.get('PATH', '')
        self.environment.update(NEX_NODE=self.plan['node'], NEX_NPM=self.plan['npm'],
                                NEX_NPM_CACHE=self.plan['npm_cache'], npm_config_offline='true')
        self.command('locked-web', [*npm, '--prefix', dependencies, 'ci', '--offline',
                     '--cache', self.plan['npm_cache'], '--ignore-scripts', '--no-audit', '--no-fund'])
        self.environment['NEX_TSC'] = str(dependencies / 'node_modules/typescript/bin/tsc')
        self.command('source-tests', [python, '-B', source / 'tools/ci/ctest.py', '--build', build,
            '--output', self.output / 'source-tests', '--tier', 'full', '--jobs', str(self.plan['jobs']),
            '--ctest', Path(self.plan['cmake']).with_name('ctest.exe' if windows else 'ctest')])
        self.command('install', [self.plan['cmake'], '--install', build, '--prefix', installed])
        self.environment.pop('NEX_TSC', None)
        shared = ['--sdk', installed, '--notices', self.plan['notices'], '--output', self.output / 'distribution',
                  '--npm-cache', self.plan['npm_cache'], '--node', self.plan['node'], '--npm', self.plan['npm']]
        if windows:
            argv = [python, '-B', source/'tools/windows/sdk_distribution.py', *shared]
            for name, value in windows.items():
                argv += ['--' + name.replace('_', '-'), value]
        else:
            roots = list(dict.fromkeys([self.plan['source'], str(source), str(build), str(installed), *self.plan['deny_read']]))
            argv = [python, '-B', source/'tools/macos/bundle.py', *shared, '--python', python, '--include-component-inputs']
            for root in roots:
                argv += ['--deny-read', root]
            for probe in (Path(self.plan['source']) / 'LICENSE', source / 'LICENSE', build / 'CMakeCache.txt'):
                argv += ['--deny-probe', probe]
        if options.get('live'):
            argv.append('--live')
        self.command('distribution', argv)

    def release_compatibility(self, source, archive):
        import sdk_archive
        import sdk_compatibility

        options = self.plan['release']
        record, baseline = (Path(options[key]) for key in ('baseline_record', 'baseline_archive'))
        qualified = sdk_compatibility.archive_input(record, baseline)
        if not qualified.target or not re.fullmatch(r'[1-9][0-9]*\.[0-9]+\.[0-9]+', qualified.version):
            raise ValueError('release compatibility needs an archive from a qualified stable SDK')
        self.environment.update(NEX_TSC=options['tsc'], NEX_NODE=options['node'])
        evidence = self.output / 'release-compatibility'
        with tempfile.TemporaryDirectory(prefix='release-compat-', dir=self.output) as temporary:
            bundle = sdk_archive.restore(archive['path'], Path(temporary)/'sdk', archive['sha256'])
            self.command('release-compatibility', [self.plan['python'], '-B', source / 'tools/sdk_compatibility.py',
                '--release-record', record, '--baseline-archive', baseline,
                '--candidate-archive', archive['path'], '--candidate-bundle', bundle, '--output', evidence])
        report = evidence / 'report.json'
        receipt = decode(report.read_bytes())
        if (receipt.get('ok') is not True or receipt.get('baseline_archive_sha256') != qualified.provenance['archive_sha256']
                or receipt.get('candidate_archive', {}).get('archive_sha256') != archive['sha256']):
            raise ValueError('release compatibility receipt does not match the selected SDK archives')
        self.report['release_compatibility'] = {'ok': True, 'baseline_toolchain': qualified.version,
            'baseline_archive_sha256': qualified.provenance['archive_sha256'], 'report_sha256': digest(report)}

    def run(self):
        started = time.monotonic()
        source = self.output / 'source'
        options = self.plan['options']
        python = self.plan['python']
        try:
            files = export_source(self.plan['source'], self.plan['source_commit'], self.output / 'source.tar', source)
            if len(files) != self.plan['tracked_files']:
                raise ValueError('exported snapshot differs from committed file count')
            self.report['source_inventory'] = files
            self.save()
            if digest(self.plan['config']) != self.plan['config_sha256']:
                raise ValueError('build configuration changed after planning')
            if 'plugin_version' in self.plan:
                self.package_plugins(source)
            if self.plan['target'].startswith('linux'):
                arch = self.plan['target'].split('-')[1]
                check = [python, '-B', source / 'tools/linux/check.py', '--source', source,
                         '--output', self.output / 'linux', '--tier', 'full', '--arch', arch,
                         '--jobs', self.plan['jobs']]
                if options.get('skip_image_build'):
                    check.append('--skip-image-build')
                if options.get('image'):
                    check += ['--image', options['image']]
                self.command('source-and-installed', check)
                status = decode((self.output / 'linux/verification.json').read_bytes())
                if status.get('ok') is not True or status.get('tier') != 'full' or status.get('ctest', {}).get('ok') is not True:
                    raise ValueError('complete source/installed verification did not pass')
                image = decode((self.output / 'linux/environment.json').read_bytes())['image_id']
                self.command('distribution', [python, '-B', source / 'tools/linux/bundle.py', '--source', source,
                    '--sdk', self.output / 'linux/sdk', '--output', self.output / 'distribution',
                    '--arch', arch, '--toolchain-image', image])
            elif self.plan['target'] == 'windows-native':
                with windows_temp(self.output, self.environment):
                    self.build_native(source)
            else:
                self.build_native(source)
            distribution = decode((self.output / 'distribution/verification.json').read_bytes())
            archive = distribution.get('archive', {})
            if distribution.get('ok') is not True or not archive or digest(archive['path']) != archive['sha256']:
                raise ValueError('distribution archive did not pass its maintained workflow')
            if 'release' in self.plan:
                self.release_compatibility(source, archive)
            verify_source(source, files)
            if digest(self.plan['config']) != self.plan['config_sha256']:
                raise ValueError('build configuration changed during execution')
            if 'notices' in self.plan:
                if digest(self.plan['notices']) != self.plan['notices_sha256'] or any(
                        digest(path) != pin for path, pin in self.plan['notice_license_sha256'].items()):
                    raise ValueError('notice inputs changed during execution')
            self.report.update(ok=True, archive=archive, distribution_report_sha256=digest(
                self.output / 'distribution/verification.json'), source_snapshot_unchanged=True)
        except BaseException as error:
            self.report['error'] = type(error).__name__ + ': ' + str(error)
            raise
        finally:
            self.report['seconds'] = round(time.monotonic() - started, 3)
            self.save()
        return self.report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('action', choices=('plan', 'run', 'release'))
    parser.add_argument('--config', type=Path, required=True)
    parser.add_argument('--source', type=Path, default=ROOT)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--with-plugins', action='store_true', help='Also build the catalog, Codex and standalone skill ZIPs')
    parser.add_argument('--baseline-record', type=Path)
    parser.add_argument('--baseline-archive', type=Path)
    parser.add_argument('--compatibility-tsc', type=Path, help='Installed TypeScript CLI for release compatibility')
    parser.add_argument('--compatibility-node', default='node')
    args = parser.parse_args()
    release_inputs = (args.baseline_record, args.baseline_archive, args.compatibility_tsc)
    if args.action == 'release' and not all(release_inputs):
        parser.error('release requires --baseline-record, --baseline-archive and --compatibility-tsc')
    if args.action != 'release' and any(release_inputs):
        parser.error('baseline inputs are used by the release action')
    try:
        selected = plan(args.config, args.source, args.output, with_plugins=args.with_plugins)
        if args.action == 'release':
            selected['release'] = {'baseline_record': str(args.baseline_record.resolve(strict=True)),
                'baseline_archive': str(args.baseline_archive.resolve(strict=True)),
                'tsc': str(args.compatibility_tsc.resolve(strict=True)),
                'node': selected_tool(args.compatibility_node)}
        result = selected if args.action == 'plan' else Build(selected).run()
        print(json.dumps(result if args.action == 'plan' else
            {key: result[key] for key in ('ok', 'archive', 'plugin_packages', 'seconds', 'release_qualification', 'release_compatibility')
             if key in result}, indent=2))
        return 0
    except (OSError, ValueError, RuntimeError, KeyError, TypeError, subprocess.SubprocessError) as error:
        print(json.dumps({'ok': False, 'error': str(error)}), file=sys.stderr)
        return 1


if __name__ == '__main__':
    raise SystemExit(main())
