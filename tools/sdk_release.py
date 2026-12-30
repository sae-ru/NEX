#!/usr/bin/env python3
"""Assemble an immutable, versioned SDK release from a verified bundle archive."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import stat
import sys

def digest(path):
    value=hashlib.sha256()
    with Path(path).open('rb') as source:
        for block in iter(lambda: source.read(1024*1024), b''):
            value.update(block)
    return value.hexdigest()

def load(path):
    try:return json.loads(Path(path).read_text(encoding='utf-8'))
    except Exception as error:raise SystemExit('invalid JSON: '+str(path)+': '+str(error))

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--bundle',required=True,type=Path)
    parser.add_argument('--archive',required=True,type=Path)
    parser.add_argument('--acceptance-report',required=True,type=Path)
    parser.add_argument('--device-report',action='append',default=[],type=Path,
                        help='SDK 2.6+ device memcheck JSON, repeat for each accelerator host')
    parser.add_argument('--compatibility-report',type=Path,
                        help='Archive-to-archive 0.30 compatibility report for this SDK 1.x archive')
    parser.add_argument('--output',required=True,type=Path)
    parser.add_argument('--notices',required=True,type=Path)
    arguments=parser.parse_args()
    bundle,archive,output=arguments.bundle.resolve(),arguments.archive.resolve(),arguments.output
    manifest=load(bundle/'share/nex/sdk-bundle.json')
    acceptance=load(arguments.acceptance_report)
    notices=arguments.notices.resolve()
    if manifest.get('schema')!='nex.sdk-bundle/1' or manifest.get('ok') is not True:raise SystemExit('bundle manifest is not a successful nex.sdk-bundle/1')
    if acceptance.get('schema')!='nex.sdk-acceptance/1' or acceptance.get('ok') is not True:raise SystemExit('acceptance report is not successful')
    if acceptance.get('version')!=manifest.get('toolchain') or acceptance.get('language')!=manifest.get('language'):raise SystemExit('acceptance identity differs from bundle')
    if not archive.is_file() or not notices.is_file():raise SystemExit('archive or notices missing')
    devices = []
    if tuple(map(int,manifest["toolchain"].split("."))) >= (2,6,0):
        sys.path.insert(0,str(Path(__file__).resolve().parent))
        import sdk_memcheck, nex_memcheck
        try:
            evidence=acceptance["evidence"]["memcheck"]
            sdk_memcheck.validate(evidence,manifest["toolchain"])
            require_phase={"name":"memcheck","status":"passed"}
            if not any(all(phase.get(k)==v for k,v in require_phase.items()) for phase in acceptance["phases"]):
                raise ValueError("missing mandatory memcheck phase")
            binary=bundle/"bin"/("nex.exe" if (bundle/"bin"/"nex.exe").is_file() else "nex")
            if evidence["compiler_sha256"]!=digest(binary) or evidence["compiler_sha256"]!=acceptance.get("compiler_sha256"):
                raise ValueError("memcheck did not run on this compiler")
            devices=[load(item) for item in arguments.device_report]
            sdk_memcheck.validate_devices(devices,manifest["toolchain"],nex_memcheck.probe_hash(bundle/"share/nex/tools"))
        except (KeyError,TypeError,ValueError,AttributeError,OSError) as exc:
            raise SystemExit("memcheck qualification failed: "+str(exc))
    compatibility = arguments.compatibility_report
    if str(manifest['toolchain']).startswith('1.'):
        if not compatibility:
            raise SystemExit('SDK 1.x requires --compatibility-report for the candidate archive')
        checked=load(compatibility)
        checks=checked.get('checks',{})
        if (checked.get('schema')!='nex.sdk-source-compatibility/1' or checked.get('ok') is not True
                or checked.get('language')!='0.30' or checked.get('candidate',{}).get('toolchain')!=manifest['toolchain']
                or checked.get('candidate_archive',{}).get('archive_sha256')!=digest(archive)
                or checked.get('candidate_archive',{}).get('bundle_manifest_sha256')!=digest(bundle/'share/nex/sdk-bundle.json')
                or any(checks.get(name,{}).get('ok') is not True for name in
                       ('consumer_cli','public_stdlib','graph_snapshot','locked_project','published_examples',
                        'published_migration_suite','candidate_migration_suite','backend_agreement'))):
            raise SystemExit('compatibility report does not qualify this SDK archive')
    if output.exists():raise SystemExit('release output must be new')
    version=manifest.get('toolchain');platform=manifest.get('platform') or manifest.get('host') or 'unknown'
    name='nex-'+version+'-'+platform
    output.mkdir(parents=True)
    release=output/name
    release.mkdir()
    shutil.copyfile(archive,release/archive.name)
    shutil.copyfile(notices,release/'THIRD_PARTY_NOTICES.json')
    acceptance_copy=release/'acceptance.json'
    shutil.copyfile(arguments.acceptance_report,acceptance_copy)
    report={'schema':'nex.sdk-release/1','ok':True,'immutable':True,'name':name,
        'version':version,'language':manifest.get('language'),'platform':platform,
        'bundle_manifest_sha256':digest(bundle/'share/nex/sdk-bundle.json'),
        'archive':archive.name,'archive_sha256':digest(release/archive.name),
        'archive_bytes':(release/archive.name).stat().st_size,
        'notices_sha256':digest(release/'THIRD_PARTY_NOTICES.json'),
        'acceptance_sha256':digest(acceptance_copy),
        'acceptance_phases':len(acceptance.get('phases',[])),
        'browser_build':acceptance.get('browser_build') if acceptance.get('browser_build') is not None else bool(acceptance.get('evidence',{}).get('browser_build')),
        'live_debugger':acceptance.get('live_debugger') if acceptance.get('live_debugger') is not None else bool(acceptance.get('evidence',{}).get('live_debugger'))}
    names = ['release.json','acceptance.json','THIRD_PARTY_NOTICES.json',archive.name]
    if devices:
        (release/'device-memory.json').write_text(json.dumps(devices,indent=2)+'\n',encoding='utf-8')
        report['device_memory_sha256']=digest(release/'device-memory.json')
        names.append('device-memory.json')
    if compatibility:
        shutil.copyfile(compatibility,release/'compatibility.json')
        report['compatibility_sha256']=digest(release/'compatibility.json')
        names.append('compatibility.json')
    (release/'release.json').write_text(json.dumps(report,indent=2,sort_keys=True)+'\n',encoding='utf-8')
    (release/'SHA256SUMS').write_text(''.join(digest(release/name)+'  '+name+'\n' for name in names),encoding='utf-8')
    for path in release.iterdir():os.chmod(path,0o444)
    os.chmod(release,0o555);os.chmod(output,0o555)
    print(json.dumps(report,sort_keys=True))
    return 0

if __name__=='__main__':sys.exit(main())
