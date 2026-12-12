"""Test the strict NEX policy with and without a compiler repair before inference."""
import argparse
import json
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
import uuid

from run import (LIMIT, SAMPLING, SYSTEM, allowed, checks, digest, evaluate, execute, prompt,
                 provider, source, tasks)


def strict(task, body, compiler):
    with TemporaryDirectory(prefix='nex-strict-') as tmp:
        folder = Path(tmp)
        (folder/'nex.json').write_text(json.dumps({'entry':'main.nex','language':'0.30','strict_results':True}))
        (folder/'main.nex').write_text('module repair;\n'+body+'\n'+checks(task,'NEX'))
        result = execute([compiler,'test','--interpreter-only','--json'],folder)
        report = json.loads(result.stdout)
        return 'pass' if result.returncode==0 and report.get('ok') else report.get('code','test_failed')


def try_fix(task,compiler):
    with TemporaryDirectory(prefix='nex-policy-') as tmp:
        folder = Path(tmp)
        path = folder/'main.nex'
        (folder/'nex.json').write_text(json.dumps({'entry':'main.nex','language':'0.30','strict_results':True}))
        original = 'module repair;\n'+source(task,'NEX',task.bug)
        path.write_text(original)
        result = execute([compiler,'fix','--all','--apply','--json'],folder)
        info = json.loads(result.stdout)
        if result.returncode:
            if path.read_text()!=original or info['code']!='E_FIX':
                raise ValueError('Unexpected fix refusal for '+task.name)
            return None
        candidate = original.encode()
        for step in info['edits']:
            edit = step['fix']
            candidate = candidate[:edit['begin']]+edit['replacement'].encode()+candidate[edit['end']:]
        if not info['applied'] or not info['checked'] or candidate!=path.read_bytes() or info['candidate_hash']!=info['source_hash']:
            raise ValueError('Unverified edit')
        return path.read_text().removeprefix('module repair;\n')


def collect(report, folder, lms, pending):
    instance = 'nex-cost-'+uuid.uuid4().hex
    client = provider.Client('http://127.0.0.1:1234')
    if not any(m['key']==provider.MODEL for m in client.models()['models']):
        raise ValueError('Missing local weights')
    try:
        subprocess.run([lms,'load',provider.MODEL,'--identifier',instance,'--context-length','16384',
                        '--parallel','1','--gpu','max','--no-speculative-draft-mtp','--ttl','600','--yes'],
                       timeout=180,check=True,stdout=subprocess.DEVNULL)
        client.expected_selection = provider.authorized_instance(client.models(),instance)
        report['model'] = client.expected_selection
        for task in pending:
            text = prompt(task,'NEX')
            answer, meta = client.chat(instance,SYSTEM,text,folder/task.name,max_tokens=LIMIT,sampling=SAMPLING)
            row = {k:meta[k] for k in ('request_sha256','usage','error','wall_ms')}
            row.update(prompt=text,answer=answer)
            report['calls'][task.name] = row
            print(task.name,row['error'] or row['usage'],flush=True)
    finally:
        if any(x['id']==instance for m in client.models()['models'] for x in m['loaded_instances']):
            subprocess.run([lms,'unload',instance],check=True,timeout=60,stdout=subprocess.DEVNULL)


def model_status(row, task, compiler):
    if row['prompt']!=prompt(task,'NEX'):
        raise ValueError('Prompt drift')
    if row['error']:
        return 'transport_failed'
    answer = row['answer'].strip()
    return strict(task,source(task,'NEX',answer),compiler) if allowed(task,answer) else 'format_failed'


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--baseline',type=Path,required=True)
    parser.add_argument('--compiler',type=Path,required=True)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument('--collect',type=Path)
    mode.add_argument('--replay',type=Path)
    parser.add_argument('--lms',type=Path,default=Path.home()/'.lmstudio/bin/lms')
    a = parser.parse_args()
    compiler = a.compiler.resolve(strict=True)
    baseline = json.loads(a.baseline.read_text())
    if baseline['system']!=SYSTEM or baseline['sampling']!=dict(SAMPLING,temperature=0,top_p=1,
                                                               max_output_tokens=LIMIT,reasoning='off'):
        raise ValueError('Sampling drift')
    # Independent exception review of one specific response from the initial
    # trial. Run a fixed literal only. Do not broaden the original scorer.
    exceptional = [r for r in baseline['calls'] if r['status']!='pass']
    reviewed = None
    if len(exceptional)==1:
        row = exceptional[0]
        if (row['lang'],row['name'],row['answer'])==('Python','replace','[42] + xs[1:]'):
            replace = next(t for t in tasks if t.name=='replace')
            reviewed = evaluate(replace,'Python',source(replace,'Python','[42] + xs[1:]'),compiler)
    direct = {r['name']:r for r in baseline['calls'] if r['lang']=='NEX'}
    before = {t.name:model_status(direct[t.name],t,compiler) for t in tasks}
    candidates = {t.name:try_fix(t,compiler) for t in tasks}
    pending = [t for t in tasks if candidates[t.name] is None]
    if a.collect:
        a.collect.mkdir(parents=True,exist_ok=False)
        report = {'schema':'nex.local-fix-first/1','compiler_sha256':digest(compiler),
                  'baseline_sha256':digest(a.baseline),'policy_sha256':digest(Path(__file__)),'calls':{}}
        collect(report,a.collect,a.lms,pending)
    else:
        report = json.loads(a.replay.read_text())
    calls = report['calls']
    if set(calls)!={t.name for t in pending} or report['baseline_sha256']!=digest(a.baseline):
        raise ValueError('Control drift')
    if any(report['model'][k]!=baseline['model'][k] for k in ('model_key','quantization','config')):
        raise ValueError('Model drift')
    after = {t.name:(strict(t,candidates[t.name],compiler) if candidates[t.name] is not None
                     else model_status(calls[t.name],t,compiler)) for t in tasks}
    totals = {k:(sum(r['usage'][k] for r in calls.values())
                 if all(r['usage'] is not None for r in calls.values()) else None)
              for k in ('input_tokens','output_tokens')}
    result = dict(strict_direct=before,strict_fix_first=after,applied=candidates,
                  reviewed_python_replace=reviewed,model_tokens=totals)
    if a.collect:
        report['result'] = result
        (a.collect/'report.json').write_text(json.dumps(report,indent=2)+'\n')
    elif result!=report['result']:
        raise ValueError('Result drift')
    print('Strict direct:',before,'Strict fix first:',after,'Python literal:',reviewed,'Usage:',totals)


if __name__=='__main__':
    main()
