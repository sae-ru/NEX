"""Captured compiler inputs, rejected candidates and frame-bound watch errors."""
from sqlite_fixture import connection as sqlite_connection
import base64
import copy
import json
import os
from pathlib import Path
import shutil
import sqlite3
import subprocess
import sys
import unittest
import support as harness
import expressions as expression_harness

SOURCE='module frontend;\nfn value()->i64{return 42;}\nfn main()->unit!{io}{print(value());}\n'

class FrontendDiagnostics(harness.ToolchainCase):
    def test_project_diagnostics_bind_selected_language(self):
        schema=json.loads((harness.REPO/'llm/frontend-diagnostics.schema.json').read_text())
        allowed=schema['$defs']['frontend']['properties']['language']['enum']
        samples=[(b'module broken;fn main()->unit{return }','parse'),
                 (b'module broken;import "./dependency.nex" as dep;fn main()->unit{dep::missing();}','bind'),
                 (b'module broken;fn main()->unit{let x:i64=true;}','check'),
                 (b'module broken;\xff','parse')]
        (self.root/'dependency.nex').write_text('module dependency;pub fn known()->unit{}')
        for text,phase in samples:
            previous=None
            for explicit in (False,True):
                with self.subTest(explicit=explicit,phase=phase,text=text):
                    manifest={'schema':'nex.project/1','entry':'main.nex'}
                    if explicit:manifest['language']='0.30'
                    (self.root/'nex.json').write_text(json.dumps(manifest))
                    self.file.write_bytes(text)
                    context=self.cli('check',ok=False)['frontend']
                    self.assertEqual(context['language'],'0.30');self.assertEqual(context['phase'],phase)
                    self.assertIn(context['language'],allowed)
                    self.assertEqual(context['input_kind'],'project')
                    if previous:
                        self.assertEqual(previous['source_inputs_hash'],context['source_inputs_hash'])
                        self.assertEqual(previous['id'],context['id'])
                    previous=context
        database=self.root/'.nex/graph.db'
        if database.exists():
            with sqlite_connection(database) as db:
                self.assertEqual(db.execute('SELECT count(*) FROM revisions').fetchone()[0],0)

    def ready(self):
        (self.root/'nex.json').write_text(json.dumps({'schema':'nex.project/1','language':harness.CURRENT_LANGUAGE,'entry':'main.nex'}), newline="\n")
        self.source(SOURCE);return self.cli('check')['revision']

    def rows(self):
        with sqlite_connection(self.root/'.nex/graph.db') as db:
            names=[n for n, in db.execute("SELECT name FROM sqlite_schema WHERE type='table'")]
            return {n:sorted(db.execute('SELECT * FROM "'+n.replace('"','""')+'"').fetchall(),key=repr) for n in names}

    def frontend(self,error,phase,kind='project',complete=None):
        self.assertEqual(error['schema'],'nex.diagnostic/1');value=error['frontend']
        self.assertEqual(value['schema'],'nex.frontend-diagnostic/1');self.assertEqual(value['phase'],phase)
        self.assertEqual(value['input_kind'],kind);self.assertEqual(len(value['id']),64)
        self.assertEqual(len(value['source_inputs_hash']),64);self.assertEqual(value['language'],harness.CURRENT_LANGUAGE)
        if complete is not None:self.assertEqual(value['source_inputs_complete'],complete)
        self.assertNotIn('operation_id',value);self.assertNotIn('revision',value)
        return value

    def preview(self,context):
        preview=context['preview'];data=preview['data']
        raw=data.encode() if preview['encoding']=='utf-8' else base64.b64decode(data,validate=True)
        self.assertEqual(len(raw),preview['byte_end']-preview['byte_begin']);self.assertLessEqual(len(raw),4096)
        return raw

    def patch(self,revision,source,operation=False):
        value={'expected_revision':revision,'replacements':[{'name':'value','source':source}]}
        if operation:
            page=self.cli('operations','--symbol','value')
            node=next(n for n in page['nodes'] if n['kind']=='expression.integer')
            value['expected_source_hash']=page['source_hash'];value['replacements']=[{'operation_id':node['id'],'source':source}]
        path=self.root/'patch.json';path.write_text(json.dumps(value), newline="\n");return path

    def test_parse_error_captures_actual_file_and_partial_closure(self):
        self.ready();before=self.rows();text='module broken;\nfn main()->unit{return }'
        self.source(text);error=self.cli('check',ok=False);context=self.frontend(error,'parse',complete=False)
        self.assertEqual(context['input_files'],1);self.assertEqual(self.preview(context),text.encode())
        self.assertEqual(context['source']['key']['data'],'main.nex');self.assertEqual(self.rows(),before)

    def test_dependency_parse_error_captures_all_inputs_read_before_failure(self):
        self.ready();self.source('module app;import "./library.nex" as lib;fn main()->unit{}')
        library=self.root/'library.nex';library.write_text('module library;pub fn bad()->i64{return }', newline="\n")
        first=self.frontend(self.cli('check',ok=False),'parse',complete=False)
        self.assertEqual(first['input_files'],2);self.assertEqual(first['source']['key']['data'],'library.nex')
        self.assertEqual(self.preview(first),library.read_bytes())
        self.file.write_text('// changed context\n'+self.file.read_text(), newline="\n")
        second=self.frontend(self.cli('check',ok=False),'parse',complete=False)
        self.assertEqual(first['source']['hash'],second['source']['hash']);self.assertNotEqual(first['source_inputs_hash'],second['source_inputs_hash'])

    def test_binding_error_has_complete_source_closure_and_no_new_graph_rows(self):
        self.ready();before=self.rows();self.source('module app;import "./library.nex" as lib;fn main()->unit{lib::missing();}')
        (self.root/'library.nex').write_text('module library;pub fn value()->i64{return 42;}', newline="\n")
        context=self.frontend(self.cli('check',ok=False),'bind',complete=True)
        self.assertEqual(context['input_files'],2);self.assertIn(b'lib::missing()',self.preview(context));self.assertEqual(self.rows(),before)

    def test_checker_error_uses_uncommitted_candidate_instead_of_physical_source(self):
        revision=self.ready();before=self.rows();original=self.file.read_bytes()
        path=self.patch(revision,'fn value()->i64{return "bad";}');error=self.cli('apply','--patch',path,ok=False)
        first=self.frontend(error,'check',complete=True);self.assertIn(b'return "bad"',self.preview(first))
        self.assertEqual(self.file.read_bytes(),original);self.assertNotIn(b'"bad"',original)
        self.assertNotIn('revision',error);self.assertNotIn('operation_id',error);self.assertEqual(self.rows(),before)
        path=self.patch(revision,'fn value()->i64{return true;}')
        second=self.frontend(self.cli('apply','--patch',path,ok=False),'check',complete=True)
        self.assertNotEqual(first['source']['hash'],second['source']['hash']);self.assertNotEqual(first['id'],second['id'])
        self.assertEqual(self.rows(),before)

    def test_operation_type_error_refers_to_assembled_candidate(self):
        revision=self.ready();before=self.rows();path=self.patch(revision,'"bad"',True)
        context=self.frontend(self.cli('apply','--patch',path,ok=False),'check',complete=True)
        self.assertIn(b'"bad"',self.preview(context));self.assertEqual(context['source']['key']['data'],'main.nex')
        self.assertEqual(self.file.read_text(),SOURCE);self.assertEqual(self.rows(),before)

    def test_operation_parse_error_keeps_fragment_scope(self):
        revision=self.ready();before=self.rows();path=self.patch(revision,'1 +',True)
        context=self.frontend(self.cli('apply','--patch',path,ok=False),'parse','expression',True)
        self.assertEqual(self.preview(context),b'(\n1 +\n)');self.assertEqual(context['entry']['data'],'<operation-patch>')
        self.assertEqual(self.rows(),before)

    def test_declaration_parse_error_shows_actual_synthetic_unit(self):
        revision=self.ready();path=self.patch(revision,'fn value()->i64{return }')
        context=self.frontend(self.cli('apply','--patch',path,ok=False),'parse','unit',True)
        self.assertTrue(self.preview(context).startswith(b'module fragment;\n'));self.assertEqual(context['entry']['data'],'<patch>')

    def test_translated_patch_budget_error_retains_context_with_current_error_identity(self):
        revision=self.ready();before=self.rows();fragment='1+'*50010+'1';path=self.patch(revision,fragment,True)
        error=self.cli('apply','--patch',path,ok=False);self.assertEqual(error['code'],'E_PATCH_LIMIT')
        context=self.frontend(error,'parse','expression',True);self.assertEqual(context['source']['bytes'],len(fragment)+4)
        self.assertLessEqual(len(self.preview(context)),4096);self.assertEqual(self.rows(),before)

    def test_invalid_utf8_source_is_lossless_base64_and_json_safe(self):
        self.ready();before=self.rows()
        for invalid in [b'\xff',b'\xc0\x80',b'\xed\xa0\x80',b'\xf4\x90\x80\x80',b'\xe2\x82']:
            raw=b'module bad;\n'+invalid;self.file.write_bytes(raw)
            error=self.cli('check',ok=False);self.assertEqual(error['code'],'E_UTF8')
            context=self.frontend(error,'parse',complete=False)
            self.assertFalse(context['source']['utf8']);self.assertEqual(context['preview']['encoding'],'base64')
            self.assertEqual(self.preview(context),raw);self.assertEqual(error['line'],2);self.assertEqual(error['column'],1)
            self.assertEqual(self.rows(),before)

    def test_large_unicode_context_is_bounded_and_scalar_aligned(self):
        self.ready();text='module large;\n// '+('Я🧠'*2000)+'\nfn main()->i64{return "bad";}'
        self.source(text);context=self.frontend(self.cli('check',ok=False),'check',complete=True)
        preview=context['preview'];raw=self.preview(context);raw.decode('utf-8')
        self.assertEqual(raw,text.encode()[preview['byte_begin']:preview['byte_end']]);self.assertTrue(preview['truncated_before'])
        self.assertTrue(preview['focus_fully_visible']);self.assertEqual(context['source']['bytes'],len(text.encode()))

    def test_valid_utf8_source_with_unsupported_token_keeps_encoding_distinct(self):
        self.ready();text='module raw;fn main()->unit{let x:i64=1 é;}';self.source(text)
        error=self.cli('check',ok=False);self.assertEqual(error['code'],'E_LEX')
        context=self.frontend(error,'parse',complete=False)
        self.assertTrue(context['source']['utf8']);self.assertEqual(self.preview(context),text.encode())

    def test_incomplete_large_diagnostic_span_is_explicit(self):
        self.ready();name='missing_'+'a'*6000;self.source('module large;fn main()->unit{'+name+'();}')
        context=self.frontend(self.cli('check',ok=False),'check',complete=True)
        self.assertFalse(context['preview']['focus_fully_visible']);self.assertTrue(context['preview']['truncated_after'])
        self.assertGreater(context['location']['byte_end'],context['preview']['byte_end'])

    def test_missing_import_has_partial_context_of_the_importing_source(self):
        self.ready();text='module app;import "./missing.nex" as m;fn main()->unit{}';self.source(text)
        context=self.frontend(self.cli('check',ok=False),'load',complete=False)
        self.assertEqual(context['input_files'],1);self.assertEqual(self.preview(context),text.encode())

    def test_missing_entry_does_not_fabricate_source_or_range(self):
        self.ready();self.file.unlink();context=self.frontend(self.cli('check',ok=False),'load',complete=False)
        self.assertEqual(context['input_files'],0);self.assertIsNone(context['source']);self.assertIsNone(context['location']);self.assertIsNone(context['preview'])

    def test_identity_is_repeatable_portable_and_changes_with_exact_source(self):
        self.ready();text='module stable;fn main()->i64{return true;}';self.source(text)
        first=self.frontend(self.cli('check',ok=False),'check',complete=True)
        repeat=self.frontend(self.cli('check',ok=False),'check',complete=True);self.assertEqual(first['id'],repeat['id'])
        moved=self.root/'moved';moved.mkdir()
        for name in ['nex.json','main.nex']:shutil.copy2(self.root/name,moved/name)
        portable=self.frontend(self.cli('check',cwd=moved,ok=False),'check',complete=True)
        self.assertEqual(first['id'],portable['id']);self.assertEqual(first['source_inputs_hash'],portable['source_inputs_hash'])
        self.file.write_text('// exact bytes changed\n'+text, newline="\n")
        changed=self.frontend(self.cli('check',ok=False),'check',complete=True);self.assertNotEqual(first['id'],changed['id'])

    def test_frozen_import_error_never_rereads_physical_source(self):
        revision=self.ready();before=self.rows();self.file.unlink()
        bad='module frozen;fn main()->i64{return "bad";}'
        graph={'schema':'nex.graph/2','language':harness.CURRENT_LANGUAGE,'revision':'0'*64,'source':bad,
            'bundle':{'schema':'nex.sources/1','entry':'main.nex','files':{'main.nex':bad}}}
        path=self.root/'candidate.json';path.write_text(json.dumps(graph), newline="\n")
        context=self.frontend(self.cli('import',path,ok=False),'check',complete=True)
        self.assertEqual(self.preview(context),bad.encode());self.assertEqual(self.rows(),before);self.assertEqual(self.cli('history')['head'],revision)

    def test_unicode_source_key_and_preview_remain_exact(self):
        self.ready();name='математика🧠.nex';self.source('module app;import "./'+name+'" as m;fn main()->i64{return m::value();}')
        text='module library;pub fn value()->i64{return "bad";}';(self.root/name).write_text(text, newline="\n")
        context=self.frontend(self.cli('check',ok=False),'check',complete=True)
        self.assertEqual(context['source']['key']['encoding'],'utf-8');self.assertEqual(context['source']['key']['data'],name)
        self.assertEqual(self.preview(context),text.encode())

    def test_metadata_and_runtime_errors_keep_their_existing_distinctions(self):
        self.ready();manifest=self.root/'nex.json';value=json.loads(manifest.read_text());value['language']='0.14';manifest.write_text(json.dumps(value), newline="\n")
        error=self.cli('check',ok=False);self.assertEqual(error['code'],'E_LANGUAGE_VERSION');self.assertNotIn('frontend',error)
        value['language']=harness.CURRENT_LANGUAGE;manifest.write_text(json.dumps(value), newline="\n");self.source('module runtime;fn main()->unit{assert(false);}')
        error=self.cli('eval',ok=False);self.assertEqual(error['code'],'E_ASSERT');self.assertNotIn('frontend',error);self.assertNotIn('test_failure',error)
        self.assertEqual(len(error['operation_site']),64);self.assertIn('operation_id',error)

    def test_assert_failure_replays_imported_helper_without_repeating_effects(self):
        self.source('module app;import "./audit.nex" as a;fn main()->unit{}'
                    'test fn alpha()->unit{}test fn counts()->unit!{io}{a::check_count();}')
        helper = ('module audit;\nfn value(x:i64)->i64!{io}{print(x);return x;}\n'
                  'pub fn check_count()->unit!{io}{assert(value(13) == value(17));}\n')
        helper_path = self.root / "audit.nex"
        for newline in ("\n", "\r\n"):
            with self.subTest(newline=newline):
                helper_path.write_text(helper, encoding="utf-8", newline=newline)
                error = self.cli('test', 'main.nex', '--interpreter-only', ok=False)
                self.assertEqual((error['code'], error['message'], error['stdout']),
                                 ('E_ASSERT', 'assertion failed', '13\n17\n'))
                self.assertEqual((error['file'],error['line']),('audit.nex',3))
                info = error['test_failure']
                self.assertEqual(info['symbol'], 'app::counts')
                self.assertEqual(info['comparison'], {'operator':'==','type':'i64','left':'13','right':'17'})
                condition=info['condition']
                span = helper_path.read_bytes()[condition['byte_begin']:condition['byte_end']]
                self.assertEqual(span.decode('utf-8'), condition['preview'])
                self.assertEqual(condition['preview'], 'value(13) == value(17)')
                self.assertFalse(condition['truncated'])
                args=info['rerun_argv']
                self.assertEqual(args[0:3], ['nex','test','main.nex'])
                again=self.cli(*args[1:],machine=False,ok=False)
                self.assertEqual(json.loads(again.stdout),error)

    def test_repair_context_matches_live_and_archived_functions(self):
        self.source('module app;import "./rate.nex" as rate;fn main()->unit{}'
                    'test fn price()->unit{assert(rate::total()==42);}')
        rate = self.root / 'rate.nex'
        rate.write_text('module rate;fn base()->i64{return 41;}'
                        'pub fn total()->i64{return base();}', encoding='utf-8')
        revision = self.cli('check', 'main.nex')['revision']
        self.assertNotIn('repair_context', self.cli('test', 'main.nex', ok=False))
        args = ('--symbol', 'app::price', '--repair-context', '--interpreter-only')
        for archived in (False, True):
            with self.subTest(archived=archived):
                if archived:
                    rate.write_text('module rate;pub fn total()->i64{return 42;}', encoding='utf-8')
                    self.assertTrue(self.cli('test', 'main.nex', *args)['ok'])
                source = ('--revision', revision) if archived else ('main.nex',)
                failure = self.cli('test', *source, *args, ok=False)
                brief = failure['repair_context']
                self.assertEqual(failure['test_failure']['comparison']['left'], '41')
                self.assertEqual(brief['symbol'], 'rate::total')
                actual = self.cli('context', *source, '--kind', 'brief', '--symbol', brief['symbol'])
                self.assertEqual({k:v for k,v in brief.items() if k != 'inspect'},
                                 {k:actual[k] for k in brief if k != 'inspect'})
                driver = harness.REPO / 'tools/llm/repair_context.py'
                result = subprocess.run([sys.executable, '-B', driver, '--nex', harness.NEX,
                                         *source, '--symbol', 'app::price', '--interpreter-only'],
                                        cwd=self.root, capture_output=True, timeout=30)
                self.assertEqual(result.returncode, 1, result.stderr)
                self.assertEqual(json.loads(result.stdout)['repair_context'], brief)
                inspect, = brief['inspect']
                self.assertEqual(inspect, ['nex','context',*source,'--kind','brief','--symbol','rate::base','--json'])
                callee = self.cli(*inspect[1:-1])
                self.assertIn('return 41;', callee['source'])

    def test_repair_navigation_through_lowered_lambda(self):
        self.source('module app; import "./logic.nex" as logic; fn main()->unit{} '
                    'test fn delayed()->unit{assert(logic::apply()==7);}')
        (self.root/'logic.nex').write_text('module logic; fn settle(i:i64)->i64{return i+1;} '
            'pub fn apply()->i64{let rows:list<i64> = list(2,fn(i:i64)->i64{return settle(i);}); return rows[0];}',
            encoding='utf-8')
        revision = self.cli('check', 'main.nex')['revision']
        for entry in [('main.nex',), ('--revision', revision)]:
            error = self.cli('test', *entry, '--repair-context', '--interpreter-only', ok=False)
            brief = error['repair_context']
            self.assertEqual(brief['symbol'], 'logic::apply')
            self.assertFalse(brief['callees_truncated'])
            inspect, = brief['inspect']
            self.assertEqual(inspect, ['nex','context',*entry,'--kind','brief','--symbol','logic::settle','--json'])
            source = self.cli(*inspect[1:-1])
            self.assertTrue(source['editable'])
            self.assertIn('return i+1;', source['source'])

    def test_repair_context_falls_back_to_test_and_bounds_source(self):
        self.source('module app;fn main()->unit{}test fn check()->unit{' +
                    '// ' + '🙂' * 600 + '\nassert(false);}')
        failure = self.cli('test', '--repair-context', '--interpreter-only', ok=False)
        brief = failure['repair_context']
        self.assertEqual((brief['symbol'], brief['inspect']), ('app::check', []))
        self.assertTrue(brief['source_truncated'])
        self.assertLessEqual(len(brief['source'].encode()), 2048)
        broken = self.cli('test', '--repair-context', machine=False, ok=False)
        self.assertIn('--json', broken.stderr + broken.stdout)

    def test_assert_failure_limits_preview_and_preserves_short_circuit(self):
        self.source('module logic;fn main()->unit{}'
                    'fn wrong()->bool!{io}{print(7);return true;}'
                    'test fn check()->unit!{io}{assert(false && wrong());}')
        error=self.cli('test','--interpreter-only',ok=False)
        self.assertEqual(error['stdout'],'')
        self.assertNotIn('comparison',error['test_failure'])
        self.source('module logic;fn main()->unit{}test fn check()->unit{assert(false != false);}')
        self.assertEqual(self.cli('test','--interpreter-only',ok=False)['test_failure']['comparison'],
                         {'operator':'!=','type':'bool','left':False,'right':False})
        self.source('module logic;fn main()->unit{}test fn check()->unit{assert("'+
                    '🙂'*100+'" // KEEP_OUT\n == "secret");}')
        info=self.cli('test','--interpreter-only',ok=False)['test_failure']
        self.assertNotIn('comparison',info)
        self.assertTrue(info['condition']['truncated'])
        self.assertLessEqual(len(info['condition']['preview'].encode()),256)
        self.assertNotIn('🙂',info['condition']['preview'])
        self.assertNotIn('secret',str(info))
        self.assertNotIn('KEEP_OUT',str(info))

    def test_watch_static_errors_bind_expression_and_frame_without_mutation(self):
        case=expression_harness.Expressions();case.setUp()
        try:
            before=copy.deepcopy(case.frame)
            first=self.frontend(case.inspect('n + true',ok=False),'check','expression',True)
            self.assertEqual(self.preview(first),b'n + true');self.assertEqual(case.frame,before)
            repeat=self.frontend(case.inspect('n + true',ok=False),'check','expression',True)
            self.assertEqual(first['id'],repeat['id'])
            changed=copy.deepcopy(case.frame);next(v for v in changed['bindings'] if v['name']=='n')['value']='41'
            second=self.frontend(case.inspect('n + true',changed,ok=False),'check','expression',True)
            self.assertEqual(first['source_inputs_hash'],second['source_inputs_hash']);self.assertNotEqual(first['watch']['frame_hash'],second['watch']['frame_hash']);self.assertNotEqual(first['id'],second['id'])
            syntax=self.frontend(case.inspect('n +',ok=False),'parse','expression',True);self.assertIn('watch',syntax)
            invalid=copy.deepcopy(case.frame);invalid['build_key']='0'*64
            self.assertNotIn('frontend',case.inspect('n',invalid,ok=False))
        finally:case.tearDown()

    def test_non_utf8_source_key_is_rejected_without_json_abort(self):
        if sys.platform=='darwin':self.skipTest('macOS filesystem requires UTF-8 names')
        if os.name=='nt':
            self.ready();before=self.rows()
            result=subprocess.run([harness.NEX,'check',str(self.root/'bad\udcff.nex'),'--json'],cwd=self.root,capture_output=True,timeout=20)
            self.assertNotEqual(result.returncode,0);self.assertEqual(json.loads(result.stdout)['code'],'E_OPTION');self.assertEqual(self.rows(),before)
            return
        self.ready();before=self.rows();path=os.fsencode(self.root)+b'/bad\xff.nex'
        with open(path,'wb') as output:output.write(SOURCE.encode())
        result=subprocess.run([os.fsencode(harness.NEX),b'check',path,b'--json'],cwd=self.root,capture_output=True,timeout=20)
        self.assertNotEqual(result.returncode,0);error=json.loads(result.stdout.decode('utf-8'));self.assertEqual(error['code'],'E_IMPORT_PATH')
        context=self.frontend(error,'load',complete=False);self.assertEqual(context['entry']['encoding'],'base64');self.assertEqual(self.rows(),before)

    def test_discovery_and_model_pack_expose_frontend_contract(self):
        descriptor=self.cli('describe');pack=json.loads((harness.REPO/'llm/language-pack.json').read_text())
        self.assertIn('captured_source_inputs',descriptor['frontend_diagnostic_features'])
        self.assertEqual(descriptor['frontend_diagnostic_limits'],{'preview_bytes':4096,'label_bytes':1024})
        self.assertEqual(descriptor['frontend_diagnostic_schema'],pack['documents']['frontend_diagnostic_schema'])
        self.assertEqual(self.cli('guide','--kind','frontend')['text'],(harness.REPO/'docs/frontend-diagnostics.md').read_text())

if __name__=='__main__':unittest.main()
