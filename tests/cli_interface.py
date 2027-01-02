"""Observable CLI help/completion/quiet behavior with real shell callbacks."""
import contextlib
import importlib.util
import io
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest import mock
import support as h

PUBLIC=set('analyze api apply bindgen build openapi changes check context contract core cost debug declarations dep describe diagnose doc doctor emit eval explain export ffi find fmt foreign graph guide help fix bench history identities import init inspect lock lsp memcheck migrate model operations package profile project prompt recover restore run sample search snapshot subgraph task test token toolchain ui verify web completion'.split())


class CLI(h.ToolchainCase):
    def raw(self,*args,ok=True,env=None,executable=h.NEX):
        result=subprocess.run([executable,*map(str,args)],cwd=self.root,capture_output=True,
            text=True,timeout=120,env=None if env is None else {**os.environ,**env})
        self.assertEqual(result.returncode==0,ok,result.stdout+result.stderr)
        return result

    def test_prompt_can_edit_and_test_an_empty_or_existing_project(self):
        card = self.cli('prompt', 'Create a small app')
        self.assertEqual(card['schema'], 'nex.prompt/1')
        self.assertFalse(list(self.root.iterdir()))
        template = card['prompt'].rsplit('\n\n', 1)[-1]
        source = 'module app; fn main()->i64{return 42;} test fn answer()->unit{assert(main()==42);}'
        script = template.replace('// Fill in the complete NEX source here.', source)
        shell = ['powershell', '-NoProfile', '-Command'] if os.name == 'nt' else ['sh', '-c']
        result = subprocess.run([*shell, script], cwd=self.root, capture_output=True, text=True, timeout=120)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual((self.root/'src/main.nex').read_text().strip(), source)
        existing = subprocess.run([h.NEX, 'prompt', '--input', 'orders.csv', '--output', 'report.csv',
                                   '--json', '--', 'decimal.parse_i64'], cwd=self.root, input='Extend it',
                                  text=True, capture_output=True, timeout=60)
        self.assertEqual(existing.returncode, 0, existing.stdout + existing.stderr)
        prompt = json.loads(existing.stdout)['prompt']
        self.assertTrue(prompt.startswith('Extend it'))
        for expected in (source, 'orders.csv', 'report.csv', 'sample', 'parse_i64'):
            self.assertIn(expected, prompt)
        self.assertIn('result<i64>', prompt)
        self.assertIn('Caller: fn main()', prompt)
        self.assertNotIn('init .', prompt)
        self.assertEqual(self.cli('prompt', 'Task', '--input', 'orders.csv', ok=False)['code'], 'E_OPTION')

    def test_prompt_requests_documentation_once_per_selected_module(self):
        script = h.REPO / 'plugins/nex/skills/nex-programming/scripts/api.py'
        spec = importlib.util.spec_from_file_location('nex_prompt_api', script)
        api = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(api)
        output = io.StringIO()
        with mock.patch.object(api, 'published_modules', return_value={}), \
             mock.patch.object(api, 'sdk_json', wraps=api.sdk_json) as sdk, \
             contextlib.redirect_stdout(output):
            status = api.lookup(h.NEX, ['parse_i64', 'decimal.parse_i64', 'csv.open', 'csv.close'],
                                start=True, show_commands=False)
        self.assertEqual(status, 0, output.getvalue())
        queries = [c.args[1:] for c in sdk.call_args_list if c.args[1] == 'doc']
        self.assertEqual(queries, [
            ('doc', '--kind', 'stdlib', '--symbol', 'std::decimal'),
            ('doc', '--kind', 'stdlib', '--symbol', 'std::csv'),
        ])
        for text in ('result<i64>', 'open(', 'close(', 'Caller: server fn main()'):
            self.assertIn(text, output.getvalue())

    @unittest.skipIf(os.name == 'nt', 'the generated ./run launcher is POSIX only')
    def test_prompt_launcher_uses_the_selected_compiler_when_path_differs(self):
        with tempfile.TemporaryDirectory(prefix='other SDK ') as other:
            shadow = Path(other) / 'nex'
            shadow.write_text('#!/bin/sh\nexit 91\n')
            shadow.chmod(0o755)
            env = {'PATH': other + os.pathsep + os.environ['PATH']}
            card = self.cli('prompt', 'Create ./run', env=env)['prompt']
            self.assertIn('source_syntax', card)
            source = ('module app; fn main()->unit !{io} {var total = 0; '
                      'for n in [20,22] {total = total + n;} print(total);} '
                      'test fn answer()->unit {assert(20+22==42);}')
            script = card.rsplit('\n\n', 1)[-1].replace('// Fill in the complete NEX source here.', source)
            self.raw('-c', script, executable='sh', env=env)
            result = self.raw(executable='./run', env=env)
            self.assertEqual(result.stdout.strip(), '42')

    def compiler_for_empty_path(self):
        if os.name!='nt':
            return h.NEX
        # The source-built Windows compiler loads its native DLLs from PATH.
        # Project only its measured DLL closure beside the isolated executable.
        readobj=shutil.which('llvm-readobj')
        self.assertIsNotNone(readobj, 'the native Windows fixture requires LLVM readobj')
        directory=self.root/'isolated-compiler';directory.mkdir()
        executable=directory/'nex.exe'
        shutil.copy2(h.NEX,executable)
        projected=subprocess.run([sys.executable,'-B',h.REPO/'tools/windows/bundle_native.py',executable,
            '--readobj',readobj,'--dependencies',Path(readobj).parent,'--report',self.root/'native-dlls.json'],
            capture_output=True,text=True,timeout=90)
        self.assertEqual(projected.returncode,0,projected.stdout+projected.stderr)
        return executable

    def candidates(self,*words):
        return json.loads(self.raw('complete','--json','--',*words).stdout)['candidates']

    def test_every_command_has_bounded_compiled_help(self):
        # Deliberately invalid metadata must remain unopened by help/query.
        (self.root/'nex.json').write_text('not a project manifest')
        index=self.cli('help');self.assertEqual(index['schema'],'nex.cli-help/1')
        self.assertEqual({c['name'] for c in index['commands']},PUBLIC)
        for command in sorted(PUBLIC|{'complete','inspect-private-task'}):
            with self.subTest(command=command):
                a=self.cli('help',command);b=self.cli(command,'--help')
                self.assertEqual(a,b);self.assertEqual(a['kind'],'command')
                self.assertFalse(a['project_opened']);self.assertFalse(a['command_executed'])
                raw=self.raw(command,'--help','--json')
                self.assertLessEqual(len(raw.stdout.encode()),32768)
                self.assertLessEqual(len(self.raw('help',command).stdout.encode()),16384)
                names=[x['name'] for x in a['options']]
                self.assertEqual(len(names),len(set(names)))
        self.assertEqual(self.raw('--help').stdout,self.raw('help').stdout)
        self.assertEqual(self.raw('-h').stdout,self.raw('help').stdout)
        self.assertEqual(self.cli('build','-h'),self.cli('help','build'))
        self.cli('build','does-not-exist.nex','--help')
        self.raw('help','build',executable=self.compiler_for_empty_path(),
                 env={'PATH':'','NEX_RESOURCE_DIR':str(self.root/'missing-resources')})
        self.assertFalse((self.root/'.nex').exists())
        self.assertEqual((self.root/'nex.json').read_text(),'not a project manifest')

    def test_diagnostics_and_original_option_types(self):
        for args,code in [(['help','unknown'],'E_COMMAND'),(['unknown','--help'],'E_COMMAND'),
            (['build','--unknown','--help'],'E_OPTION'),
            (['build','--overlay','file','--help'],'E_OPTION'),(['fmt','--write','--write'],'E_OPTION'),
            (['describe','--quiet','--quiet'],'E_OPTION'),(['completion','--kind','unknown'],'E_OPTION')]:
            with self.subTest(args=args):self.assertEqual(self.cli(*args,ok=False)['code'],code)
        missing=self.raw('build','--json','--output',ok=False)
        self.assertEqual(json.loads(missing.stdout)['code'],'E_OPTION')
        build=self.cli('help','build')
        options={x['name']:x for x in build['options']}
        for name in ['--profile','--entry','--output','--target','--toolchain','--task-workers']:
            self.assertTrue(options[name]['takes_value'])
        self.assertEqual(options['--output']['aliases'],['-o'])
        for name in ['--help','--json','--quiet','--library','--standalone']:
            self.assertFalse(options[name]['takes_value'])
        self.assertNotIn('--interpreter-only',options)
        test_options={x['name']:x for x in self.cli('help','test')['options']}
        self.assertFalse(test_options['--interpreter-only']['takes_value'])
        self.assertNotIn('--entry',test_options)
        self.assertFalse(self.cli('help','profile')['application_arguments'])
        bad_guide=self.cli('guide','--kind','not-a-guide',ok=False)
        self.assertEqual(bad_guide['code'],'E_OPTION');self.assertIn('nex help guide',bad_guide['message'])
        self.source('module cli;fn main()->i64{return 3;}')
        self.raw('emit','--kind','llvm','-o',self.root/'program.ll')
        self.assertTrue((self.root/'program.ll').is_file())
        self.assertEqual(self.cli('eval','--steps','100')['value'],3)

    def test_contextual_completion_and_literal_passthrough(self):
        self.assertEqual(set(self.candidates('')),PUBLIC)
        self.assertEqual(self.candidates('b'),['bench','bindgen','build'])
        self.assertEqual(self.candidates('help','b'),['bench','bindgen','build'])
        self.assertEqual(self.candidates('build','--pr'),['--profile'])
        self.assertEqual(self.candidates('project','--profile'),['--profile-output'])
        self.assertEqual(self.candidates('build','--profile',''),['debug','profile','release'])
        self.assertEqual(self.candidates('profile','--profile',''),['profile'])
        self.assertEqual(self.candidates('run','--interpreter'),[])
        self.assertEqual(self.candidates('emit','--kind','c'),['cuda'])
        self.assertEqual(self.candidates('guide','--kind','cl'),['cli'])
        self.assertEqual(set(self.candidates('subgraph','--entity','')),
            {'module','type','trait','impl','function','endpoint'})
        self.assertEqual(self.candidates('build','-o','file.nex','--pr'),['--profile'])
        self.assertEqual(self.candidates('build','--profile','release','--pr'),[])
        self.assertEqual(self.candidates('run','--','--pr'),[])
        self.assertEqual(self.candidates('build',''),[])
        self.assertEqual(self.candidates('build','path with spaces/'),[])
        self.assertEqual(self.candidates('unknown','--pr'),[])
        self.assertEqual(self.raw('complete','--','build','--pr').stdout,'--profile\n')
        result=json.loads(self.raw('complete','--json','--','run','--','--pr').stdout)
        self.assertEqual(result['expects'],'application')
        self.assertFalse(result['command_executed']);self.assertFalse(result['filesystem_read'])
        self.assertFalse((self.root/'.nex').exists())

    def test_quiet_retains_results_json_errors_and_program_stdout(self):
        self.source('module cli;fn main()->unit!{io}{print("Я🌍");}')
        ordinary=self.raw('check');quiet=self.raw('check','--quiet')
        self.assertIn('Checked',ordinary.stdout);self.assertEqual(quiet.stdout,'')
        self.assertEqual(self.cli('check'),self.cli('check','--quiet'))
        self.assertEqual(self.raw('eval').stdout,self.raw('eval','--quiet').stdout)
        self.assertEqual(self.cli('eval'),self.cli('eval','--quiet'))
        self.assertEqual(self.cli('run','--profile','release','--quiet')['stdout'],'Я🌍\n')
        self.assertEqual(self.raw('run','--profile','release','--quiet').stdout,'Я🌍\n')
        preview=self.raw('fmt',self.file).stdout
        self.assertEqual(self.raw('fmt',self.file,'--quiet').stdout,preview)
        self.assertEqual(self.cli('fmt',self.file),self.cli('fmt',self.file,'--quiet'))
        failed=self.raw('fmt',self.file,'--check','--quiet',ok=False)
        self.assertIn('Needs formatting',failed.stderr)
        self.source('module cli;fn main()->i64{return missing;}')
        failed=self.raw('check','--quiet',ok=False)
        self.assertIn('E_NAME',failed.stderr)
        self.assertEqual(self.cli('check',ok=False),self.cli('check','--quiet',ok=False))
        created=self.root/'new'
        self.assertEqual(self.raw('init',created,'--quiet').stdout,'')
        self.assertTrue((created/'nex.json').is_file())
        self.assertEqual(json.loads((created/'nex.json').read_text())['language'],'0.30')
        self.assertEqual(self.cli('init',created,'--quiet',ok=False)['code'],'E_EXISTS')
        for old in ('0.28','0.29'):
            retired=self.root/f'init-{old}'
            self.assertEqual(self.cli('init',retired,'--language-version',old,ok=False)['code'],'E_OPTION')
            self.assertFalse(retired.exists())
        selected=self.root/'init-030'
        self.assertEqual(self.raw('init',selected,'--quiet','--language-version','0.30').returncode,0)
        self.assertEqual(json.loads((selected/'nex.json').read_text())['language'],'0.30')
        self.assertEqual(self.cli('check',cwd=selected)['ok'],True)
        self.assertTrue((selected/'nex.build.json').is_file())
        self.assertEqual(self.cli('project','--kind','plan',cwd=selected)['ok'],True)
        self.assertEqual(self.raw('init',self.root/'init-bad','--quiet','--language-version','0.31',ok=False).returncode,1)

    def test_init_reports_entry_and_runnable_test(self):
        created = self.root / 'nested' / 'NEX demo'
        receipt = self.cli('init', created)
        directory = Path(receipt['directory'])
        self.assertEqual(directory, created)
        manifest = json.loads((directory / 'nex.json').read_text(encoding='utf-8'))
        self.assertEqual(receipt['entry'], manifest['entry'])
        self.assertTrue((directory / receipt['entry']).is_file())
        command, *args = receipt['test_command'].split()
        self.assertEqual(command, 'nex')
        result = json.loads(self.cli(*args, cwd=directory, machine=False).stdout)
        self.assertTrue(result['ok'])
        self.assertEqual([test['name'] for test in result['tests'] if test['ok']], ['app::sum_test'])

    def test_shell_scripts_and_actual_bash_zsh_callbacks(self):
        scripts={shell:self.cli('completion','--kind',shell)['script']
            for shell in ['bash','zsh','fish','powershell']}
        for shell,script in scripts.items():
            path=self.root/('completion.'+shell);path.write_text(script,encoding='utf-8',newline='\n')
            self.assertIn('nex complete --',script)
            self.assertEqual(self.raw('completion','--kind',shell).stdout,script)
        bindir=self.root/'bin';bindir.mkdir()
        if os.name=='nt':
            # The callback's selected executable is the actual compiler.
            bindir=Path(h.NEX).parent
        else:(bindir/'nex').symlink_to(h.NEX)
        env={**os.environ,'PATH':str(bindir)+os.pathsep+os.environ.get('PATH','')}
        candidates=[('bash',shutil.which('bash')),('zsh',shutil.which('zsh'))]
        ignored=()
        if os.name=='nt':
            # Windows includes WSL launcher aliases. Use an installed shell.
            ignored=(Path(os.environ['SystemRoot']).resolve(),
                     (Path(os.environ['LOCALAPPDATA'])/'Microsoft/WindowsApps').resolve())
            candidates.append(('bash',str(Path(os.environ['ProgramFiles'])/'Git/bin/bash.exe')))
        else:
            candidates.append(('bash','/bin/bash'))
        observed=[]
        for kind,shell in dict.fromkeys(candidates):
            if not shell or not Path(shell).is_file():continue
            if any(Path(shell).resolve().is_relative_to(path) for path in ignored):continue
            script='completion.'+kind
            syntax=subprocess.run([shell,'-n',script],cwd=self.root,capture_output=True,text=True,timeout=30)
            self.assertEqual(syntax.returncode,0,syntax.stderr)
            if kind=='bash':
                body='source "$1"; COMP_WORDS=(nex build --pr); COMP_CWORD=2; _nex_complete; printf "%s\\n" "${COMPREPLY[@]}"'
            else:
                body='compdef(){ :; }; compadd(){ print -rl -- "${candidates[@]}"; }; _files(){ :; }; source "$1"; words=(nex build --pr); CURRENT=3; PREFIX=--pr; _nex_complete'
            run=subprocess.run([shell,'-f','-c',body,'nex-test',script],env=env,
                cwd=self.root,capture_output=True,text=True,timeout=30)
            self.assertEqual(run.returncode,0,run.stdout+run.stderr);self.assertEqual(run.stdout,'--profile\n')
            observed.append(shell)
        self.assertTrue(observed or os.name=='nt','Bash or zsh is required for Unix shell qualification')
        print(json.dumps({'executed_shell_callbacks':observed,'fish_or_PowerShell_execution_claimed':False}))

    def test_descriptor_and_language_pack_contract(self):
        cap=self.cli('describe','--field','cli_interface')['value']
        pack=json.loads((h.REPO/'llm/language-pack.json').read_text())
        self.assertEqual(cap,pack['cli_interface'])
        self.assertIn('nex help',json.dumps(self.cli('guide','--kind','cli')))

    def test_native_sample_isolates_cases_and_reports_first_difference(self):
        self.source('''module app;
import "./copy.nex" as lib;
server fn main() -> unit !{fs} { lib::copy(); }
''')
        (self.root/'copy.nex').write_text('''module copy;
import "std/file_io.nex" as io;
pub server fn copy() -> unit !{fs} {
  let src: file = unwrap(file_open_read("in/data"));
  let data: bytes = unwrap(file_read(src, 1024));
  assert(file_close(src));
  if data == utf8_bytes("skip") { return; }
  let dst: file = unwrap(file_open_write("out/result"));
  unwrap(io::write_all(dst, data));
  assert(file_close(dst));
}
''', encoding='utf-8')
        def sample(cases, *, output='out/result', extra=()):
            return subprocess.run([h.NEX, 'sample', *extra, '--input', 'in/data', '--output', output],
                                  cwd=self.root, input=json.dumps(cases), capture_output=True, text=True, timeout=120)
        cases = [['é\r\n', 'é\r\n'], ['', '']]
        success = sample(cases)
        self.assertEqual((success.returncode, success.stdout), (0, 'PASS 2\n'), success.stderr)
        failure = sample(cases + [['ab', 'ac']], extra=(str(self.file), '--json'))
        self.assertNotEqual(failure.returncode, 0)
        result = json.loads(failure.stdout)
        self.assertEqual((result['passed'], result['case']), (2, 3))
        self.assertIn('byte 1', result['message'])
        missing = sample([['first','first'], ['skip','first']], extra=('--json',))
        self.assertNotEqual(missing.returncode, 0)
        result = json.loads(missing.stdout)
        self.assertEqual((result['passed'], result['case']), (1, 2))
        self.assertIn('missing', result['message'])
        for invalid in ('in/data', '../result'):
            self.assertNotEqual(sample(cases, output=invalid).returncode, 0)
        self.assertNotEqual(sample([]).returncode, 0)
        self.assertFalse((self.root/'in').exists())
        self.assertFalse((self.root/'out').exists())


if __name__=='__main__':unittest.main()
