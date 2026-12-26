#!/usr/bin/env python3
"""Executed inside the Linux toolchain container; retain all verification logs."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import time


def check_scratch_filesystem(directory=None):
    """Require Linux filename semantics before running expensive conformance checks."""
    directory=Path(directory if directory is not None else tempfile.gettempdir())
    try:
        with tempfile.TemporaryDirectory(prefix='nex-linux-fs-',dir=directory) as temporary:
            # Source-key diagnostics deliberately exercise malformed UTF-8 names.
            # Some host-shared mounts reject these before the compiler can see them.
            path=os.fsencode(temporary)+b'/source-\xff.nex'
            descriptor=os.open(path,os.O_WRONLY|os.O_CREAT|os.O_EXCL,0o600)
            with os.fdopen(descriptor,'wb') as stream:stream.write(b'module probe;')
            if os.listdir(os.fsencode(temporary))!=[b'source-\xff.nex']:
                raise RuntimeError('filesystem changed the raw filename')
            with open(path,'rb') as stream:
                if stream.read()!=b'module probe;':raise RuntimeError('filesystem changed the probe bytes')
            os.unlink(path)
    except (OSError,RuntimeError) as error:
        raise RuntimeError('Linux checks require a writable scratch filesystem with Linux filename semantics; '
                           'select container-native /tmp instead of a host-shared TMPDIR. '
                           'Scratch '+str(directory)+': '+str(error)) from error
    return {'directory':str(directory),'raw_filename_roundtrip':True}


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--jobs',type=int,default=2)
    parser.add_argument('--tier',choices=('core','full','selected'),default='full')
    parser.add_argument('--select',action='append')
    parser.add_argument('--shard', choices=('source-1','source-2','source-3','sdk'))
    parser.add_argument('--live',action='store_true')
    args=parser.parse_args()
    if not 1<=args.jobs<=8:parser.error('--jobs must be 1..8')
    if args.shard and (args.tier!='full' or args.live):parser.error('--shard requires full offline CI')
    if args.live and args.tier!='full':parser.error('--live requires --tier full')
    if (args.tier=='selected') != bool(args.select):parser.error('--tier selected requires --select; other tiers reject it')
    root=Path('/build');started=time.monotonic()
    report={'ok':False,'source':'/src','network':'none','tier':args.tier,
            'selected_groups':args.select or [],'phases':[], 'release_qualification':False}
    if args.shard:report.update(tier='shard',shard=args.shard)
    def save(): (root/'verification.json').write_text(json.dumps(report,indent=2)+'\n')
    def run(name,command, *, runtime_cache=None):
        row={'name':name,'command':list(map(str,command)),'status':'running',
             'runtime_object_cache':'eligible-source-groups' if runtime_cache is not None else 'off'}
        report['phases'].append(row);save()
        with (root/(name+'.log')).open('w') as log:
            env = os.environ.copy()
            env.pop('NEX_RUNTIME_CACHE_DIR', None)
            if runtime_cache is not None:
                env['NEX_RUNTIME_CACHE_DIR'] = runtime_cache
            result=subprocess.run(row['command'],stdout=log,stderr=subprocess.STDOUT,env=env)
        row.update(status='passed' if result.returncode==0 else 'failed',exit_code=result.returncode);save()
        if result.returncode:
            if name=='ctest':
                receipt=Path(command[command.index('--output')+1])/'ctest-receipt.json'
                if receipt.is_file():
                    results=json.loads(receipt.read_bytes())['results']
                    print('CTest failed groups:', results['failed'], 'skipped:', results['skipped'], flush=True)
            raise RuntimeError(name+' failed; inspect /build/'+name+'.log')
    try:
        report['scratch_filesystem']=check_scratch_filesystem();save()
        model_python = Path('/opt/nex-model-tests/bin/python')
        model_options = ['-DNEX_MODEL_TEST_PYTHON=' + str(model_python)] if model_python.is_file() else []
        run('configure',['cmake','-S','/src','-B','/build','-DCMAKE_CXX_COMPILER=clang++','-DCMAKE_C_COMPILER=clang','-DCMAKE_BUILD_TYPE=Debug','-DCMAKE_EXE_LINKER_FLAGS=-fuse-ld=lld','-DLLVM_DIR=/usr/lib/llvm-22/lib/cmake/llvm','-DMLIR_DIR=/usr/lib/llvm-22/lib/cmake/mlir','-DNEX_Z3_ROOT=/opt/z3','-DNEX_CI_SCOPE_RUNTIME_CACHE=ON', *model_options])
        build=['cmake','--build','/build','-j',str(args.jobs)]
        if args.tier=='core':build+=['--target','nex_core_tests']
        run('build',build)
        if args.tier=='core':
            for directory in ('lib', 'examples/workboard', 'examples/http-files'):
                name = 'format-' + directory.rsplit('/', 1)[-1]
                run(name, ['/build/nex', 'fmt', '/src/' + directory, '--check'])
            run('ctest',['python3','/src/tools/ci/ctest.py','--build','/build',
                         '--output','/build/ci-core','--tier','core','--jobs','1'])
            report['ctest']=json.loads((root/'ci-core/ctest-receipt.json').read_text())
            report['compiler_sha256']=hashlib.sha256((root/'nex').read_bytes()).hexdigest()
            report['ok']=True
            print(json.dumps({'ok':True,'tier':'core','groups':len(report['ctest']['observed_groups']),
                              'sdk_checked':False}),flush=True)
            return
        # Private TypeScript runtime probes require a real strict type checker.
        # Hydrate the same pinned lock already cached by the toolchain image;
        # the container remains offline and the source mount remains read-only.
        dependencies=root/'web-dependencies';dependencies.mkdir()
        for name in ('package.json','package-lock.json'):
            shutil.copyfile(Path('/src/web')/name,dependencies/name)
        cache=os.environ.get('NEX_NPM_CACHE')
        if not cache or not Path(cache).is_dir():
            raise RuntimeError('NEX_NPM_CACHE must select the populated locked offline cache')
        run('typescript-dependencies',['npm','--prefix',str(dependencies),'ci',
            '--cache',cache,'--offline','--ignore-scripts','--no-audit','--no-fund'])
        tsc=dependencies/'node_modules/typescript/bin/tsc'
        if not tsc.is_file():raise RuntimeError('locked TypeScript compiler was not installed')
        os.environ['NEX_TSC']=str(tsc)
        report['typescript']={'compiler':str(tsc),
            'version':json.loads((dependencies/'node_modules/typescript/package.json').read_text())['version'],
            'lock_sha256':hashlib.sha256((dependencies/'package-lock.json').read_bytes()).hexdigest(),
            'cache':cache,'offline':True,'ignore_scripts':True}
        if args.shard:
            sys.path.insert(0, '/src/tools/ci')
            from linux_shards import partition
            registry=json.loads(subprocess.check_output(['ctest','--test-dir','/build','--show-only=json-v1']))
            args.select=partition(registry)[args.shard]
        tier='selected' if args.shard else args.tier
        evidence='/build/ci-selected' if tier=='selected' else '/build/ci-full'
        # Leave CPU headroom for the nested native compilers in each suite.
        test_jobs=min(args.jobs,3) if args.shard else args.jobs
        command=['python3','/src/tools/ci/ctest.py','--build','/build',
                 '--output',evidence,'--tier',tier,'--jobs',str(test_jobs)]
        for name in args.select or []:command+=['--select',name]
        # TemporaryDirectory is private to this invocation. CTest removes the
        # opt-in for all groups except the source suites explicitly listed in CMake.
        with tempfile.TemporaryDirectory(prefix='nex-ci-runtime-objects-') as cache_dir:
            run('ctest',command,runtime_cache=cache_dir)
        report['ctest']=json.loads((Path(evidence)/'ctest-receipt.json').read_text())
        if args.shard or tier=='full':
            text=(Path(evidence)/'LastTest.log').read_text(errors='replace')
            report['case_counts']=[int(n) for n in re.findall(r'Ran (\d+) tests? in ',text)]
            report['skips']=re.findall(r"\.\.\. skipped ['\"]([^'\"]+)",text)
        if tier=='selected' and args.shard!='sdk':
            report['compiler_sha256']=hashlib.sha256((root/'nex').read_bytes()).hexdigest()
            report['ok']=True
            print(json.dumps({'ok':True,'tier':report['tier'],'groups':report['ctest']['observed_groups'],
                              'sdk_checked':False}),flush=True)
            return
        run('install',['cmake','--install','/build','--prefix','/build/sdk'])
        run('sdk',['python3','/src/tools/linux/sdk_smoke.py','/build/sdk'])
        report['sdk']=json.loads((root/'sdk-smoke.json').read_text())
        if args.live:
            for suite in ('debugging','expressions','generics','constraints','matching','function_debug','bytes_debug','resource_debug','numbers','incremental','native_pages','debug_image','core_dump','core_capsules'):
                run('live-'+suite,['python3','/src/tests/'+suite+'.py','/build/sdk/bin/nex','--live'])
            run('live-string-debug',['python3','/src/tests/string_debug.py','/build/sdk/bin/nex','--live',
                'LiveStringDebug.test_lldb_dap_large_utf8_ranges_snapshots_and_unchanged_stop'])
            run('live-source-ffi',['python3','/src/tests/source_ffi.py','/build/sdk/bin/nex','--live',
                'SourceFFI.test_live_lldb_external_wrapper_watch_and_explicit_execution_arguments'])
            run('live-project-archives',['python3','/src/tests/project_build.py','/build/sdk/bin/nex','--live',
                'Projects.test_live_archive_alias_breakpoint_watch_and_moved_core_without_original_sources'])
            # /build can be a different filesystem from /tmp. This real capsule
            # fixture also includes literal percent signs and Unicode paths.
            image_temp=root/'live-image-tmp';image_temp.mkdir()
            run('live-project-images',['env','TMPDIR='+str(image_temp),'python3','/src/tests/native_images.py','/build/sdk/bin/nex','/build/nex_native_staging_probe','--live',
                'NativeImages.test_live_library_frame_watch_and_moved_core_without_original_images'])
            run('live-project-actions',['python3','/src/tests/project_actions.py','/build/sdk/bin/nex','--live',
                'Actions.test_live_project_debugger_and_built_web_preview'])
            run('live-project-editor',['python3','/src/tests/editor.py','/build/sdk/bin/nex','--live',
                'Editor.test_project_original_provider_breakpoint_and_watch'])
            run('live-server-debug',['python3','/src/tests/server_debug.py','/build/sdk/bin/nex','--live'])
            run('live-cpu-map',['python3','/src/tests/parallel.py','/build/sdk/bin/nex','--live',
                'Parallel.test_live_worker_breakpoint_watch_and_resume_after_source_deletion'])
        report['doctor']=json.loads(subprocess.check_output(['/build/sdk/bin/nex','doctor']))
        report['compiler_sha256']=hashlib.sha256((root/'nex').read_bytes()).hexdigest()
        report['sdk_compiler_sha256']=hashlib.sha256((root/'sdk/bin/nex').read_bytes()).hexdigest()
        report['packages']=subprocess.check_output(['dpkg-query','-W','-f=${Package}\t${Version}\n'],text=True).splitlines()
        report['ok']=True
    except BaseException as error:
        report['error']=str(error);raise
    finally:
        report['seconds']=round(time.monotonic()-started,3);save()
    # Keep completed evidence when the rolling build directory is reused.
    checkpoint=root/'checkpoints'/report['doctor']['version']
    try:
        checkpoint.mkdir(parents=True,exist_ok=True)
        for name in ['verification.json','environment.json','sdk-smoke.json',*[p['name']+'.log' for p in report['phases']]]:
            if (root/name).is_file():shutil.copyfile(root/name,checkpoint/name)
        shutil.copyfile(root/'Testing/Temporary/LastTest.log',checkpoint/'LastTest.log')
    except OSError as error:
        report.update(ok=False,checkpoint_error=str(error));save();raise
    print(json.dumps({'ok':True,'cases':sum(report['case_counts']),'skips':report['skips'],'seconds':report['seconds'],'host':report['doctor']['host']}),flush=True)


if __name__=='__main__':main()
