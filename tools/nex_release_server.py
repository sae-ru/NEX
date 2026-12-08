#!/usr/bin/env python3
"""Build, package and smoke-test a native NEX server with an incident manifest."""
import argparse
import http.client
import json
import os
from pathlib import Path
import queue
import re
import shutil
import subprocess
import tarfile
import tempfile
import threading

from nex_incident import record, require, sha256


def write(path, value):
    with path.open('x', encoding='utf8') as stream:
        json.dump(value, stream, indent=2)
        stream.write('\n')


def run(nex, output, entry, route, notices, dpkg, retain_investigation):
    output.mkdir(parents=True, exist_ok=False)

    def cli(*args):
        completed = subprocess.run([nex, *args, '--json'], capture_output=True, text=True, timeout=600)
        require(completed.returncode == 0, completed.stderr or completed.stdout)
        result = json.loads(completed.stdout)
        require(result.get('ok') is True, 'NEX command did not report success')
        return result

    target = [str(entry), '--target', 'server', '--profile', 'release']
    build = output / 'build.json'
    built = cli('build', *target)
    write(build, built)
    package = output / 'application'
    arguments = ['package', *target, '--directory', str(package)]
    if notices:
        arguments.extend(('--notices', str(notices)))
    if dpkg:
        arguments.append('--dpkg-notices')
    cli(*arguments)
    inventory = package / 'application.json'
    release = record(build, output / 'release.json', inventory)
    application = json.loads(inventory.read_text(encoding='utf8'))
    archive = output / 'application.tar.gz'
    with tarfile.open(archive, 'x:gz') as payload:
        payload.add(package, arcname='application')

    with tempfile.TemporaryDirectory(prefix='nex-server-install-') as scratch:
        root = Path(scratch)
        installed = root / 'application'
        subprocess.run(['tar', '-xzf', archive, '-C', root], check=True, timeout=60)
        server = installed / application['entry']
        require(sha256(server) == release['binary_sha256'], 'installed server differs from the release')
        auth = root / 'auth.json'
        token = cli('token', '--user', 'release-probe', '--auth', str(auth))['token']
        env = {key: value for key, value in os.environ.items()
               if not key.startswith(('LD_', 'DYLD_')) and key != 'NEX_RESOURCE_DIR'}
        files = root / 'files'
        files.mkdir()
        with (output / 'server.stderr').open('wb') as errors:
            proc = subprocess.Popen([server, '--auth', auth, '--database', root/'probe.db', '--files-root', files,
                                     '--port', '0'], cwd=root, env=env, stdout=subprocess.PIPE, stderr=errors, text=True)
            lines = queue.Queue()
            threading.Thread(target=lambda: lines.put(proc.stdout.readline()), daemon=True).start()
            try:
                ready = re.fullmatch(r'NEX server http://127\.0\.0\.1:([0-9]+)\n', lines.get(timeout=20))
                require(ready is not None, 'installed server did not announce a loopback listener')
                connection = http.client.HTTPConnection('127.0.0.1', int(ready[1]), timeout=15)
                try:
                    connection.request('GET', route, headers={'Authorization': 'Bearer ' + token})
                    response = connection.getresponse()
                    response.read(1024 * 1024)
                    status = response.status
                finally:
                    connection.close()
                require(200 <= status < 300, f'installed server probe returned HTTP {status}')
            finally:
                if proc.poll() is None:
                    proc.terminate()
                try:
                    proc.communicate(timeout=20)
                except subprocess.TimeoutExpired:
                    proc.kill()
                    proc.communicate()
                    raise
    report = {'schema': 'nex.server-release-probe/1', 'ok': True, 'route': route, 'status': status,
              'application_manifest_sha256': sha256(inventory), 'archive_sha256': sha256(archive),
              **{k: v for k, v in release.items() if k != 'schema'}}
    if retain_investigation:
        evidence = output / 'investigation'
        evidence.mkdir()
        snapshot = cli('snapshot', '--directory', str(evidence / 'graph'))
        require(snapshot['head'] == release['revision'] and snapshot['source_unchanged'],
                'graph snapshot does not contain the released revision at its head')
        shutil.copyfile(built['debug_manifest'], evidence / 'debug.json')
        require(sha256(evidence / 'debug.json') == release['debug_map_sha256'], 'debug map changed during staging')
        investigation_archive = output / 'investigation.tar.gz'
        with tarfile.open(investigation_archive, 'x:gz') as payload:
            payload.add(evidence, arcname='investigation')
        report['graph_sha256'] = snapshot['database_sha256']
        report['investigation_archive_sha256'] = sha256(investigation_archive)
    write(output / 'verification.json', report)
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--nex', type=Path, required=True)
    parser.add_argument('--entry', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--probe-path', required=True)
    parser.add_argument('--notices', type=Path)
    parser.add_argument('--dpkg-notices', action='store_true')
    parser.add_argument('--retain-investigation', action='store_true', help='Archive graph and debug map outside the application package')
    options = parser.parse_args()
    if not options.probe_path.startswith('/api/'):
        parser.error('--probe-path must select an authenticated /api/ endpoint')
    report = run(options.nex.resolve(strict=True), options.output.resolve(), options.entry.resolve(strict=True),
                 options.probe_path, options.notices, options.dpkg_notices, options.retain_investigation)
    print(json.dumps(report))


if __name__ == '__main__':
    main()
