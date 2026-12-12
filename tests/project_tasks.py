from host_fixture import python_executable
"""Task acceptance and replay must retain the declared physical architecture."""
import copy,json,os,shutil,subprocess
from pathlib import Path,PurePosixPath
import unittest
import support as harness

class ProjectTasks(harness.ToolchainCase):
    def setUp(self):
        super().setUp();self.root=self.root/'project % 🧠';self.root.mkdir()
        for name in ('core','producer','app','browser','unused'):(self.root/name).mkdir()
        self.package=self.root.parent/'external words';self.package.mkdir()
        (self.package/'text.nex').write_text('module words;pub fn decorate(value:str)->str{return value+" 🧠";}', newline="\n")
        (self.package/'nex.json').write_text(json.dumps({'schema':'nex.project/1','language':harness.CURRENT_LANGUAGE,'entry':'text.nex'}), newline="\n")
        (self.package/'secret.txt').write_text('NEX_UNRELATED_PACKAGE_FILE_078', newline="\n")
        (self.root/'nex.json').write_text(json.dumps({'schema':'nex.project/1','language':harness.CURRENT_LANGUAGE,'entry':'app/main.nex','libraries':{'words':str(self.package)}}), newline="\n")
        (self.root/'core/value.nex').write_text('module core;pub fn compute(n:i64)->i64{return n*2;}test fn twice()->unit{assert(compute(21)==42);}', newline="\n")
        (self.root/'producer/main.nex').write_text('''module producer;import "../core/value.nex" as c;import "words/text.nex" as w;
pub fn render()->str{return w::decorate(str(c::compute(21)));}test fn rendered()->unit{assert(render()=="42 🧠");}''', newline="\n")
        (self.root/'app/main.nex').write_text('''module app;import "../producer/main.nex" as p;
fn main()->unit!{io}{print(p::render());}test fn correct()->unit{assert(p::render()=="42 🧠");}''', newline="\n")
        (self.root/'browser/main.nex').write_text('''module browser;import "std/web.nex" as w;import "../core/value.nex" as c;
client fn initial()->i64{return c::compute(21);}client fn title()->str{return "Tasks";}
client fn update(s:i64,e:w::Event)->i64{return s+1;}
client fn view(s:i64)->w::View{return w::element("main",[],[],[w::text(str(s))]);}
client test fn correct()->unit{assert(initial()==42);}''', newline="\n")
        (self.root/'unused/main.nex').write_text('module unused;pub fn value()->str{return "NEX_UNSELECTED_SOURCE_SENTINEL_078";}', newline="\n")
        self.architecture={'schema':'nex.project-build/1','default_configuration':'debug',
          'configurations':{p:{'profile':p} for p in ('debug','release','profile')},
          'components':{
            'core':{'kind':'static_library','root':'core','entry':'core/value.nex','entry_function':'compute'},
            'producer':{'kind':'shared_library','root':'producer','entry':'producer/main.nex','entry_function':'render','dependencies':{'core':'static'}},
            'app':{'kind':'executable','root':'app','entry':'app/main.nex','dependencies':{'producer':'dynamic'}},
            'browser':{'kind':'web','root':'browser','entry':'browser/main.nex','dependencies':{'core':'source'}},
            'unused':{'kind':'source','root':'unused','entry':'unused/main.nex'}}}
        self.save_architecture()
    def save_architecture(self):(self.root/'nex.build.json').write_text(json.dumps(self.architecture), newline="\n")
    def scaffold(self,component='app',configuration='debug'):
        return self.cli('task','nex.build.json','--kind','init','--component',component,'--configuration',configuration,timeout=120)
    def save_task(self,task):
        task.update(id='architecture-task',title='Project acceptance',goal='Preserve checked binary dependencies and observable behavior')
        (self.root/'task.json').write_text(json.dumps(task), newline="\n")
    def task(self,kind,*args,**kwargs):return self.cli('task','task.json','--kind',kind,*args,timeout=600,**kwargs)
    def add(self,task,check,symbol):
        check['program']='app';task['checks'].append(check)
        task['requirements'].append({'id':check['id'],'text':'Reviewed architecture acceptance','targets':[check['target']],
            'checks':[check['id']],'bindings':[{'program':'app','kind':'function','symbol':symbol}]})
    def test_shipped_project_task_contract_is_current_and_compiler_checked(self):
        example=self.root.parent/'shipped project task % 🧠'
        shutil.copytree(harness.REPO/'examples/project-tasks',example,ignore=shutil.ignore_patterns('.nex'))
        contract=json.loads((example/'task.json').read_text())
        metadata=json.loads((example/'nex.json').read_text())
        self.assertEqual(metadata['language'],harness.CURRENT_LANGUAGE)
        self.assertEqual(contract['language'],'0.28')  # Independent acceptance protocol.
        scaffold=self.cli('task','nex.build.json','--kind','init','--component','app',
            '--configuration','debug',cwd=example,timeout=120)
        self.assertEqual(contract['language'],scaffold['language'])
        self.assertEqual(contract['programs'],scaffold['programs'])
        self.assertEqual([c['tests'] for c in contract['checks'] if c['kind']=='test'],
            [c['tests'] for c in scaffold['checks'] if c['kind']=='test'])
        self.assertFalse((example/'.nex').exists())
        sources={str(p.relative_to(example)):p.read_bytes() for p in example.rglob('*') if p.is_file()}
        checked=self.cli('task','task.json','--kind','check',cwd=example,timeout=120)
        self.assertTrue(checked['ok'])
        self.assertEqual(len(checked['checks']),5)
        self.assertTrue(all(c['status']=='ready' for c in checked['checks']))
        self.assertEqual(sources,{str(p.relative_to(example)):p.read_bytes() for p in example.rglob('*')
            if p.is_file() and '.nex' not in p.relative_to(example).parts})
    def test_scaffold_check_are_readonly_architecture_and_pin_exact_configurations_and_tests(self):
        task=self.scaffold();self.assertFalse((self.root/'.nex').exists())
        plan=self.cli('project','--component','app');self.assertEqual(task['programs'][0]['project']['architecture_hash'],plan['architecture_hash'])
        self.assertEqual({c['configuration'] for c in task['checks']},{'debug'});self.assertFalse(any('profile' in c for c in task['checks']))
        self.save_task(task);before=self.cli('check')['revision'];checked=self.task('check');self.assertTrue(checked['ok'])
        self.assertEqual(self.cli('history')['head'],before);self.assertFalse((self.root/'.nex/build').exists())
        self.architecture['components']['app']['dependencies']['producer']='source';self.save_architecture()
        self.assertEqual(self.task('check',ok=False)['code'],'E_TASK_PROJECT')
    def test_real_binary_run_tests_profile_artifacts_and_source_deleted_replay(self):
        task=self.scaffold()
        for check in task['checks']:
            if check['kind']=='test':
                # The first test and its replay compile the native runtime from scratch.
                check['timeout_seconds']=120
        self.add(task,{'id':'run','kind':'run','target':'native','configuration':'debug','expect':{'stdout':'42 🧠\n','exit_code':0}},'app::main')
        self.add(task,{'id':'profile','kind':'profile','target':'native','configuration':'profile','entry':'app::main','scenario':'one render',
            'budget':{'max_calls':{'producer::render':'1'},'max_peak_handles':'100000'}},'producer::render')
        self.save_task(task);checked=self.task('check');run=self.task('run','--task-hash',checked['task_hash']);self.assertTrue(run['ok'])
        receipt=Path(run['output']);full=json.loads(receipt.read_text());self.assertTrue(all(c['status']=='passed' for c in full['checks']))
        capture=json.loads((receipt.parent/'inputs/projects/app.json').read_text());raw=json.dumps(capture,ensure_ascii=False)
        self.assertNotIn('NEX_UNRELATED_PACKAGE_FILE_078',raw);self.assertNotIn('NEX_UNSELECTED_SOURCE_SENTINEL_078',raw)
        native=next(c for c in full['checks'] if c['id']=='build-native');artifact=receipt.parent/next(c['directory'] for c in native['components'] if c['component']=='app')/'app'
        child=subprocess.run([str(artifact)],cwd='/',capture_output=True,text=True,timeout=20);self.assertEqual((child.returncode,child.stdout),(0,'42 🧠\n'))
        app_compile=json.loads((artifact.parent/'compilation.json').read_text());self.assertTrue(all(u['identity'].startswith('app::') for u in app_compile['units']))
        self.assertEqual(len(app_compile['owned_images']),2);self.assertEqual(sum(i['kind']=='runtime' for i in app_compile['owned_images']),1)
        run_check=next(c for c in full['checks'] if c['id']=='run');self.assertIn('once',run_check['reference_skip_reason']);self.assertNotIn('reference',run_check)
        moved=self.root.parent/'moved run';shutil.copytree(receipt.parent,moved,symlinks=True)
        shutil.rmtree(self.package);shutil.rmtree(self.root)
        replay=self.cli('task',moved/'receipt.json','--kind','replay','--directory',moved.parent/'replayed',cwd=moved.parent,timeout=600)
        self.assertTrue(replay['ok']);self.assertEqual(replay['programs'],run['programs'])
    def test_archived_graph_candidate_overlays_code_without_materializing_it_in_original_sources(self):
        task=self.scaffold();self.add(task,{'id':'run','kind':'run','target':'native','configuration':'debug','expect':{'stdout':'42 🧠\n','exit_code':0}},'app::main');self.save_task(task)
        old=self.cli('check')['revision'];p=self.root/'core/value.nex';changed=p.read_text().replace('n*2','n*3');p.write_text(changed, newline="\n")
        run=self.task('run','--revision',old);self.assertTrue(run['ok']);self.assertEqual(p.read_text(),changed);self.assertEqual(self.cli('history')['head'],old)
    def test_current_toolchain_catalogue_is_required_and_check_never_executes_its_driver(self):
        doctor=self.cli('doctor');driver=self.root/'compiler';marker=self.root/'driver-ran'
        driver=python_executable(driver,'#!/usr/bin/env python3\nimport os,sys\nfrom pathlib import Path\nPath('+repr(str(marker))+').write_text("ran")\nos.execv('+repr(doctor['native_compiler'])+',['+repr(doctor['native_compiler'])+',*sys.argv[1:]])\n',doctor['native_compiler'])
        config=self.root/'toolchain.json';config.write_text(json.dumps({**harness.host_toolchain_defaults(doctor),'compiler':str(driver)}), newline="\n")
        self.architecture['configurations']['debug']['toolchain']='toolchain.json';self.save_architecture();task=self.scaffold();self.save_task(task)
        self.assertTrue(all(c.get('toolchain')=='project' for c in task['checks']));self.assertFalse(marker.exists())
        self.assertEqual(self.task('check',ok=False)['code'],'E_TASK_TOOLCHAIN');self.assertFalse(marker.exists())
        catalog=self.root/'trusted.json';catalog.write_text(json.dumps({'project':str(config)}), newline="\n");self.assertTrue(self.task('check','--toolchains',catalog)['ok']);self.assertFalse(marker.exists())
    def test_browser_task_retains_client_sources_and_reuses_project_web_artifacts(self):
        task=self.scaffold('browser');self.save_task(task);run=self.task('run');self.assertTrue(run['ok'])
        receipt=Path(run['output']);full=json.loads(receipt.read_text());web=next(c for c in full['checks'] if c['id']=='build-web')
        component=next(c for c in web['components'] if c['component']=='browser');dist=receipt.parent/component['directory']/'dist';self.assertTrue((dist/'index.html').is_file())
        capture=json.loads((receipt.parent/'inputs/projects/app.json').read_text());self.assertTrue(any('/lib/web.nex' in p for p in capture['files']))
    def test_component_package_aliases_retain_actual_archive_ownership(self):
        p=self.root/'nex.json';metadata=json.loads(p.read_text());metadata['libraries']['alias']='core';p.write_text(json.dumps(metadata), newline="\n")
        p=self.root/'producer/main.nex';p.write_text(p.read_text().replace('"../core/value.nex"','"alias/value.nex"'), newline="\n")
        self.save_task(self.scaffold());run=self.task('run');self.assertTrue(run['ok'])
        full=json.loads(Path(run['output']).read_text());self.assertTrue(all(c['status']=='passed' for c in full['checks']))
    def test_build_test_preserves_effectful_code_without_executing_or_opening_a_graph(self):
        p=self.root/'app/main.nex';p.write_text(p.read_text()+'\nserver test fn once()->unit!{fs}{unwrap(file_write_text("executed","once"));}\n', newline="\n")
        env={'NEX_FILES_ROOT':str(self.root),'NEX_FILES_WRITE':'1'}
        result=self.cli('project','--kind','build-test','--component','app','--symbol','app::once',env=env,timeout=300)
        self.assertEqual(result['schema'],'nex.project-test-build/1');self.assertFalse(result['test_execution']);self.assertFalse(result['graph_store_opened'])
        self.assertFalse((self.root/'executed').exists());self.assertFalse((self.root/'.nex/graph.db').exists())
        artifact=next(a for a in result['build']['artifacts'] if a['component']=='app')
        child=subprocess.run([artifact['artifact']],cwd=self.root,env={**os.environ,**env},capture_output=True,text=True,timeout=30)
        self.assertEqual(child.returncode,0,child.stdout+child.stderr);self.assertEqual((self.root/'executed').read_text(),'once')

    @unittest.skipUnless(os.name=='nt','Windows CreateProcessW working-directory boundary')
    def test_long_project_capture_runs_and_replays_with_external_sources(self):
        # The original program is valid; repeating its absolute ancestry below
        # the acceptance run used to push the child CWD beyond MAX_PATH.
        parent=self.root/'long source % 🧠'
        while len(str(parent).encode('utf-16le'))//2<170:
            parent=parent/('длинный-'+ 'x'*25)
        project=parent/'project';(project/'app').mkdir(parents=True)
        words=parent/'words';words.mkdir()
        (words/'nex.json').write_text(json.dumps({'schema':'nex.project/1','language':harness.CURRENT_LANGUAGE,'entry':'text.nex'}),newline='\n')
        (words/'text.nex').write_text('module words;pub fn text()->str{return "42 🧠";}',newline='\n')
        (project/'nex.json').write_text(json.dumps({'schema':'nex.project/1','language':harness.CURRENT_LANGUAGE,'entry':'app/main.nex','libraries':{'words':'../words'}}),newline='\n')
        (project/'app/main.nex').write_text('module long_capture;import "words/text.nex" as w;fn main()->unit !{io}{print(w::text());}',newline='\n')
        architecture={'schema':'nex.project-build/1','default_configuration':'debug','configurations':{'debug':{'profile':'debug'}},
                      'components':{'app':{'kind':'executable','root':'app','entry':'app/main.nex'}}}
        (project/'nex.build.json').write_text(json.dumps(architecture),newline='\n')
        task=self.cli('task','nex.build.json','--kind','init','--component','app','--configuration','debug',cwd=project,timeout=120)
        task.update(id='long-capture',title='Long-path project',goal='Run captured external sources and replay without the original files',checks=[],requirements=[])
        self.add(task,{'id':'run','kind':'run','target':'native','configuration':'debug','expect':{'stdout':'42 🧠\n','exit_code':0}},'long_capture::main')
        (project/'task.json').write_text(json.dumps(task),newline='\n')
        result=self.cli('task','task.json','--kind','run','--directory',self.root.parent/'short-run',cwd=project,timeout=600)
        self.assertTrue(result['ok']);receipt=Path(result['output']);workspace=receipt.parent/'workspaces/app'
        capture_file=receipt.parent/'inputs/projects/app.json';saved=capture_file.read_bytes();capture=json.loads(saved)
        legacy=workspace/capture['project_root'];self.assertGreater(len(str(legacy).encode('utf-16le'))//2,260)
        marker=json.loads((workspace/'capture-layout.json').read_text())
        actual=workspace/'fs'/PurePosixPath(capture['project_root']).relative_to(marker['removed_prefix'])
        self.assertTrue(actual.is_dir());self.assertLess(len(str(actual).encode('utf-16le'))//2,260)
        self.assertEqual(json.loads((actual/'nex.json').read_text())['libraries']['words'],'../words')
        shutil.rmtree(project);shutil.rmtree(words)
        replay=self.cli('task',receipt,'--kind','replay','--directory',self.root.parent/'short-replay',cwd=self.root.parent,timeout=600)
        self.assertTrue(replay['ok']);self.assertEqual(replay['programs'],result['programs'])
        self.assertEqual(capture_file.read_bytes(),saved)
        self.assertEqual((Path(replay['output']).parent/'inputs/projects/app.json').read_bytes(),saved)


    @unittest.skipUnless(os.name=='nt','Windows distinguishes directory and file symbolic links')
    def test_directory_alias_project_runs_and_source_deleted_replays(self):
        (self.root/'app').rename(self.root/'physical-app')
        os.symlink(self.root/'physical-app',self.root/'app',target_is_directory=True)
        task=self.scaffold();task.update(checks=[],requirements=[])
        self.add(task,{'id':'run','kind':'run','target':'native','configuration':'debug','expect':{'stdout':'42 🧠\n','exit_code':0}},'app::main')
        self.save_task(task);run=self.task('run','--directory',self.root.parent/'alias-run');self.assertTrue(run['ok'])
        receipt=Path(run['output']);saved=(receipt.parent/'inputs/projects/app.json').read_bytes();capture=json.loads(saved)
        self.assertTrue(any(k.endswith('/app') and v.endswith('/physical-app') for k,v in capture['links'].items()))
        shutil.rmtree(self.root);shutil.rmtree(self.package)
        replay=self.cli('task',receipt,'--kind','replay','--directory',self.root.parent/'alias-replay',cwd=self.root.parent,timeout=600)
        self.assertTrue(replay['ok']);self.assertEqual(replay['programs'],run['programs'])
        self.assertEqual((Path(replay['output']).parent/'inputs/projects/app.json').read_bytes(),saved)

    def test_project_capture_is_indexed_and_tampering_rejects_before_replay(self):
        task=self.scaffold();task['checks']=[];task['requirements']=[]
        self.add(task,{'id':'effects','kind':'effects','target':'source','configuration':'debug','symbols':['app::main'],'allowed_effects':['io']},'app::main');self.save_task(task)
        result=self.task('run');receipt=Path(result['output']);index=json.loads((receipt.parent/'inputs/manifest.json').read_text())
        self.assertIn('inputs/projects/app.json',index['files']);capture=receipt.parent/'inputs/projects/app.json';capture.write_text('{}\n', newline="\n")
        rejected=self.cli('task',receipt,'--kind','replay','--directory',self.root/'rejected-replay',ok=False,timeout=120)
        self.assertEqual(rejected['code'],'E_TASK_INTEGRITY');self.assertFalse((self.root/'rejected-replay').exists())

    def test_source_deleted_project_replay_does_not_use_an_enclosing_project_graph(self):
        ancestor=self.root.parent;(ancestor/'nex.json').write_text(json.dumps({'schema':'nex.project/1','language':harness.CURRENT_LANGUAGE,'entry':'ancestor.nex'}), newline="\n")
        (ancestor/'ancestor.nex').write_text('module outer;fn main()->i64{return 77;}', newline="\n");self.cli('check',ancestor/'ancestor.nex',cwd=ancestor)
        task=self.scaffold();task['checks']=[];task['requirements']=[]
        self.add(task,{'id':'effects','kind':'effects','target':'source','configuration':'debug','symbols':['app::main'],'allowed_effects':['io']},'app::main');self.save_task(task)
        run=self.task('run','--directory',ancestor/'captured/run');receipt=Path(run['output']);before=harness.database_rows(ancestor/'.nex/graph.db')
        shutil.rmtree(self.root);shutil.rmtree(self.package)
        replay=self.cli('task',receipt,'--kind','replay','--directory',ancestor/'replayed',cwd=ancestor,timeout=180)
        self.assertTrue(replay['ok']);self.assertEqual(replay['programs'],run['programs']);self.assertEqual(harness.database_rows(ancestor/'.nex/graph.db'),before)
        self.assertTrue((Path(replay['output']).parent/'state/.nex/graph.db').is_file());self.assertFalse((receipt.parent/'.nex/graph.db').exists())

if __name__=='__main__':unittest.main()
