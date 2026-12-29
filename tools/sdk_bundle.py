#!/usr/bin/env python3
"""Assemble a relocatable macOS/Linux development SDK from an installed SDK.

Only copies are rewritten. Platform C/C++ SDK/runtime, Python, Node/npm and
host debugger remain prerequisites. See docs/sdk.md for acceptance.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import re
import shutil
import subprocess
import sys

PYTHON_REQUIREMENT = 'Python 3.10+'


def run(arguments, **options):
    result = subprocess.run(list(map(str, arguments)), capture_output=True, text=True, **options)
    if result.returncode:
        raise RuntimeError(f'command failed (exit {result.returncode}): ' + repr(list(map(str, arguments))) + '\n' + result.stdout + result.stderr)
    return result.stdout


def sha256(path):
    digest = hashlib.sha256()
    with path.open('rb') as source:
        for block in iter(lambda: source.read(1024 * 1024), b''):
            digest.update(block)
    return digest.hexdigest()


def selected_wasm_linker(doctor, environment):
    """Package the explicit linker used by Wasm builds, even with no CMake default."""
    if 'NEX_WASM_LD' not in environment:
        return doctor
    selected = shutil.which(environment['NEX_WASM_LD'], path=environment.get('PATH'))
    if not selected:
        raise ValueError('NEX_WASM_LD must select an executable LLVM 22.1 wasm-ld')
    # Keep the selected filename for multicall LLVM tools' argv[0] dispatch.
    try:
        version = run([selected, '--version'], env=environment, timeout=30)
    except (OSError, RuntimeError, subprocess.TimeoutExpired) as error:
        raise ValueError('NEX_WASM_LD requires a runnable wasm-ld from LLVM 22.1.x') from error
    if 'LLD 22.1.' not in version:
        raise ValueError('NEX_WASM_LD requires wasm-ld from LLVM 22.1.x')
    return {**doctor, 'wasm_linker': str(Path(selected).absolute())}


def system_path(path):
    return str(path).startswith(('/usr/lib/', '/System/Library/'))


MACOS_FLOAT_HEADER_SHA256='f0657a33777c5c9ce20516428a73dee88194e8482e35789fe5e46fec23ddc2ea'


def patch_macos_float_header(path):
    """Forward Apple's partial float.h request without setting libc++'s guard.

    This modifies only the bundle's private, byte-pinned LLVM22 header. Both
    include orders must retain FLT/DBL constants and INFINITY/NAN. Reordering
    includes alone makes one set disappear on the current Apple SDK.
    """
    path=Path(path)
    if not path.exists():
        return None
    before=sha256(path)
    if before!=MACOS_FLOAT_HEADER_SHA256:
        raise ValueError('unqualified macOS libc++ float.h; preserve source and qualify this header before packaging: '+before)
    data=path.read_bytes();guard=b'#ifndef _LIBCPP_FLOAT_H\n';end=b'#endif // _LIBCPP_FLOAT_H\n'
    if data.count(guard)!=1 or data.count(end)!=1 or not data.rstrip().endswith(end.rstrip()):
        raise ValueError('macOS libc++ float.h guard structure differs')
    prefix=(b'// NEX LLVM22 compatibility: Apple math.h may request only INFINITY/NAN.\n'
            b'#if defined(__need_infinity_nan)\n'
            b'#  include_next <float.h>\n'
            b'#else\n')
    patched=data.replace(guard,prefix+guard)+b'#endif // __need_infinity_nan\n'
    path.write_bytes(patched)
    return {'schema':'nex.macos-libcxx-float-compat/1','source_sha256':before,'patched_sha256':sha256(path),
            'change':'Forward __need_infinity_nan outside the ordinary libc++ header guard; retain the complete original header.'}


def macho(path):
    with path.open('rb') as source:
        magic = source.read(4)
    if magic not in (b'\xfe\xed\xfa\xce', b'\xce\xfa\xed\xfe', b'\xfe\xed\xfa\xcf',
                     b'\xcf\xfa\xed\xfe', b'\xca\xfe\xba\xbe', b'\xca\xfe\xba\xbf'):
        return False
    # Universal static archives also use FAT_MAGIC. Their OBJECT members are
    # not loadable images and must never be passed to codesign/install_name_tool.
    return bool(re.search(r'\b(EXECUTE|DYLIB|BUNDLE|DYLINKER)\b', run(['/usr/bin/otool', '-hv', path])))


class DebianNotices:
    """Ownership metadata only; never runs package-supplied maintainer scripts."""
    def __init__(self, components):
        self.components, self.owners, self.packages = components, {}, {}
        for listing in Path('/var/lib/dpkg/info').glob('*.list'):
            for name in listing.read_text().splitlines():
                if name.startswith('/'):
                    self.owners.setdefault(name, listing.name[:-5])

    def component(self, source):
        owner = self.owners.get(str(source))
        if owner is None:
            raise ValueError('unmanaged external file needs explicit component/notice: ' + str(source))
        if owner not in self.packages:
            fields = run(['dpkg-query', '-W', '-f=${Version}\n${source:Package}\n${source:Version}\n${Homepage}', owner]).splitlines()
            copyright_file = Path('/usr/share/doc') / owner.split(':')[0] / 'copyright'
            if not copyright_file.is_file():
                raise ValueError('missing installed copyright metadata for ' + owner)
            text = copyright_file.read_text()
            licenses = [str(copyright_file.resolve())]
            for name in sorted(set(re.findall(r'/usr/share/common-licenses/([A-Za-z0-9_.+-]+)', text))):
                path = Path('/usr/share/common-licenses') / name
                if path.is_file():
                    licenses.append(str(path.resolve()))
            component = {'name': 'deb-' + owner.replace(':', '_'), 'version': fields[0],
                         'url': fields[3] if len(fields) > 3 and fields[3] else 'https://packages.ubuntu.com/noble/' + owner.split(':')[0],
                         'package': owner, 'source_package': fields[1], 'source_version': fields[2],
                         'roots': [], 'license_files': list(dict.fromkeys(licenses))}
            if any(item['name'] == component['name'] for item in self.components):
                raise ValueError('automatic notice component name collision: ' + component['name'])
            self.components.append(component)
            self.packages[owner] = component
        component = self.packages[owner]
        component['roots'].append(str(source))
        return component['name']


class Bundle:
    def __init__(self, sdk, output, notices, dpkg_notices=False, allow_empty=False):
        self.sdk, self.output = sdk, output
        self.origins, self.images, self.destinations, self.dependencies = {}, {}, {}, {}
        self.minimum_os = (0,)
        self.system_libraries = set()
        self.components = json.loads(notices.read_text())
        if self.components.get('schema') != 'nex.sdk-notices/1' or not isinstance(self.components.get('components'), list) or (not self.components['components'] and not dpkg_notices and not allow_empty):
            raise ValueError('expected nex.sdk-notices/1 with nonempty components')
        names = set()
        for component in self.components['components']:
            name = component['name']
            if not re.fullmatch('[a-zA-Z0-9_.-]{1,80}', name) or name in ('.', '..') or name in names:
                raise ValueError('invalid/duplicate notice component name')
            names.add(name)
            if not component.get('version') or not component.get('url') or not component.get('roots') or not component.get('license_files'):
                raise ValueError('component needs version, url, roots and license_files: ' + name)
            component['roots'] = [str((notices.parent / root).resolve(strict=True)) for root in component['roots']]
            component['license_files'] = [str((notices.parent / file).resolve(strict=True)) for file in component['license_files']]
        self.debian = DebianNotices(self.components['components']) if dpkg_notices else None
        self.component_cache = {}

    def component(self, source):
        if source in self.component_cache:
            return self.component_cache[source]
        matches = [(len(root), component['name']) for component in self.components['components']
                   for root in component['roots'] if source == Path(root) or Path(root) in source.parents]
        if not matches:
            if not self.debian:
                raise ValueError('no component/license provenance for external file: ' + str(source))
            name = self.debian.component(source)
        else:
            name = max(matches)[1]
        self.component_cache[source] = name
        return name

    def external(self, source, destination):
        source = source.resolve(strict=True)
        relative = destination.relative_to(self.output).as_posix()
        provenance = {'source': str(source), 'source_sha256': sha256(source), 'component': self.component(source)}
        if destination.exists():
            if self.origins.get(relative) != provenance:
                raise ValueError('bundle destination collision: ' + relative)
            return
        destination.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(source, destination)
        self.origins[relative] = provenance

    def external_tree(self, source, destination):
        visited = set()
        def copy(directory, target):
            real = directory.resolve(strict=True)
            if real in visited:
                raise ValueError('cycle/duplicate directory in external component: ' + str(directory))
            visited.add(real)
            target.mkdir(parents=True, exist_ok=True)
            for entry in sorted(directory.iterdir()):
                if entry.is_dir():
                    copy(entry, target / entry.name)
                elif entry.is_file():
                    self.external(entry, target / entry.name)
                else:
                    raise ValueError('unsupported external input: ' + str(entry))
            visited.remove(real)
        copy(source, destination)

    def copy_standalone_libraries(self, doctor):
        """Include regular archives alongside the normal application link inputs.

        Use the normal component and notice inventory for every added file.
        Never copy thin archive indexes that point back into the host build.
        """
        def copy_archive(source, target):
            with source.open('rb') as archive:
                if archive.read(8) != b'!<arch>\n':
                    raise ValueError('standalone requires a regular static archive: ' + str(source))
            run([doctor['native_archiver'], 't', source], timeout=30)
            self.external(source, target)

        prefix = doctor.get('standalone_openssl_root')
        if prefix:
            original = Path(prefix).resolve(strict=True)
            dest = self.output / 'lib/nex/standalone'
            for library in ('libssl.a', 'libcrypto.a'):
                copy_archive(original / 'lib' / library, dest / 'lib' / library)
            self.external_tree(original / 'include/openssl', dest / 'include/openssl')
        for key, name in (('native_sqlite_library', 'libsqlite3.a'),
                          ('native_openssl_ssl', 'libssl.a'),
                          ('native_openssl_crypto', 'libcrypto.a')):
            if prefix and key.startswith('native_openssl_'):
                continue
            selected = Path(doctor[key]).resolve(strict=True)
            sibling = selected.with_name(name)
            # Some targets ship only shared libraries. The SDK still supports
            # ordinary builds and diagnoses a missing archive when requested.
            if selected.suffix != '.a' and sibling.is_file():
                copy_archive(sibling, self.output / 'lib/nex/host' / name)

    def image_info(self, source):
        commands = run(['/usr/bin/otool', '-l', source]).splitlines()
        rpaths, identifier = [], None
        command = ''
        for line in commands:
            line = line.strip()
            if line.startswith('cmd '):
                command = line[4:]
            if command == 'LC_RPATH' and line.startswith('path '):
                rpaths.append(line[5:].rsplit(' (offset ', 1)[0])
            if command == 'LC_ID_DYLIB' and line.startswith('name '):
                identifier = line[5:].rsplit(' (offset ', 1)[0]
            if command == 'LC_BUILD_VERSION' and line.startswith('minos '):
                self.minimum_os = max(self.minimum_os, tuple(map(int, line.split()[1].split('.'))))
            if command == 'LC_VERSION_MIN_MACOSX' and line.startswith('version '):
                self.minimum_os = max(self.minimum_os, tuple(map(int, line.split()[1].split('.'))))
        dependencies = []
        for line in run(['/usr/bin/otool', '-L', source]).splitlines()[1:]:
            if line.startswith('\t') and ' (compatibility version ' in line:
                dependency = line.strip().split(' (compatibility version ', 1)[0]
                if dependency != identifier and dependency not in dependencies:
                    dependencies.append(dependency)
        return dependencies, list(dict.fromkeys(rpaths)), identifier

    def dependency_target(self, source):
        # Application module bundles can already inventory an image at a fixed
        # relative path. Reuse that destination rather than copying it twice.
        return self.destinations.get(source, self.output / 'lib/nex/host' / source.name)

    def collect(self, source, destination, executable, inherited=()):
        source = source.resolve(strict=True)
        if source in self.images:
            if self.images[source]['destination'] != destination:
                raise ValueError('duplicate executable/library identity: ' + str(source))
            return
        dependencies, rpaths, identifier = self.image_info(source)
        def expand(value):
            return value.replace('@loader_path', str(source.parent)).replace('@executable_path', str(executable.parent))
        search = [Path(expand(path)) for path in rpaths] + list(inherited)
        image = {'destination': destination, 'rpaths': rpaths, 'id': identifier, 'dependencies': {}}
        self.images[source] = image
        for dependency in dependencies:
            if system_path(dependency):
                self.system_libraries.add(dependency)
                continue
            if dependency.startswith('@rpath/'):
                candidates = [path / dependency[len('@rpath/'):] for path in search]
            else:
                candidates = [Path(expand(dependency))]
            resolved = next((path.resolve() for path in candidates if path.is_file()), None)
            if resolved is None:
                raise ValueError('unresolved dependency ' + dependency + ' of ' + str(source))
            target = self.dependency_target(resolved)
            self.external(resolved, target)
            image['dependencies'][dependency] = target
            self.destinations[resolved] = target
            self.collect(resolved, target, executable, search)

    def assemble(self):
        environment = dict(os.environ, NEX_RESOURCE_DIR=str(self.sdk / 'share/nex'))
        environment.pop('NEX_CLANG', None)
        doctor = json.loads(run([self.sdk / 'bin/nex', 'doctor', '--json'], env=environment))
        doctor = selected_wasm_linker(doctor, environment)
        if doctor.get('sdk_manifest') or not doctor.get('native_archiver'):
            raise ValueError('input must be an unbundled installed SDK with host-tool discovery (0.27+)')
        shutil.copytree(self.sdk, self.output, symlinks=True)
        if any(path.is_symlink() for path in self.output.rglob('*')):
            raise ValueError('input SDK contains symlinks; install a plain development SDK first')
        llvm = Path(doctor['native_compiler']).resolve().parent.parent
        tools = {'compiler': 'clang++', 'archiver': 'llvm-ar', 'debug_packager': 'dsymutil'}
        if doctor.get('wasm_linker'):
            tools['wasm_linker'] = 'wasm-ld'
        configuration = {'schema': 'nex.sdk-host/1', 'tools': {}}
        for key, name in tools.items():
            target = self.output / 'libexec/nex/llvm/bin' / name
            original = Path(doctor[{'compiler': 'native_compiler', 'archiver': 'native_archiver', 'debug_packager': 'native_debug_packager', 'wasm_linker': 'wasm_linker'}[key]])
            self.external(original, target)
            configuration['tools'][key] = target.relative_to(self.output).as_posix()
        resource = Path(run([doctor['native_compiler'], '-print-resource-dir'], env=environment).strip())
        self.external_tree(resource, self.output / 'libexec/nex/llvm/lib/clang' / resource.name)
        self.external_tree(llvm / 'include/c++/v1', self.output / 'libexec/nex/llvm/include/c++/v1')
        float_compat=patch_macos_float_header(self.output / 'libexec/nex/llvm/include/c++/v1/float.h')
        if float_compat is not None:
            receipt=self.output/'share/nex/licenses/sdk/llvm22-float-compat.json'
            receipt.parent.mkdir(parents=True,exist_ok=True)
            receipt.write_text(json.dumps(float_compat,indent=2)+'\n')
        # Darwin Clang passes this path to Apple's linker, including ordinary
        # non-LTO links. Retain it when supplied by the selected LLVM package.
        lto = llvm / 'lib/libLTO.dylib'
        if lto.is_file():
            self.external(lto, self.output / 'libexec/nex/llvm/lib/libLTO.dylib')
        includes = self.output / 'lib/nex/deps/include'
        for name in ['sqlite3.h', 'sqlite3ext.h']:
            self.external(Path(doctor['native_sqlite_include']) / name, includes / name)
        self.external_tree(Path(doctor['native_openssl_include']) / 'openssl', includes / 'openssl')
        # All copied runtime dylibs join the closure, even if not needed by NEX's
        # default compile flags. Static compiler-rt archives remain unmodified.
        initial = [(self.sdk / 'bin/nex', self.output / 'bin/nex')]
        for relative, origin in list(self.origins.items()):
            if macho(self.output / relative):
                initial.append((Path(origin['source']), self.output / relative))
        for source, destination in initial:
            self.collect(source, destination, source)
        for key in ['native_sqlite_library', 'native_openssl_ssl', 'native_openssl_crypto']:
            source = Path(doctor[key]).resolve()
            target = self.output / 'lib/nex/host' / source.name
            self.external(source, target)
            self.destinations[source] = target
            self.collect(source, target, source)
        configuration['sqlite'] = {'include': includes.relative_to(self.output).as_posix(),
                                   'library': str(self.destinations[Path(doctor['native_sqlite_library']).resolve()].relative_to(self.output))}
        configuration['openssl'] = {'include': includes.relative_to(self.output).as_posix(),
                                    **{name: str(self.destinations[Path(doctor[field]).resolve()].relative_to(self.output))
                                       for name, field in [('ssl', 'native_openssl_ssl'), ('crypto', 'native_openssl_crypto')]}}
        self.copy_standalone_libraries(doctor)
        self.relocate_macho()
        # Darwin can resolve a clang -> clang++ symlink before driver dispatch,
        # which makes -std=c11 fail. Keep distinct names for the signed image
        # in the same directory so both drivers retain their loader paths.
        cxx = configuration['tools']['compiler']
        cc = 'libexec/nex/llvm/bin/clang'
        shutil.copy2(self.output / cxx, self.output / cc)
        self.origins[cc] = dict(self.origins[cxx])
        run(['/usr/bin/codesign', '--verify', self.output / cc])
        return self.finish(configuration, doctor, {
            'platform': 'macos', 'minimum_macos': '.'.join(map(str, self.minimum_os)),
            'external_prerequisites': ['Apple command line tools/SDK and system C++ runtime/linker',
                                       PYTHON_REQUIREMENT, 'Node.js/npm for browser builds', 'host LLDB/lldb-dap for live debugging'],
            'modifications': 'Non-system Mach-O loads rewritten to bundle-relative loader paths; ad hoc signatures refreshed. Private LLVM22 float.h forwards Apple partial INFINITY/NAN requests; exact source/patched hashes recorded in licenses/sdk/llvm22-float-compat.json. Source installations unchanged.'})

    def relocate_macho(self):
        for source, image in self.images.items():
            destination = image['destination']
            arguments = ['/usr/bin/install_name_tool']
            for old, dependency in image['dependencies'].items():
                relative = os.path.relpath(dependency, destination.parent)
                arguments += ['-change', old, '@loader_path/' + relative]
            for old in image['rpaths']:
                arguments += ['-delete_rpath', old]
            if image['id']:
                arguments += ['-id', '@rpath/' + destination.name]
            if len(arguments) > 1:
                run([*arguments, destination])
            run(['/usr/bin/codesign', '--force', '--sign', '-', destination])
            run(['/usr/bin/codesign', '--verify', destination])
            actual, rpaths, _ = self.image_info(destination)
            if rpaths:
                raise ValueError('unexpected remaining rpaths: ' + str(destination))
            for dependency in actual:
                if system_path(dependency):
                    continue
                resolved = Path(dependency.replace('@loader_path', str(destination.parent))).resolve()
                if not dependency.startswith('@loader_path/') or self.output not in resolved.parents or not resolved.is_file():
                    raise ValueError('external dependency remains: ' + dependency)

    def copy_notices(self, directory="share/nex/licenses/sdk", *, output=None):
        output = self.output if output is None else output
        installed_components = []
        used = {item['component'] for item in self.origins.values()} | getattr(self,'linked_components',set())
        for component in self.components['components']:
            if component['name'] not in used:
                continue
            notice = {key: component[key] for key in ['name', 'version', 'url', 'package', 'source_package', 'source_version'] if key in component}
            notice['license_files'] = []
            for index, filename in enumerate(component['license_files']):
                source = Path(filename)
                source.read_text()  # Require complete UTF-8 notice text.
                target = output / directory / component['name'] / (str(index) + '-' + source.name)
                target.parent.mkdir(parents=True, exist_ok=True)
                if target.is_symlink() or (target.exists() and (not target.is_file() or sha256(target) != sha256(source))):
                    raise ValueError('bundle notice destination collision: ' + target.relative_to(output).as_posix())
                shutil.copy2(source, target)
                notice['license_files'].append({'path': target.relative_to(output).as_posix(), 'sha256': sha256(target)})
            installed_components.append(notice)
        return installed_components

    def inventory(self):
        files = {}
        for path in sorted(self.output.rglob('*')):
            relative = path.relative_to(self.output).as_posix()
            if path.is_symlink():
                if self.output not in path.resolve(strict=True).parents:
                    raise ValueError('escaping bundle symlink: ' + relative)
                files[relative] = {'symlink': str(path.readlink())}
            elif path.is_file():
                files[relative] = {'sha256': sha256(path), 'bytes': path.stat().st_size,
                                   'executable': bool(path.stat().st_mode & 0o111), **self.origins.get(relative, {})}
        return files

    def finish(self, configuration, doctor, details):
        installed_components = self.copy_notices()
        (self.output / 'share/nex/sdk-host.json').write_text(json.dumps(configuration, indent=2) + '\n')
        files = self.inventory()
        report = {'schema': 'nex.sdk-bundle/1', 'ok': True, 'toolchain': doctor['version'], 'language': doctor['language'],
                  'host': doctor['host'], 'system_libraries': sorted(self.system_libraries),
                  'components': installed_components, **details,
                  'acceptance_passed': False, 'files': files}
        (self.output / 'share/nex/sdk-bundle.json').write_text(json.dumps(report, indent=2) + '\n')
        return report


class WindowsBundle(Bundle):
    """Capture a checked PE dependency closure adjacent to its executable."""
    def select_openssl_prefix(self, prefix, doctor):
        if prefix is None:
            return None
        prefix = prefix.resolve(strict=True)
        expected = {'native_openssl_include': prefix / 'include',
                    'native_openssl_ssl': prefix / 'lib/libssl.a',
                    'native_openssl_crypto': prefix / 'lib/libcrypto.a'}
        for field, path in expected.items():
            if Path(doctor[field]).resolve(strict=True) != path.resolve(strict=True):
                raise ValueError('--windows-openssl-prefix must match the selected native headers and static libraries: ' + field)
        files = [prefix / 'bin' / name for name in
                 ('openssl.exe', 'libssl-3-x64.dll', 'libcrypto-3-x64.dll')]
        modules = prefix / 'lib/ossl-modules'
        if any(not path.is_file() for path in files) or not modules.is_dir():
            raise ValueError('selected Windows OpenSSL prefix needs its CLI, both DLLs and provider modules')
        configuration = prefix / 'etc/ssl/openssl.cnf'
        if not configuration.is_file() or not configuration.stat().st_size:
            raise ValueError('selected Windows OpenSSL prefix needs etc/ssl/openssl.cnf; install OpenSSL install_ssldirs')
        # This explicit cohort overrides identical-basename DLLs in the LLVM
        # dependency roots. No process PATH or working-directory search occurs.
        self.pe_selected_imports = {path.name.lower(): path for path in files[1:]}
        return prefix

    def dependency_target(self, source):
        return getattr(self,'pe_directory',self.output/'bin')/source.name

    def collect_pe(self, source, destination, _directory=None):
        from windows_pe import inspect, system_directory
        source=source.resolve(strict=True);destination=Path(destination)
        info=inspect(source)
        visited=getattr(self,'pe_visited',set());self.pe_visited=visited
        if (source,destination) in visited:return
        visited.add((source,destination))
        if len(self.images)>=4096:raise ValueError('PE dependency count exceeds bound')
        self.images[source]=info;self.destinations[source]=destination
        directory=_directory or getattr(self,'pe_directory',destination.parent)
        system=system_directory()
        for name in info['imports']:
            if name in ('msys-2.0.dll','cygwin1.dll'):raise ValueError('non-native Windows runtime dependency: '+name)
            # API-set contracts and the real Windows system directory remain
            # explicit OS prerequisites. No PATH/CWD DLL search is performed.
            if name.startswith(('api-ms-win-','ext-ms-win-')):
                self.system_libraries.add(name);continue
            if (system/name).is_file():
                self.system_libraries.add(name);continue
            candidates={}
            roots=[source.parent]
            for component in self.components['components']:
                for value in component['roots']:
                    root=Path(value)
                    if root.is_file():
                        if root.name.lower()==name:candidates[root.resolve(strict=True)]=root
                    else:roots.extend((root,root/'bin',root/'lib'))
            for root in roots:
                candidate=root/name
                if candidate.is_file():candidates[candidate.resolve(strict=True)]=candidate
            if not candidates:raise ValueError('unresolved PE dependency '+name+' from '+str(source)+'; explicit component/license provenance is required')
            # The owning image's adjacent DLL is the native loader's first
            # selected candidate. Other roots may supply one identical image.
            adjacent=(source.parent/name)
            contexts=[root/name for root in getattr(self,'pe_contexts',{}).get(source,[]) if (root/name).is_file()]
            selected=getattr(self,'pe_selected_imports',{}).get(name)
            if selected is not None:dependency=selected.resolve(strict=True)
            elif adjacent.is_file():dependency=adjacent.resolve(strict=True)
            elif contexts:
                if len({sha256(path) for path in contexts})!=1:raise ValueError('ambiguous declared PE context: '+name)
                dependency=contexts[0].resolve(strict=True)
            else:
                hashes={sha256(path) for path in candidates}
                if len(hashes)!=1:raise ValueError('ambiguous PE import: '+name)
                dependency=sorted(candidates)[0]
            if inspect(dependency)['machine']!=info['machine']:raise ValueError('PE dependency machine differs: '+name)
            target=directory/dependency.name
            self.external(dependency,target);self.destinations[dependency]=target
            self.collect_pe(dependency,target,directory)

    def assemble(self, openssl_prefix=None):
        environment={**os.environ,'NEX_RESOURCE_DIR':str(self.sdk/'share/nex')}
        for name in ('NEX_CLANG','NEX_WASM_CLANG'):environment.pop(name,None)
        source=self.sdk/'bin/nex.exe'
        doctor=json.loads(run([source,'doctor','--json'],env=environment))
        doctor=selected_wasm_linker(doctor,environment)
        if doctor.get('sdk_manifest') or doctor.get('native_windows_runtime')!='ucrt-static':
            raise ValueError('input must be an unbundled native Windows UCRT SDK')
        openssl_prefix=self.select_openssl_prefix(openssl_prefix,doctor)
        shutil.copytree(self.sdk,self.output,symlinks=False)
        # Without an SDK manifest or a Wasm override, this compiler is the
        # build's NEX_CLANG from LLVM_TOOLS_BINARY_DIR. Its directory is the
        # declared LLVM runtime context for the unbundled NEX host.
        self.pe_contexts={source.resolve(strict=True):[Path(doctor['wasm_compiler']).parent]}
        self.collect_pe(source,self.output/'bin/nex.exe')
        configuration={'schema':'nex.sdk-host/1','tools':{}}
        selections=[('compiler','native_compiler','clang++.exe'),('archiver','native_archiver','llvm-ar.exe'),
                    ('linker','native_linker','ld.lld.exe')]
        for key,field,name in selections:
            original=Path(doctor[field]);target=self.output/'libexec/nex/native/bin'/name
            self.external(original,target);self.collect_pe(original,target)
            configuration['tools'][key]=target.relative_to(self.output).as_posix()
        native=Path(doctor['native_compiler'])
        for name in ('clang.exe','clang-'+doctor['llvm'].split('.')[0]+'.exe','llvm-rc.exe','llvm-cvtres.exe',
                     'llvm-nm.exe','llvm-readobj.exe'):
            original=native.parent/name;target=self.output/'libexec/nex/native/bin'/name
            self.external(original,target);self.collect_pe(original,target)
        # MinGW Clang locates libc++ headers relative to its executable, even
        # when the C runtime sysroot was selected explicitly.
        self.external_tree(native.parent.parent/'include/c++',self.output/'libexec/nex/native/include/c++')
        for config in sorted(native.parent.glob('*.cfg')):
            self.external(config,self.output/'libexec/nex/native/bin'/config.name)
        resource=Path(run([native,'-print-resource-dir'],env=environment).strip())
        self.external_tree(resource,self.output/'libexec/nex/native/lib/clang'/resource.name)
        # Retain the actual target SDK as regular files, following only the
        # operator-selected SDK's include aliases while copying their bytes.
        sysroot=self.output/'lib/nex/windows/sysroot'
        self.external_tree(Path(doctor['native_sysroot']),sysroot)
        notices=self.output/'share/nex/windows-runtime-notices.txt'
        self.external(Path(doctor['native_windows_notices']),notices)
        configuration['windows']={'runtime':'ucrt-static','sysroot':sysroot.relative_to(self.output).as_posix(),
                                  'notices':notices.relative_to(self.output).as_posix()}
        includes=self.output/'lib/nex/deps/include'
        for name in ('sqlite3.h','sqlite3ext.h'):
            self.external(Path(doctor['native_sqlite_include'])/name,includes/name)
        self.external_tree(Path(doctor['native_openssl_include'])/'openssl',includes/'openssl')
        for group,fields in (('sqlite',{'library':'native_sqlite_library'}),
                             ('openssl',{'ssl':'native_openssl_ssl','crypto':'native_openssl_crypto'})):
            configuration[group]={'include':includes.relative_to(self.output).as_posix()}
            for key,field in fields.items():
                original=Path(doctor[field]);target=self.output/'lib/nex/host'/original.name
                self.external(original,target);configuration[group][key]=target.relative_to(self.output).as_posix()
        # Native MinGW Clang need not contain the Wasm backend. Capture the
        # separately selected all-target compiler and its matching linker.
        wasm=Path(doctor['wasm_compiler']);wasm_bin=self.output/'libexec/nex/wasm/bin'
        for key,original,name in (('wasm_compiler',wasm,'clang++.exe'),
                                  ('wasm_linker',Path(doctor['wasm_linker']),'wasm-ld.exe')):
            target=wasm_bin/name;self.external(original,target);self.collect_pe(original,target)
            configuration['tools'][key]=target.relative_to(self.output).as_posix()
        resource=Path(run([wasm,'-print-resource-dir'],env=environment).strip())
        self.external_tree(resource,self.output/'libexec/nex/wasm/lib/clang'/resource.name)
        # The installed HTTPS workflow needs an actual native OpenSSL CLI.
        # Capture it with its own adjacent PE closure rather than host PATH.
        openssl=(openssl_prefix/'bin/openssl.exe')if openssl_prefix else wasm.parent/'openssl.exe'
        if not openssl.is_file():
            raise ValueError('Windows SDK assembly requires the declared native OpenSSL CLI')
        openssl_target=self.output/'libexec/nex/host-tools/openssl.exe'
        self.external(openssl,openssl_target)
        self.collect_pe(openssl,openssl_target,openssl_target.parent)
        if openssl_prefix:
            # Relocation is relative to each libcrypto image's own directory.
            # Retain provider lookup for both the NEX host and the CLI closure.
            for root,binaries in ((self.output,self.output/'bin'),
                                  (self.output/'libexec/nex',self.output/'libexec/nex/host-tools')):
                self.external_tree(openssl_prefix/'lib/ossl-modules',root/'lib/ossl-modules')
                for module in sorted((openssl_prefix/'lib/ossl-modules').glob('*.dll')):
                    self.collect_pe(module,root/'lib/ossl-modules'/module.name,binaries)
                self.external_tree(openssl_prefix/'etc/ssl',root/'etc/ssl')
        return self.finish(configuration,doctor,{'platform':'windows','architecture':'x86_64',
            'requires_WSL':False,'requires_MSYS_runtime':False,
            'external_prerequisites':['Windows system DLLs listed in system_libraries','native '+PYTHON_REQUIREMENT,'Node.js/npm','native LLDB for debugger acceptance'],
            'signing':'unsigned; publisher signing not performed'})


def elf_image_target(path):
    with path.open('rb') as source:
        header = source.read(20)
    if len(header) != 20 or header[:4] != b'\x7fELF' or header[4] not in (1, 2) or header[5] not in (1, 2):
        return None
    byteorder = 'little' if header[5] == 1 else 'big'
    if int.from_bytes(header[16:18], byteorder) not in (2, 3):
        return None
    return header[4], header[5], int.from_bytes(header[18:20], byteorder)


def elf_image(path):
    return elf_image_target(path) is not None


class LinuxBundle(Bundle):
    # Known runtime SONAMEs also serve the core capsule's matching-host guard.
    # Collection resolves C++ libraries below before classifying private copies.
    HOST_LIBRARIES = {'libc.so.6', 'libm.so.6', 'libpthread.so.0', 'libdl.so.2', 'librt.so.1',
                      'libresolv.so.2', 'libutil.so.1', 'libstdc++.so.6', 'libgcc_s.so.1',
                      'ld-linux-aarch64.so.1', 'ld-linux-x86-64.so.2'}
    CXX_LIBRARIES = {'libstdc++.so.6', 'libgcc_s.so.1'}

    def elf_loader_context(self, source):
        # Resolve once from the actual load root. Running ldd on each child
        # discards an executable's inherited DT_RPATH and can choose different
        # providers from the ones its loader actually selected.
        resolved = {}
        for line in run(['ldd', source], env=self.environment).splitlines():
            match = re.match(r'\s*(\S+)\s+=>\s+(.*?)\s+\(0x', line)
            if match:
                name, path = match.group(1), Path(match.group(2)).resolve(strict=True)
                if not path.is_file():
                    raise ValueError('ELF loader selected a non-file: ' + str(path))
                if name in resolved and resolved[name] != path:
                    raise ValueError('ELF image has inconsistent loader contexts: ' + name)
                resolved[name] = path
        return resolved

    def collect_elf(self, source, destination, loader_context=None, visited=None):
        source = source.resolve(strict=True)
        if loader_context is None:
            loader_context = self.elf_loader_context(source)
        if visited is None:
            visited = set()
        def selected(name):
            original = Path(name).resolve() if Path(name).is_absolute() else loader_context.get(name)
            if original is None or not original.is_file():
                raise ValueError('unresolved ELF dependency ' + name + ' of ' + str(source))
            return original
        # LLVM installs multicall tools such as ld.lld and wasm-ld as
        # aliases of one ELF file. Each copied destination needs its own
        # origin-relative dependency rewrite while preserving its argv[0].
        key = (source, destination)
        if key in visited:
            return
        visited.add(key)
        if key in self.images:
            image = self.images[key]
            for name, original in image['loader_bindings'].items():
                if selected(name) != original:
                    raise ValueError('ELF image has inconsistent loader contexts: ' + name + ' of ' + str(source))
            # A shared intermediary can have identical immediate dependencies
            # while a deeper provider differs between two application roots.
            for name, original in image['dependency_sources'].items():
                self.collect_elf(original, image['dependency_targets'][image['dependencies'][name]].resolve(),
                                 loader_context, visited)
            return
        if any(image['destination'] == destination for image in self.images.values()):
            raise ValueError('duplicate ELF image destination: ' + str(destination))
        dynamic = run(['readelf', '-d', source])
        needed = re.findall(r'\(NEEDED\).*?\[([^]]+)\]', dynamic)
        image = {'destination': destination, 'dependencies': {}, 'dependency_targets': {},
                 'loader_bindings': {}, 'dependency_sources': {}}
        self.images[key] = image
        for name in needed:
            if Path(name).name in self.HOST_LIBRARIES - self.CXX_LIBRARIES:
                self.system_libraries.add(name)
                continue
            original = selected(name)
            image['loader_bindings'][name] = original
            if (Path(name).name in self.CXX_LIBRARIES and
                    any(Path(root).resolve() in original.parents for root in ('/lib', '/lib64', '/usr/lib', '/usr/lib64'))):
                self.system_libraries.add(name)
                continue
            target = self.dependency_target(original)
            self.external(original, target)
            alias = name if '/' not in name else original.name
            alias_path = target.parent / alias
            if alias_path != target:
                if alias_path.exists() and alias_path.resolve() != target.resolve():
                    raise ValueError('ELF SONAME collision: ' + alias)
                if not alias_path.exists():
                    alias_path.symlink_to(target.name)
            image['dependencies'][name] = alias
            image['dependency_targets'][alias] = alias_path
            image['dependency_sources'][name] = original
            self.destinations[original] = target
            self.collect_elf(original, target, loader_context, visited)

    def copy_link_library(self, source, archiver):
        source = source.resolve(strict=True)
        dynamic_image = elf_image(source)
        if not dynamic_image:
            with source.open('rb') as library:
                magic = library.read(8)
            # Thin archives retain references to external object files. Copying
            # only their index would leave the installed SDK incomplete.
            if magic != b'!<arch>\n':
                raise ValueError('Linux SDK link library must be an ELF image or a regular archive: ' + str(source))
            run([archiver, 't', source], env=self.environment, timeout=30)
        target = self.output / 'lib/nex/host' / source.name
        self.external(source, target)
        self.destinations[source] = target
        if dynamic_image:
            self.collect_elf(source, target)
            dynamic = run(['readelf', '-d', source])
            soname = re.search(r'\(SONAME\).*?\[([^]]+)\]', dynamic)
            if soname and soname[1] != target.name:
                if '/' in soname[1] or soname[1] in ('.', '..'):
                    raise ValueError('ELF SONAME must be a filename inside the bundle: ' + soname[1])
                alias = target.parent / soname[1]
                if not alias.exists():
                    alias.symlink_to(target.name)
        return target

    def host_images(self, bundled_resources):
        compiler = self.sdk / 'bin/nex'
        host_target = elf_image_target(compiler)
        if host_target is None:
            raise ValueError('Linux SDK compiler must be a loadable ELF image')
        yield compiler, self.output / 'bin/nex'
        for relative, origin in self.origins.items():
            destination = self.output / relative
            target = elf_image_target(destination)
            if target is None:
                continue
            # Multilib compiler-rt also ships target-side shared libraries. Keep
            # their original bytes; the host loader cannot resolve their ABI.
            if destination.is_relative_to(bundled_resources) and target != host_target:
                continue
            yield Path(origin['source']), destination

    def assemble(self, patchelf):
        environment = dict(os.environ, NEX_RESOURCE_DIR=str(self.sdk / 'share/nex'))
        for name in ('NEX_CLANG', 'LD_LIBRARY_PATH', 'LD_PRELOAD'):
            environment.pop(name, None)
        self.environment = environment
        doctor = json.loads(run([self.sdk / 'bin/nex', 'doctor', '--json'], env=environment))
        doctor = selected_wasm_linker(doctor, environment)
        if doctor.get('sdk_manifest') or not doctor.get('native_linker'):
            raise ValueError('input must be an unbundled installed Linux SDK with LLVM LLD')
        if tuple(map(int, doctor['version'].split('.')[:2])) < (0, 28):
            raise ValueError('Linux application dependency selection requires NEX toolchain 0.28+')
        shutil.copytree(self.sdk, self.output, symlinks=True)
        if any(path.is_symlink() for path in self.output.rglob('*')):
            raise ValueError('input SDK contains symlinks; install a plain development SDK first')
        configuration = {'schema': 'nex.sdk-host/1', 'tools': {}}
        tools = [('clang++', 'native_compiler'), ('llvm-ar', 'native_archiver'), ('ld.lld', 'native_linker')]
        if doctor.get('wasm_linker'):
            tools.append(('wasm-ld', 'wasm_linker'))
        for name, field in tools:
            target = self.output / 'libexec/nex/llvm/bin' / name
            self.external(Path(doctor[field]), target)
            key = {'clang++': 'compiler', 'llvm-ar': 'archiver', 'ld.lld': 'linker', 'wasm-ld': 'wasm_linker'}[name]
            configuration['tools'][key] = target.relative_to(self.output).as_posix()
        (self.output / 'libexec/nex/llvm/bin/clang').symlink_to('clang++')
        resource = Path(run([doctor['native_compiler'], '-print-resource-dir'], env=environment).strip())
        bundled_resources = self.output / 'libexec/nex/llvm/lib/clang' / resource.name
        self.external_tree(resource, bundled_resources)
        includes = self.output / 'lib/nex/deps/include'
        for name in ('sqlite3.h', 'sqlite3ext.h'):
            self.external(Path(doctor['native_sqlite_include']) / name, includes / name)
        openssl_include = Path(doctor['native_openssl_include'])
        self.external_tree(openssl_include / 'openssl', includes / 'openssl')
        multiarch = run(['g++', '-print-multiarch']).strip()
        architecture_headers = openssl_include / multiarch / 'openssl'
        if architecture_headers.is_dir():
            self.external_tree(architecture_headers, includes / 'openssl')
        # Resolve the roots before dependency collection adds further origins.
        for source, destination in list(self.host_images(bundled_resources)):
            self.collect_elf(source, destination)
        for key in ('native_sqlite_library', 'native_openssl_ssl', 'native_openssl_crypto'):
            self.copy_link_library(Path(doctor[key]), doctor['native_archiver'])
        configuration['sqlite'] = {'include': includes.relative_to(self.output).as_posix(),
                                   'library': str(self.destinations[Path(doctor['native_sqlite_library']).resolve()].relative_to(self.output))}
        configuration['openssl'] = {'include': includes.relative_to(self.output).as_posix(),
                                    **{key: str(self.destinations[Path(doctor[field]).resolve()].relative_to(self.output))
                                       for key, field in [('ssl', 'native_openssl_ssl'), ('crypto', 'native_openssl_crypto')]}}
        self.copy_standalone_libraries(doctor)
        required_glibc, required_glibcxx = self.relocate_elf(patchelf)
        return self.finish(configuration, doctor, {
            'platform': 'linux', 'tested_build_distribution': Path('/etc/os-release').read_text(),
            'host_glibc': run(['getconf', 'GNU_LIBC_VERSION']).strip(),
            'required_glibc_symbols': sorted(required_glibc), 'required_glibcxx_symbols': sorted(required_glibcxx),
            'host_cxx_sdk': run(['g++', '--version']).splitlines()[0],
            'packager_patchelf': run([patchelf, '--version']).strip(),
            'external_prerequisites': ['matching glibc loader/runtime and GCC C/C++ development SDK (headers/CRT); system C++/GCC runtimes listed in system_libraries',
                                       PYTHON_REQUIREMENT, 'openssl CLI for HTTPS acceptance', 'Node.js/npm for browser builds',
                                       'host LLDB/lldb-dap for live debugging'],
            'modifications': 'Copied ELF images use origin-relative RUNPATH; absolute DT_NEEDED paths normalized. Private C++/GCC runtimes are captured; GNU platform runtime remains external. Source installations unchanged.'})

    def relocate_elf(self, patchelf):
        required_glibc, required_glibcxx = set(), set()
        for image in self.images.values():
            target = image['destination']
            for old, new in image['dependencies'].items():
                if old != new:
                    run([patchelf, '--replace-needed', old, new, target])
            directories = list(dict.fromkeys(path.parent for path in image['dependency_targets'].values()))
            if not directories:
                directories = [self.output / 'lib/nex/host']
            relative = [os.path.relpath(path, target.parent) for path in directories]
            rpath = ':'.join('$ORIGIN' if path == '.' else '$ORIGIN/' + path for path in relative)
            run([patchelf, '--set-rpath', rpath, target])
            if run([patchelf, '--print-rpath', target]).strip() != rpath:
                raise ValueError('ELF runtime path was not retained: ' + str(target))
            versions = run(['readelf', '--version-info', target], env={**self.environment, 'LC_ALL': 'C'})
            needs = versions.split('Version needs section', 1)[1] if 'Version needs section' in versions else ''
            required_glibc.update(re.findall(r'\bGLIBC_[A-Za-z0-9_.]+', needs))
            required_glibcxx.update(re.findall(r'\bGLIBCXX_[0-9.]+', needs))
            # ldd uses the new origin paths, with no loader environment override.
            dependencies = run(['ldd', target], env=self.environment)
            for old, alias in image['dependencies'].items():
                match = re.search(r'^\s*' + re.escape(alias) + r'\s*=>\s*(.*?)\s+\(0x', dependencies, re.M)
                expected = image['dependency_targets'][alias].resolve(strict=True)
                if match is None or Path(match[1]).resolve() != expected:
                    raise ValueError('ELF dependency escaped the bundle: ' + alias + ' in ' + dependencies)
        return required_glibc, required_glibcxx


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    if sys.version_info < (3, 10):
        parser.error(PYTHON_REQUIREMENT + ' is required for NEX SDK tooling; got ' + sys.version.split()[0])
    parser.add_argument('--sdk', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--notices', type=Path, required=True,
                        help='nex.sdk-notices/1 provenance and full local license text paths')
    parser.add_argument('--dpkg-notices', action='store_true', help='Supplement explicit notices from installed Debian/Ubuntu package metadata')
    parser.add_argument('--patchelf', default='patchelf', help='ELF rewriting tool for Linux packaging only')
    parser.add_argument('--windows-openssl-prefix', type=Path,
                        help='Explicit matching native OpenSSL headers/static libraries, host DLLs, CLI and providers')
    arguments = parser.parse_args()
    system = platform.system()
    if system not in ('Darwin', 'Linux', 'Windows'):
        parser.error('SDK bundling requires a supported native host')
    if arguments.windows_openssl_prefix is not None and system != 'Windows':
        parser.error('--windows-openssl-prefix is Windows-only')
    sdk, output = arguments.sdk.resolve(strict=True), arguments.output.resolve()
    if output.exists() or sdk in output.parents or output in sdk.parents:
        parser.error('--output must be new and separate from the input SDK')
    if system == 'Linux':
        patchelf = shutil.which(arguments.patchelf)
        if not patchelf:
            parser.error('Linux packaging requires patchelf; it is not needed to use the assembled SDK')
        report = LinuxBundle(sdk, output, arguments.notices.resolve(strict=True), arguments.dpkg_notices).assemble(patchelf)
    elif system == 'Windows':
        if arguments.dpkg_notices:parser.error('--dpkg-notices is Linux-only')
        report = WindowsBundle(sdk, output, arguments.notices.resolve(strict=True)).assemble(arguments.windows_openssl_prefix)
    else:
        if arguments.dpkg_notices:
            parser.error('--dpkg-notices is Linux-only')
        report = Bundle(sdk, output, arguments.notices.resolve(strict=True)).assemble()
    print(json.dumps({key: report[key] for key in ['ok', 'platform', 'toolchain', 'language', 'host', 'acceptance_passed']}))


if __name__ == '__main__':
    main()
