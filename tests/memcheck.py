"""Exercise real native ownership hooks and the installed-release contract."""
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

NEX, PROBE = (Path(arg).resolve() for arg in sys.argv[1:3])
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import sdk_memcheck
import nex_memcheck


class Checks(unittest.TestCase):
    def setUp(self):
        scratch = tempfile.TemporaryDirectory(prefix='nex-memory-test-')
        self.addCleanup(scratch.cleanup)
        self.root = Path(scratch.name)

    def cli(self,*args,ok=True):
        p=subprocess.run([NEX,'memcheck','--json',*args],cwd=self.root,
                         timeout=180,capture_output=True)
        self.assertEqual(p.returncode==0,ok,(p.stdout[-1000:],p.stderr[-500:]))
        data=json.loads(p.stdout)
        self.assertEqual(data['ok'],ok)
        return data

    def test_native_hook_lifetime(self):
        leaked=self.cli('--binary',PROBE,ok=False)
        self.assertEqual(leaked['status'],'leak')
        site,=leaked['sites']
        self.assertEqual((site['function'],site['line'],site['live'],site['live_shallow_bytes']),
                         ('probe::allocate',17,1,73))
        self.assertEqual(site['revision'],leaked['revision'])
        self.assertEqual([f['function'] for f in site['example_stack']],['probe::caller','probe::allocate'])
        clean=self.cli('--binary',PROBE,'--stress','--iterations','2','--','release')
        self.assertEqual((clean['live'],clean['sites'],clean['runs']),(0,[],2))

    def test_installed_contract(self):
        evidence=sdk_memcheck.standalone(NEX,self.root)
        for key in ('binary','negative_site','source','rejected_receipt'):
            broken=dict(evidence)
            broken.pop(key)
            with self.assertRaises((ValueError,KeyError)):
                sdk_memcheck.validate(broken,evidence['toolchain'])
        self.check_release_gate(evidence)

    def check_release_gate(self,evidence):
        # A disposable packaging fixture. Actual device runs are required at release time.
        tools=Path(sdk_memcheck.__file__).parent
        bundle=self.root/'bundle'
        shared=bundle/'share/nex'
        (shared/'tools').mkdir(parents=True)
        (bundle/'bin').mkdir()
        shutil.copyfile(NEX,bundle/'bin'/NEX.name)
        for name in ('nex_memcheck.py','nex_device_memory.py','memcheck_cix.cpp','memcheck_rknn.cpp'):
            shutil.copyfile(tools/name,shared/'tools'/name)
        def write(path,value):
            path.write_text(json.dumps(value),encoding='utf-8')
            return path
        version=evidence['toolchain']
        write(shared/'sdk-bundle.json',dict(schema='nex.sdk-bundle/1',ok=True,toolchain=version,
                                            language='0.30',platform='fixture'))
        acceptance=dict(schema='nex.sdk-acceptance/1',ok=True,version=version,language='0.30',
                        compiler_sha256=evidence['compiler_sha256'],evidence=dict(memcheck=evidence),
                        phases=[dict(name='memcheck',status='passed')])
        reports=[]
        for i,group in enumerate(self.device_fixtures(nex_memcheck.probe_hash(tools),version)):
            reports+=['--device-report',write(self.root/f'device{i}.json',group)]
        destination=self.root/'out'
        archive=self.root/'archive'
        archive.write_bytes(b'fixture')
        notices=write(self.root/'notices.json',{})
        def run(report,devices,ok=False):
            cmd=[sys.executable,'-I','-B',tools/'sdk_release.py','--bundle',bundle,'--archive',archive,
                 '--notices',notices,'--output',destination,'--acceptance-report',
                 write(self.root/'accept.json',report),*devices]
            p=subprocess.run(cmd,capture_output=True,timeout=60)
            self.assertEqual(p.returncode==0,ok,p.stderr)
            if not ok:
                self.assertIn(b'memcheck qualification failed',p.stderr)
                self.assertFalse(destination.exists())
        run(dict(acceptance,evidence={}),reports)
        run(dict(acceptance,phases=[]),reports)
        run(dict(acceptance,compiler_sha256='0'*64),reports)
        run(acceptance,reports[:-2])
        try:
            run(acceptance,reports,ok=True)
            release,=destination.iterdir()
            ledger=json.loads((release/'release.json').read_bytes())
            self.assertEqual(ledger['device_memory_sha256'],sdk_memcheck.sha(release/'device-memory.json'))
            self.assertIn('device-memory.json',(release/'SHA256SUMS').read_text())
        finally:
            if destination.exists():
                destination.chmod(0o755)
                for path in destination.rglob('*'):
                    path.chmod(0o755 if path.is_dir() else 0o644)

    def test_unsupported_and_bounded(self):
        for args in (['--binary',PROBE,'--pid','1'],['--pid','0'],['--pid','-1'],
                     ['--iterations','3'],['--stress','--iterations','1001'],
                     ['--report','missing'],['--gpu','--pid','1']):
            self.assertEqual(self.cli(*args,ok=False)['status'],'incomplete')
        old=self.root/'existing'
        old.write_text('keep')
        self.cli('--binary',PROBE,'-o',old,ok=False)
        self.assertEqual(old.read_text(),'keep')

    @unittest.skipUnless(os.name=='nt' or sys.platform.startswith('linux'),
                         'macOS live inspection needs permission to use leaks')
    def test_observe_process_is_not_leak_proof(self):
        report=self.cli('--pid',str(os.getpid()),'--stress','--iterations','3','--interval-ms','10')
        self.assertEqual(report['status'],'observed')
        self.assertEqual(len(report['samples']),3)
        self.assertTrue(all(x['rss_bytes']>0 for x in report['samples']))

    @staticmethod
    def device_fixtures(fingerprint,version):
        def proof(*devices):
            return dict(schema='nex.memcheck/1',mode='device',status='passed',toolchain=version,
                        ok=True,probe_sha256=fingerprint,compiler_build='b'*64,devices=[dict(backend=name,cycles=5,
                        completed_releases=5,ok=True,cpu_fallback=False) for name in devices])
        return [proof('metal'),proof('cuda'),proof('opencl-gpu','zhouyi'),proof('opencl-gpu','rknn')]

    def test_no_partial_device_acceptance(self):
        proofs=self.device_fixtures('a'*64,'2.6.0')
        sdk_memcheck.validate_devices(proofs,'2.6.0','a'*64)
        for missing in range(len(proofs)):
            with self.assertRaises(ValueError):
                sdk_memcheck.validate_devices(proofs[:missing]+proofs[missing+1:],'2.6.0','a'*64)
        proofs[-1]['devices'][-1]['completed_releases']=4
        with self.assertRaises(ValueError):
            sdk_memcheck.validate_devices(proofs,'2.6.0','a'*64)

    def test_tensor_telemetry_required(self):
        opt=nex_memcheck.parse(['--gpu','main.nex'])
        for line in ('','NEX_TENSOR_MEMORY/1 0 0 0 0 0 0 0'):
            with self.assertRaises(nex_memcheck.CheckError):
                nex_memcheck.tensor_snapshot(line,opt)
        metric,=nex_memcheck.tensor_snapshot('NEX_TENSOR_MEMORY/1 0 0 4096 256 1 0 0',opt)
        self.assertEqual(metric['device_peak_bytes'],4096)
        self.assertEqual(metric['cached_bytes'],256)


if __name__=='__main__':
    unittest.main(argv=sys.argv[:1])
