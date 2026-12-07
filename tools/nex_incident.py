#!/usr/bin/env python3
"""Bind a native build to its published bytes and prepare a revision-pinned incident task."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import sys


def require(condition, message):
    if not condition:
        raise ValueError(message)


def read(path, limit):
    with Path(path).open('rb') as source:
        raw = source.read(limit + 1)
    require(len(raw) <= limit, f'{Path(path).name} exceeds its byte budget')
    value = json.loads(raw)
    require(isinstance(value, dict), 'expected a JSON object')
    return value


def sha256(path):
    digest = hashlib.sha256()
    with path.open('rb') as source:
        for block in iter(lambda: source.read(1024 * 1024), b''):
            digest.update(block)
    return digest.hexdigest()


def digest_field(value):
    return isinstance(value, str) and re.fullmatch('[0-9a-f]{64}', value) is not None


def record(build_file, output, application=None):
    build = read(build_file, 1024 * 1024)
    require(build.get('ok') is True and build.get('kind') in ('http_server', 'executable'), 'expected a successful native build report')
    debug_path = Path(build['debug_manifest'])
    debug = read(debug_path, 64 * 1024 * 1024)
    keys = ('build_key', 'revision')
    require(debug.get('schema') in ('nex.debug/1', 'nex.debug/2') and all(
        digest_field(build.get(key)) and build[key] == debug.get(key) for key in keys)
        and digest_field(debug.get('source_hash')), 'debug map does not match the native build')
    executable = Path(build['executable'])
    original_sha256 = sha256(executable)
    require(build.get('binary_sha256') == original_sha256, 'native executable bytes differ from the build report')
    if application:
        package = read(application, 16 * 1024 * 1024)
        require(package.get('schema') == 'nex.application-package/1' and package.get('assembly_passed') is True
                and all(package.get(key) == build[key] for key in keys)
                and package.get('binary_sha256') == original_sha256, 'application package does not match the native build')
        root = application.resolve(strict=True).parent
        executable = (root / package['entry']).resolve(strict=True)
        require(executable.is_relative_to(root), 'packaged executable is outside the application')
        entry = executable.relative_to(root).as_posix()
        require(package['files'][entry]['sha256'] == sha256(executable), 'packaged executable bytes differ from inventory')
    receipt = {'schema': 'nex.incident-build/1', 'binary_sha256': sha256(executable),
               'debug_map_sha256': sha256(debug_path), 'source_hash': debug['source_hash'],
               **{key: build[key] for key in keys}}
    metadata_path = build.get('metadata')
    if isinstance(metadata_path, str) and Path(metadata_path).is_file():
        metadata = read(metadata_path, 16 * 1024 * 1024)
        entry = metadata.get('entry')
        if metadata.get('key') == build['build_key'] and metadata.get('revision') == build['revision'] and isinstance(entry, str) and entry:
            functions = [item['name'] for item in debug.get('functions', []) if 'name' in item]
            names = [name for name in functions if name == entry or name.endswith('::' + entry)]
            if len(names) == 1:
                receipt['entry'] = names[0]
    with output.open('x', encoding='utf-8') as stream:
        json.dump(receipt, stream, indent=2)
        stream.write('\n')
    return receipt


def context(compiler, *args):
    result = subprocess.run([compiler, 'context', *args, '--json'], capture_output=True, timeout=30, check=True)
    return json.loads(result.stdout)


def incident_inputs(selected, manifest):
    if not re.fullmatch('[0-9a-f]{32}', selected):
        file = Path(selected)
        return file, manifest or file.with_name('release.json')
    store = os.environ.get('NEX_TRACE_STORE')
    require(store, 'configure NEX_TRACE_STORE or pass a local incident JSON file')
    root = Path(store).resolve(strict=True)
    file = (root / (selected + '.json')).resolve(strict=True)
    require(file.is_relative_to(root), 'trace file is outside the configured store')
    incident = read(file, 65536)
    require(incident.get('trace_id') == selected, 'requested Trace ID differs from the stored record')
    if not manifest:
        application = incident.get('application')
        require(isinstance(application, dict) and digest_field(application.get('build_key')), 'stored incident lacks a build key')
        manifest = (root / 'manifests' / (application['build_key'] + '.json')).resolve(strict=True)
        require(manifest.is_relative_to(root), 'release manifest is outside the configured store')
    return file, manifest


def prompt(compiler, incident_path, manifest_path, assignment):
    incident = read(incident_path, 65536)
    manifest = read(manifest_path, 65536)
    require(incident.get('schema') == 'nex.incident/1' and manifest.get('schema') == 'nex.incident-build/1',
            'expected an incident and its release manifest')
    application = incident.get('application')
    keys = ('build_key', 'revision')
    require(isinstance(application, dict) and application.get('schema') == 'nex.native-application/1'
            and all(digest_field(manifest.get(key)) and application.get(key) == manifest[key] for key in keys)
            and digest_field(manifest.get('source_hash')) and application.get('source_hash') == manifest['source_hash']
            and digest_field(manifest.get('binary_sha256'))
            and ('binary_sha256' not in incident or incident['binary_sha256'] == manifest['binary_sha256']),
            'incident does not match the release manifest')
    trace, site = incident.get('trace_id'), incident.get('operation_site')
    require(isinstance(trace, str) and re.fullmatch('[0-9a-f]{32}', trace) and trace != '0' * 32
            and (site is None or digest_field(site)), 'incident lacks a valid Trace ID or source operation site')
    revision = manifest['revision']
    callers = incident.get('caller_sites', [])
    require(isinstance(callers, list) and len(callers) <= 8 and all(digest_field(key) for key in callers),
            'invalid compiled stack in incident')

    def resolve(operation_site):
        operation = context(compiler, '--revision', revision, '--site', operation_site)
        require(operation.get('revision') == revision and operation.get('source_hash') == manifest['source_hash']
                and operation.get('total') == 1, 'operation is ambiguous or archived sources differ from the release')
        node, = operation['nodes']
        require(node.get('site') == operation_site, 'operation site differs from the graph')
        return node

    observed = node = resolve(site) if site else None
    if node and node['location']['file'].startswith('@std/'):
        for frame in callers:
            caller = resolve(frame)
            if not caller['location']['file'].startswith('@std/'):
                node = caller
                break
    symbol = (node.get('source_owner') or node['function']) if node else manifest.get('entry')
    require(isinstance(symbol, str) and symbol, 'incident has no source operation or recorded server entry')
    brief = context(compiler, '--kind', 'brief', '--symbol', symbol, '--revision', revision)
    require(brief.get('revision') == revision and brief.get('source_hash') == manifest['source_hash'],
            'function sources differ from the release')
    tests = brief['direct_tests']
    test_args = ['nex', 'test', brief['entry'], '--symbol', tests[0], '--json'] if tests else []
    details = [f'Trace {trace} came from revision {revision}.']
    language = application.get('language')
    if isinstance(language, str) and re.fullmatch(r'[0-9]+\.[0-9]+', language):
        details.append(f'Project language: {language}.')
    if node:
        location = node['location']
        details.append(f'Open {location["file"]}:{location["line"]} in {symbol} (node {node["function_id"]}).')
    else:
        details.append(f'Inspect server entry {symbol}. This trace has no SQL call site.')
    stage = incident.get('stage')
    if isinstance(stage, str) and re.fullmatch('[a-z.]{1,64}', stage):
        details.append(f'Runtime stage: {stage}.')
    state = incident.get('state')
    if state in ('active', 'slow'):
        details.append('Request state: ' + state + '.')
    timing = incident.get('timings_us')
    phases = ('http.queue', 'http.handler', 'sql.queue', 'sql.pool', 'sql.execute')
    timings = {}
    if isinstance(timing, dict):
        timings = {phase: timing[phase] for phase in phases
                   if type(timing.get(phase)) is int and 0 <= timing[phase] <= 2**63 - 1}
        if timings:
            details.append('Timings in microseconds: ' + ', '.join(f'{key}={value}' for key, value in timings.items()) + '.')
    if test_args:
        details.append('Focused test in the editable checkout: ' + json.dumps(test_args, ensure_ascii=False))
    else:
        details.append('The graph has no test that directly calls this function. Use the project fixture or acceptance command when provided. The trace locates the call but does not supply a reproduction.')
    details.append(brief['source'])
    if brief['source_truncated']:
        details.append('The function excerpt is truncated. Open the reported source location for the rest.')
    code = incident.get('error_code')
    if isinstance(code, str) and re.fullmatch('[A-Z0-9_]{1,64}', code):
        details.insert(2, f'Observed error {code}.')
    duration = incident.get('duration_ms')
    if type(duration) is int and 0 <= duration <= 2**63 - 1:
        details.insert(2, f'Operation elapsed {duration} ms.')
    result = {'schema': 'nex.prompt/1', 'ok': True, 'prompt': '\n\n'.join([assignment or 'Investigate this NEX incident.', *details]),
              'revision': revision, 'trace_id': trace, 'symbol': symbol, 'operation_id': node['id'] if node else None,
              'observed_operation_id': observed['id'] if observed else None,
              'binary_sha256': manifest['binary_sha256'], 'test_argv': test_args}
    if timings:
        result.update(timings_us=timings, stage=stage if stage in phases else None,
                      trace_state=state if state in ('active', 'slow') else None)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest='command', required=True)
    manifest = commands.add_parser('record')
    manifest.add_argument('--build-report', type=Path, required=True)
    manifest.add_argument('--application', type=Path)
    manifest.add_argument('--output', type=Path, required=True)
    prepare = commands.add_parser('prompt')
    prepare.add_argument('--nex', required=True)
    prepare.add_argument('--incident', required=True)
    prepare.add_argument('--manifest', type=Path)
    prepare.add_argument('--task', default='')
    prepare.add_argument('--json', action='store_true')
    options = parser.parse_args()
    try:
        if options.command == 'record':
            result = record(options.build_report, options.output, options.application)
        else:
            incident, release = incident_inputs(options.incident, options.manifest)
            result = prompt(options.nex, incident, release, options.task)
            if not options.json:
                print(result['prompt'])
                return 0
    except (OSError, ValueError, KeyError, TypeError, subprocess.SubprocessError) as error:
        message = str(error)
        if isinstance(error, subprocess.CalledProcessError):
            message = (error.stdout or error.stderr or b'').decode('utf-8', errors='replace')[:2048]
        result = {'ok': False, 'code': 'E_INCIDENT', 'message': message}
        if not getattr(options, 'json', False):
            print(f'E_INCIDENT: {message}', file=sys.stderr)
            return 1
    print(json.dumps(result, ensure_ascii=False))
    return 0 if result.get('ok', True) else 1


if __name__ == '__main__':
    sys.exit(main())
