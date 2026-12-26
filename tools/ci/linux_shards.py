"""Partition the actual Linux CTest registry and verify all four job receipts."""
import argparse
import json
from pathlib import Path
import re
import shutil
import sys
import xml.etree.ElementTree as ET

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import ctest_tiers as tiers

SOURCES = ('source-1', 'source-2', 'source-3')
PARTS = (*SOURCES, 'sdk')


def partition(registry):
    """Spread neighbouring suites across hosts. Keep CTest fixtures together."""
    parts = {key: [] for key in PARTS}
    for index, test in enumerate(registry['tests']):
        props = tiers.properties(test)
        if 'core' in props['LABELS']:
            part = 'sdk'
        elif any(key.startswith('FIXTURES_') for key in props):
            part = SOURCES[0]
        else:
            part = SOURCES[index % len(SOURCES)]
        parts[part].append(test['name'])
    for names in parts.values():
        roots, closure = tiers.fixtures.fixture_closure(registry, names)
        if roots != closure:
            raise ValueError('fixture dependencies cross Linux jobs')
    return parts


def combine(source, output):
    sdk = source / 'linux-part-sdk'
    raw = (sdk / 'ci-selected/registry.stdout').read_bytes()
    registry = tiers.decode(raw)
    plan = partition(registry)
    merged = ET.Element('testsuite', name='linux-full')
    hashes = set()
    summaries = {}
    counts, skips = [], []
    for part, names in plan.items():
        directory = source / ('linux-part-' + part)
        report = json.loads((directory / 'verification.json').read_bytes())
        data = directory / 'ci-selected'
        if (report['ok'] is not True or report['tier'] != 'shard' or report['shard'] != part
                or (data / 'registry.stdout').read_bytes() != raw):
            raise ValueError('inconsistent Linux job or registry: ' + part)
        receipt = tiers.fixtures.inspect_files(data / 'registry.stdout', data / 'results.xml',
                                               ctest_exit_code=report['ctest']['ctest_exit_code'],
                                               selected=names)
        if not receipt['ok'] or receipt != report['ctest']:
            raise ValueError('inconsistent CTest receipt: ' + part)
        hashes.add(report['compiler_sha256'])
        counts.extend(report.get('case_counts', []))
        skips.extend(report.get('skips', []))
        merged.extend(ET.parse(data / 'results.xml').iter('testcase'))
        summaries[part] = {'passed': len(names), 'seconds': report['seconds'],
                           'junit_sha256': receipt['junit_sha256']}
    if len(hashes) != 1 or not re.fullmatch('[a-f0-9]{64}', next(iter(hashes))):
        raise ValueError('source compiler SHA-256 differs between Linux jobs')

    verified = json.loads((sdk / 'verification.json').read_bytes())
    environment = json.loads((sdk / 'environment.json').read_bytes())
    isolated = verified['source_free_sdk']
    installed = json.loads((sdk / 'source-free-sdk.json').read_bytes())
    if (isolated['ok'] is not True or isolated['source_checkout_mounted'] is not False
            or installed['ok'] is not True or installed['schema'] != 'nex.sdk-acceptance/1'
            or not (isolated['compiler_sha256'] == installed['compiler_sha256']
                    == verified['sdk_compiler_sha256'])):
        raise ValueError('missing or inconsistent source-free SDK acceptance')

    data = output / 'ci-full'
    data.mkdir(parents=True)
    (data / 'registry.stdout').write_bytes(raw)
    ET.ElementTree(merged).write(data / 'results.xml', encoding='utf-8')
    full = tiers.fixtures.inspect_files(data / 'registry.stdout', data / 'results.xml', ctest_exit_code=0)
    if not full['ok']:
        raise ValueError('combined CTest failed')
    verified.pop('shard')
    environment.pop('shard')
    verified.update(tier='full', ctest=full, shards=summaries, case_counts=counts, skips=skips,
                    seconds=max(s['seconds'] for s in summaries.values()))
    environment.update(tier='full')
    for path, value in ((data / 'ctest-receipt.json', full), (output / 'verification.json', verified),
                        (output / 'environment.json', environment)):
        path.write_text(json.dumps(value, indent=2) + '\n', encoding='utf-8')
    shutil.copyfile(sdk / 'source-free-sdk.json', output / 'source-free-sdk.json')
    return len(full['expected_groups'])


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    print(f'{combine(args.source, args.output)} CTest groups passed, source-free SDK verified')
