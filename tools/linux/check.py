#!/usr/bin/env python3
"""Build the pinned Linux environment, then verify NEX without external network."""
import argparse
import hashlib
import json
from pathlib import Path
import platform
import shutil
import subprocess
import sys
import time
import uuid

sys.path.insert(0, str(Path(__file__).resolve().parent))
from nex_docker_mount import mount
from debugger_packages import prepare as prepare_debugger_packages


def prepare_image(command, log_path):
    """Retain each preparation failure; retry only bounded DNS download faults."""
    for attempt in range(1, 4):
        with log_path.open('wb') as log:
            result = subprocess.run(command, stdout=log, stderr=subprocess.STDOUT)
        if not result.returncode:
            return
        # Read only the tail: image-build logs can grow without bound. The
        # complete original remains in the always-uploaded artifact.
        with log_path.open('rb') as log:
            log.seek(0, 2)
            log.seek(max(0, log.tell() - 16384))
            tail = log.read().decode('utf-8', errors='replace')
        print(f'Linux dependency image preparation failed; NEX checks have not started. Full log: {log_path}', file=sys.stderr)
        print(tail, file=sys.stderr, flush=True)
        # APT's own Acquire::Retries does not always retry a resolver failure.
        # Reuse successful Docker layers and retain the original failed bytes.
        # Compiler/test execution occurs later and is never retried here.
        dns_failure = any(marker in tail.lower() for marker in (
            'could not resolve', 'temporary failure resolving',
            'temporary failure in name resolution'))
        if dns_failure and attempt < 3:
            saved = log_path.with_name(f'{log_path.stem}.attempt-{attempt}{log_path.suffix}')
            log_path.replace(saved)
            print(f'Retrying dependency image after DNS failure ({attempt}/3); saved {saved}', file=sys.stderr, flush=True)
            time.sleep(5 * attempt)
            continue
        raise subprocess.CalledProcessError(result.returncode, command)


def verify_installed_sdk(output,image,arch,live=False):
    # A second container sees only the installed SDK and a new evidence directory.
    # The earlier /src mount cannot accidentally satisfy missing SDK resources.
    verification=output/'verification.json'
    report=json.loads(verification.read_text())
    if not report['ok']:raise RuntimeError('source verification did not pass')
    evidence=output/'sdk-acceptance'/uuid.uuid4().hex
    evidence.mkdir(parents=True)
    isolated=['docker','run','--rm','--platform','linux/'+arch,'--network','none',
        *mount(output/'sdk', '/sdk'),
        *mount(evidence, '/evidence', readonly=False), '--workdir', '/tmp']
    # Maintained source-free phases exercise debugger-backed resource helpers
    # even without the additional opt-in live debugger matrix.
    isolated+=['--cap-add=SYS_PTRACE','--security-opt','seccomp=unconfined']
    isolated += [image,'python3','/sdk/share/nex/tools/sdk_acceptance.py','/sdk',
                 '--output','/evidence/workflow','--forbid-source','/src','--browser']
    if live:isolated.append('--live')
    phase={'name':'source-free-sdk','command':isolated,'status':'running'}
    report['phases'].append(phase);report['ok']=False
    def save():verification.write_text(json.dumps(report,indent=2)+'\n')
    save();started=time.monotonic()
    try:
        with (output/'source-free-sdk.log').open('w') as log:
            result=subprocess.run(isolated,stdout=log,stderr=subprocess.STDOUT)
        phase['exit_code']=result.returncode
        if result.returncode:raise RuntimeError('source-free SDK failed; inspect '+str(evidence/'workflow/report.json'))
        accepted=json.loads((evidence/'workflow/report.json').read_text())
        if not accepted['ok'] or accepted['compiler_sha256']!=report['sdk_compiler_sha256'] or any(accepted['doctor'][key]!=report['doctor'][key] for key in ('host','language','version','llvm','verifier_version','native_compiler')):
            raise RuntimeError('source-free SDK differs from the verified compiler')
        shutil.copyfile(evidence/'workflow/report.json',output/'source-free-sdk.json')
        report['source_free_sdk']={'ok':True,'report':str(evidence/'workflow/report.json'),
            'compiler_sha256':accepted['compiler_sha256'],'source_checkout_mounted':False,
            'network':'none','live_debugger':live,'browser_build':True,'seconds':accepted['seconds']}
        phase['status']='passed';report['ok']=True
    except BaseException as error:
        phase.update(status='failed',error=str(error));raise
    finally:
        report['seconds']+=round(time.monotonic()-started,3);save()
    checkpoint=output/'checkpoints'/report['doctor']['version']
    try:
        checkpoint.mkdir(parents=True,exist_ok=True)
        for name in ('verification.json','environment.json','source-free-sdk.json','source-free-sdk.log'):
            shutil.copyfile(output/name,checkpoint/name)
    except OSError as error:
        report.update(ok=False,checkpoint_error=str(error));save();raise


def test_dependencies(tier, selected):
    """Only the full run and explicit diagnostics need these optional providers."""
    options = []
    for group, flag in (('model_tools', 'INSTALL_MODEL_TESTS'), ('video_batches', 'INSTALL_VIDEO_TESTS')):
        if tier == 'full' or group in (selected or ()):
            options.extend(('--build-arg', flag + '=1'))
    return options


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source',type=Path,default=Path(__file__).resolve().parents[2])
    parser.add_argument('--output',type=Path)
    parser.add_argument('--arch',choices=('arm64','amd64'),default='arm64' if platform.machine() in ('arm64','aarch64') else 'amd64')
    parser.add_argument('--jobs',type=int,default=2)
    parser.add_argument('--tier',choices=('core','full','selected'),default='full',help='Core is the small baseline; selected diagnoses named groups; full retains SDK stages')
    parser.add_argument('--select',action='append',help='Exact CTest group; repeat with --tier selected')
    parser.add_argument('--skip-image-build',action='store_true')
    parser.add_argument('--without-pinned-debugger', action='store_true',
                        help='Build the core/server toolchain without the LLDB 23 test cohort')
    parser.add_argument('--image',help='Explicit toolchain image/tag; recorded with its immutable image ID')
    parser.add_argument('--shard', choices=('source-1','source-2','source-3','sdk'))
    parser.add_argument('--live',action='store_true',help='Also run real LLDB/DAP tests; requires native ptrace support')
    args=parser.parse_args()
    source=args.source.resolve();output=(args.output or source/'build'/('linux-'+args.arch)).resolve()
    if not (source/'CMakeLists.txt').is_file():parser.error('--source must name a NEX source checkout')
    if not 1<=args.jobs<=8:parser.error('--jobs must be 1..8')
    if args.shard and (args.tier!='full' or args.live):parser.error('--shard requires full offline CI')
    if args.live and args.tier!='full':parser.error('--live requires --tier full')
    if (args.tier=='selected') != bool(args.select):parser.error('--tier selected requires --select; other tiers reject it')
    output.mkdir(parents=True,exist_ok=True);image=args.image or 'nex-linux-toolchain:'+args.arch
    if args.without_pinned_debugger and (args.tier != 'core' or args.skip_image_build):
        parser.error('--without-pinned-debugger requires a core check that assembles its image')
    if not args.skip_image_build:
        image_options = test_dependencies(args.tier, args.select)
        debugger_cache = source/'build/linux-debugger-packages'
        if args.without_pinned_debugger:
            debugger_cache.mkdir(parents=True, exist_ok=True)
            image_options.extend(('--build-arg', 'INSTALL_PINNED_DEBUGGER=0'))
        else:
            lock = source/'tools/linux/debugger-packages.json'
            packages = prepare_debugger_packages(json.loads(lock.read_text()), debugger_cache, args.arch)
            packages['lock_sha256'] = hashlib.sha256(lock.read_bytes()).hexdigest()
            (output/'debugger-packages.json').write_text(json.dumps(packages, indent=2)+'\n')
            print('Verified pinned LLDB packages: '+str(sum(row['cached']for row in packages['packages']))+
                  ' cached, '+str(sum(not row['cached']for row in packages['packages']))+' fetched', flush=True)
        prepare_image(['docker','build','--platform','linux/'+args.arch,'--progress','plain',
                       *image_options,'-f',str(source/'tools/linux/Dockerfile'),'-t',image,str(source)],output/'image.log')
        if args.live:
            base_image=image
            image+='-paged-debugger'
            prepare_image(['docker','build','--platform','linux/'+args.arch,'--progress','plain',
                '--build-arg','TOOLCHAIN_IMAGE='+base_image,
                '-f',str(source/'tools/linux/Debugger.Dockerfile'),'-t',image,str(source)],
                output/'debugger-image.log')
    inspected=json.loads(subprocess.check_output(['docker','image','inspect',image]))[0]
    if inspected['Architecture']!=args.arch:raise RuntimeError('toolchain image architecture differs from selection')
    server=json.loads(subprocess.check_output(['docker','version','--format','{{json .Server}}']))
    image_id=inspected['Id']
    metadata={'image':image,'image_id':image_id,'tier':args.tier,'selected_groups':args.select or [],'target_arch':args.arch,'docker_server_arch':server['Arch'],'emulated':server['Arch']!=args.arch}
    if args.shard:metadata.update(tier='shard',shard=args.shard)
    if args.without_pinned_debugger:
        metadata['pinned_debugger'] = False
    (output/'environment.json').write_text(json.dumps(metadata,indent=2)+'\n')
    command=['docker','run','--rm','--platform','linux/'+args.arch,'--network','none',
        *mount(source, '/src'), *mount(output, '/build', readonly=False), '--workdir', '/build']
    # The full source tier contains real LLDB/DAP tests independently of --live.
    # Match the existing debugger container settings: without them logical
    # breakpoint setup fails at configurationDone in the pinned LLDB cohort.
    if args.tier in ('full','selected'):command+=['--cap-add=SYS_PTRACE','--security-opt','seccomp=unconfined']
    command += [image_id,'python3','/src/tools/linux/verify.py','--jobs',str(args.jobs),'--tier',args.tier]
    for name in args.select or []:command+=['--select',name]
    if args.shard:command+=['--shard',args.shard]
    if args.live:command.append('--live')
    subprocess.run(command,check=True)
    if args.tier=='full' and args.shard in (None,'sdk'):verify_installed_sdk(output,image_id,args.arch,args.live)
    print(json.dumps({'ok':True,'directory':str(output),**metadata},indent=2))


if __name__=='__main__':main()
