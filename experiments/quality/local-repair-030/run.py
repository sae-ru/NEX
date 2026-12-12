"""One local call per task and language. Reject any output outside a pure expression grammar."""
import argparse
import ast
import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys
from tempfile import TemporaryDirectory
import uuid

from tasks import LANGS, SYSTEM, tasks, checks, source, spelling, prompt
HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent/'llm-campaign-v1'))
import local_provider as provider

SAMPLING = {'top_k': 40, 'min_p': 0, 'repeat_penalty': 1}
LIMIT = 128


def allowed(task, expr):
    if task.names=='xs':
        return expr in ('xs','updated')
    if task.name=='field':
        return expr=='item.value'
    if not 0<len(expr)<=180 or not re.fullmatch(r'[a-z0-9 ()%+*<>=!&|\-]+',expr):
        return False
    if re.search(r'\+\+|--|\*\*|<<|>>|%(?! *[1-9][0-9]{0,4}\b)|(?<![=!<>])=(?!=)',expr):
        return False
    safe = spelling(re.sub(r'!(?!=)', ' not ', expr),'Python').strip()
    try:
        tree = ast.parse(safe,mode='eval')
    except (ValueError,SyntaxError):
        return False
    names = set(task.names.split())
    if task.name=='total':
        names.add('total')
    for node in ast.walk(tree):
        if type(node) not in (ast.Expression,ast.Compare,ast.BoolOp,ast.UnaryOp,ast.BinOp,ast.Constant,
                              ast.Name,ast.Load,ast.Eq,ast.NotEq,ast.Lt,ast.LtE,ast.Gt,ast.GtE,ast.And,
                              ast.Or,ast.Not,ast.Add,ast.Sub,ast.Mult,ast.Mod,ast.UAdd,ast.USub):
            return False
        if isinstance(node,ast.Name) and node.id not in names:
            return False
        if isinstance(node,ast.Constant) and (type(node.value)!=int or node.value>10000):
            return False
    return True


def execute(cmd, cwd):
    return subprocess.run(list(map(str,cmd)),cwd=cwd,text=True,capture_output=True,timeout=45)


def evaluate(task, lang, body, compiler):
    with TemporaryDirectory(prefix='nex-oracle-') as tmp:
        folder = Path(tmp)
        program = body+'\n'+checks(task,lang)
        if lang=='NEX':
            (folder/'main.nex').write_text('module repair;\n'+program)
            ret = execute([compiler,'test','main.nex','--interpreter-only','--json'],folder)
            data = json.loads(ret.stdout)
            return 'pass' if ret.returncode==0 and data.get('ok') else data.get('code','test_failed')
        if lang=='Python':
            (folder/'test.py').write_text(program)
            ret = execute([sys.executable,'-I','-S','-B','test.py'],folder)
            return 'pass' if ret.returncode==0 else 'test_failed'
        (folder/'test.cpp').write_text(('#include <vector>\n' if task.names=='xs' else '')+program)
        ret = execute(['clang++','-std=c++20','-O0','-ftrapv','test.cpp','-o','test'],folder)
        if ret.returncode:
            return 'compile_failed'
        return 'pass' if execute([folder/'test'],folder).returncode==0 else 'test_failed'


def auto(task, compiler):
    with TemporaryDirectory(prefix='nex-fix-') as tmp:
        folder = Path(tmp)
        path = folder/'main.nex'
        path.write_text('module repair;\n'+source(task,'NEX',task.bug))
        result = execute([compiler,'fix','main.nex','--all','--apply','--json'],folder)
        info = json.loads(result.stdout)
        if result.returncode:
            return {'status': info['code']}
        body = path.read_text().removeprefix('module repair;\n')
        return {'status': evaluate(task,'NEX',body,compiler), 'source': body,
                'diagnostics': [step['diagnostic']['code'] for step in info['edits']]}


def controls(compiler):
    fixes = {}
    for task in tasks:
        for lang in LANGS:
            for good, expr in ((False,task.bug),(True,task.reference)):
                expr = spelling(expr,lang)
                if good and not allowed(task,expr):
                    raise ValueError((task.name,lang,expr))
                status = evaluate(task,lang,source(task,lang,expr),compiler)
                if (status=='pass')!=good:
                    raise ValueError((task.name,lang,good,status))
        fixes[task.name] = auto(task,compiler)
        print(task.name, len(task.cases), fixes[task.name]['status'],flush=True)
    return fixes


def score(report, compiler):
    summaries = {}
    for lang in LANGS:
        rows = [r for r in report['calls'] if r['lang']==lang]
        if [r['name'] for r in rows]!=[t.name for t in tasks]:
            raise ValueError('Missing or duplicated calls')
        for row, task in zip(rows,tasks):
            text = row['answer'].strip()
            if row.get('error'):
                outcome = 'transport_failed'
            elif not allowed(task,text):
                outcome = 'format_failed'
            else:
                outcome = evaluate(task,lang,source(task,lang,text),compiler)
            if row.get('status',outcome)!=outcome:
                raise ValueError('Replay differs from reported test result')
            row['status'] = outcome
        summaries[lang] = {'passed':sum(r['status']=='pass' for r in rows),'calls':len(rows)}
        for key in ('input_tokens','output_tokens'):
            summaries[lang][key] = (sum(r['usage'][key] for r in rows)
                                    if all(r['usage'] is not None for r in rows) else None)
    return summaries


def collect(report, folder, lms):
    instance = 'nex-cost-'+uuid.uuid4().hex
    client = provider.Client('http://127.0.0.1:1234')
    if not any(m['key']==provider.MODEL for m in client.models()['models']):
        raise ValueError('Local Qwen weights missing')
    cmd = [lms,'load',provider.MODEL,'--identifier',instance,'--context-length','16384',
           '--parallel','1','--gpu','max','--no-speculative-draft-mtp','--ttl','600','--yes']
    try:
        subprocess.run(cmd,timeout=180,check=True,stdout=subprocess.DEVNULL)
        selection = provider.authorized_instance(client.models(),instance)
        client.expected_selection = selection
        report['model'] = selection
        for i,task in enumerate(tasks):
            start = i%len(LANGS)
            for lang in LANGS[start:]+LANGS[:start]:
                args = prompt(task,lang)
                answer, meta = client.chat(instance,SYSTEM,args,folder/(task.name+'-'+lang),
                                           max_tokens=LIMIT,sampling=SAMPLING)
                row = {k: meta[k] for k in ('request_sha256','usage','error','wall_ms')}
                row.update(name=task.name,lang=lang,prompt=args,answer=answer)
                report['calls'].append(row)
                print(task.name,lang,meta['error'] or meta['usage'],flush=True)
    finally:
        if any(x.get('id')==instance for m in client.models()['models'] for x in m['loaded_instances']):
            subprocess.run([lms,'unload',instance],timeout=60,check=True,stdout=subprocess.DEVNULL)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    args = argparse.ArgumentParser()
    args.add_argument('--compiler',type=Path,required=True)
    mode = args.add_mutually_exclusive_group(required=True)
    mode.add_argument('--controls',action='store_true')
    mode.add_argument('--collect',type=Path,metavar='NEW_WORKDIR')
    mode.add_argument('--replay',type=Path,metavar='REPORT_JSON')
    args.add_argument('--lms',type=Path,default=Path.home()/'.lmstudio/bin/lms')
    a = args.parse_args()
    compiler = a.compiler.resolve(strict=True)
    fixes = controls(compiler)
    if a.controls:
        return
    if a.replay:
        report = json.loads(a.replay.read_text())
        if report['fix']!=fixes or report['system']!=SYSTEM:
            raise ValueError('Control or instruction drift')
        for row in report['calls']:
            t = next(t for t in tasks if t.name==row['name'])
            if row['prompt']!=prompt(t,row['lang']):
                raise ValueError('Prompt drift')
        if score(report,compiler)!=report['score']:
            raise ValueError('Score drift')
    else:
        a.collect.mkdir(parents=True,exist_ok=False)
        report = {'schema':'nex.local-expression-repairs/1','system':SYSTEM,'calls':[],'fix':fixes,
                  'sha256': {p.name:digest(p) for p in [compiler,HERE/'tasks.py',HERE/'run.py',Path(provider.__file__)]},
                  'python':sys.version.split()[0],
                  'cpp':execute(['clang++','--version'],HERE).stdout.splitlines()[0],
                  'sampling':dict(SAMPLING,temperature=0,top_p=1,max_output_tokens=LIMIT,reasoning='off'),
                  'cases':{t.name:len(t.cases) for t in tasks}}
        collect(report,a.collect,a.lms)
        report['score'] = score(report,compiler)
        (a.collect/'report.json').write_text(json.dumps(report,indent=2,ensure_ascii=False)+'\n')
    print(report['score'])


if __name__=='__main__':
    main()
