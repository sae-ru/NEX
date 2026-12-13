"""Session preparation and NEX signatures, independent of vendor runtimes."""
import hashlib
import json
from pathlib import Path
import subprocess
import sys
import unittest

import support as harness

TOOLS = harness.REPO / 'experiments/models'
sys.path.insert(0, str(TOOLS))
import prepare_session as session


class ModelSessions(harness.ToolchainCase):
    def test_descriptor_and_source_for_multiple_ports(self):
        value = self.cli('describe', '--field', 'model')['value']['session_provider']
        self.assertEqual(set(value['backends']), set(session.BACKENDS))
        self.assertFalse(value['implicit_cpu_fallback'])
        self.assertFalse(value['device_buffers'])
        fixtures = self.root / 'fixtures'
        subprocess.run([sys.executable, TOOLS / 'make_fixtures.py', '--output', fixtures],
                       check=True, capture_output=True)
        sample = fixtures / 'two-outputs'
        spec = session.read_spec(sample / 'spec.json', sample / 'model.onnx')
        template = (TOOLS / 'session/main.nex.in').read_text()
        source = template.replace('@MODEL@', session.model_source(spec))
        source = source.replace('@EXAMPLE@', session.example_source(sample / 'example.json', spec))
        source = source.replace('@PIN@', '0' * 64).replace('@BACKEND@', 'onnx-cpu')
        source = source.replace('@DEVICE@', '0').replace('@KIND@', 'CPU')
        self.source(source.replace('@PROVENANCE@', 'contract test'))
        self.cli('check')

    def test_benchmark_driver_signatures(self):
        provider = self.cli('describe', '--field', 'model.session_provider')['value']
        self.assertEqual(provider['ordered_frames']['max_frames'], 16)
        self.assertTrue((TOOLS / Path(provider['benchmark']).name).is_file())
        signatures = []
        for filename, symbol in [('bench_session.nex.in', 'model_run'),
                                 ('bench_batch.nex.in', 'model_run_many')]:
            batch = filename == 'bench_batch.nex.in'
            self.assertIn('while i < 352', session.benchmark_source(batch, '0'*64, 1))
            self.source(session.benchmark_source(batch, '0'*64, 8))
            self.cli('check')
            signatures.append(self.cli('ffi', '--symbol', symbol))
        self.assertEqual(*signatures)
        for count in [0, 33, 1.5]:
            with self.assertRaises(ValueError):
                session.benchmark_source(False, '0'*64, count)

    def test_benchmark_summary(self):
        # Two 320-frame blocks, each consisting of 40 batches of 8 frames.
        rows = [dict(cpp=[8000]*80, nex=[16000]*40 + [4000]*40),
                dict(cpp=[8000]*80, nex=[8000]*80)]
        path = self.root / 'saved.json'
        cmd = [sys.executable, TOOLS / 'bench_session.py', '--summary', path]
        raw = json.dumps(dict(samples_ns=rows, frames=8, blocks=2, rounds=2))
        path.write_text(raw)
        stats = json.loads(subprocess.check_output(cmd, cwd=self.root))
        self.assertEqual(path.read_text(), raw)
        self.assertEqual(stats["ratios"], [1.25, 1.0])
        self.assertEqual(stats["ci95"], [1.0, 1.25])
        self.assertEqual(stats["median_us"]["cpp"], 1.0)
        self.assertEqual([b["ratio"] for b in stats["block_medians"]], [1.5, 0.75])
        for bad in [[], [0]*80, [True]*80, [1]*79]:
            broken = [rows[0], dict(cpp=bad, nex=[1]*80)]
            path.write_text(json.dumps(dict(samples_ns=broken, frames=8, blocks=2)))
            result = subprocess.run(cmd, cwd=self.root, capture_output=True, text=True)
            self.assertEqual(result.returncode, 2)
            self.assertIn("invalid cpp sample series", result.stderr)

    def test_torch_cxx_abi(self):
        self.assertEqual(session.torch_abi_flags(self.root), [])
        config = self.root / 'share/cmake/Torch/TorchConfig.cmake'
        config.parent.mkdir(parents=True)
        for abi in ['0', '1']:
            option = '-D_GLIBCXX_USE_CXX11_ABI=' + abi
            config.write_text(f'  set(TORCH_CXX_FLAGS "{option}")\n')
            self.assertEqual(session.torch_abi_flags(self.root), [option])

    def test_reject_bad_artifacts_before_loading_a_runtime(self):
        model = self.root / 'test.onnx'
        model.write_bytes(b'spec validation only')
        spec = self.root / 'spec.json'
        port = dict(dtype='f32', name='x', shape=[2, 3])
        valid = dict(schema='nex.model-artifact/1', sha256=hashlib.sha256(model.read_bytes()).hexdigest(),
                     id='session', inputs=[port], outputs=[dict(port, name='y')])
        for change in [dict(sha256='0' * 64), dict(precision='match-cpu'),
                       dict(outputs=[]), dict(inputs=[port, port]),
                       dict(inputs=[dict(port, dtype='f64')]),
                       *(dict(inputs=[dict(port, shape=s)]) for s in
                         ([0], [-1], [True], [2, 3, 4, 5, 6], [262145], [196608]))]:
            with self.subTest(change=change):
                spec.write_text(json.dumps(dict(valid, **change)))
                with self.assertRaises(ValueError):
                    session.read_spec(spec, model)


if __name__ == '__main__':
    unittest.main(argv=[__file__, '-v'])
