"""Regression checks for parallel Linux CTest coverage and SDK identity."""
import json
from pathlib import Path
import sys
import tempfile
import unittest
import xml.etree.ElementTree as ET

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools/ci'))
from linux_shards import combine, partition, tiers


def group(name, label='extended', **props):
    return {'name': name, 'properties': [{'name': key, 'value': value}
            for key, value in dict(LABELS=[label], **props).items()]}


def write(path, value):
    path.write_text(json.dumps(value))


class Shards(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.output = self.root / 'result'
        registry = {'tests': [group('core_probe', 'core'), group('one'), group('two'),
                              group('setup', FIXTURES_SETUP=['db']),
                              group('query', FIXTURES_REQUIRED=['db']),
                              group('cleanup', FIXTURES_CLEANUP=['db'])]}
        self.plan = partition(registry)
        for part, names in self.plan.items():
            directory = self.root / ('linux-part-' + part)
            data = directory / 'ci-selected'
            data.mkdir(parents=True)
            write(data / 'registry.stdout', registry)
            suite = ET.Element('testsuite')
            for name in names:
                ET.SubElement(suite, 'testcase', name=name, status='run')
            ET.ElementTree(suite).write(data / 'results.xml')
            receipt = tiers.fixtures.inspect_files(data / 'registry.stdout', data / 'results.xml',
                                                   ctest_exit_code=0, selected=names)
            report = dict(tier='shard', shard=part, ok=True, seconds=1, compiler_sha256='a'*64, ctest=receipt)
            if part == 'sdk':
                report.update(sdk_compiler_sha256='b'*64, source_free_sdk=dict(
                    ok=True, compiler_sha256='b'*64, source_checkout_mounted=False))
                write(directory / 'environment.json', dict(tier='shard', shard=part))
                write(directory / 'source-free-sdk.json', dict(
                    schema='nex.sdk-acceptance/1', ok=True, compiler_sha256='b'*64))
            write(directory / 'verification.json', report)

    def test_complete(self):
        self.assertEqual(self.plan['source-1'], ['setup', 'query', 'cleanup'])
        self.assertEqual(self.plan['sdk'], ['core_probe'])
        self.assertEqual(combine(self.root, self.output), 6)
        report = json.loads((self.output / 'verification.json').read_bytes())
        self.assertEqual(report['tier'], 'full')
        self.assertEqual(len(report['ctest']['results']['passed']), 6)

    def test_incomplete_duplicate_skipped_or_failed(self):
        path = self.root / 'linux-part-source-2/ci-selected/results.xml'
        for cases in ['', '<testcase name="one" status="run"/>' * 2,
                      '<testcase name="one" status="notrun"/>', '<testcase name="one" status="fail"/>']:
            with self.subTest(cases=cases), self.assertRaises(ValueError):
                path.write_text('<testsuite>' + cases + '</testsuite>')
                combine(self.root, self.output)

    def test_wrong_compiler(self):
        path = self.root / 'linux-part-source-3/verification.json'
        report = json.loads(path.read_bytes())
        report['compiler_sha256'] = 'c'*64
        write(path, report)
        with self.assertRaisesRegex(ValueError, 'SHA-256'):
            combine(self.root, self.output)

    def test_wrong_sdk(self):
        path = self.root / 'linux-part-sdk/source-free-sdk.json'
        installed = json.loads(path.read_bytes())
        installed['compiler_sha256'] = 'c'*64
        write(path, installed)
        with self.assertRaisesRegex(ValueError, 'source-free'):
            combine(self.root, self.output)


if __name__ == '__main__':
    unittest.main()
