"""Local flow, repair, branch and bounded context regression controls."""
import json
import unittest
import support as h


class Paths(h.ToolchainCase):
    def check(self, body, code=None, header='fn work(flag:bool)->result<i64>', prefix=''):
        self.source('module m;fn attempt()->result<i64>{return err<i64>("bad","");}' +
                    prefix + header + '{' + body + '}')
        report = self.cli('check', '--strict', ok=code is None)
        if code:
            self.assertEqual(report['code'], code, (body, report))
        return report

    def test_branch_assignments_and_exits(self):
        intro = 'var status=ok(0);assert(is_ok(status));'
        for body in [
            intro + 'if flag {status=attempt();} return ok(0);',
            'let r=attempt(); if flag {return r;} return ok(0);',
            'let r=attempt(); if flag {return ok(0);} return r;',
            'let r=attempt(); if false {return r;} return ok(0);',
            'let r=attempt(); assert(flag || is_ok(r)); return ok(0);',
            'let r=attempt(); let x=attempt()?; assert(x==1); return r;',
            'let r=attempt(); match flag {true=>{return r;},false=>{return ok(0);}}',
            intro + 'while flag {status=attempt();} return status;',
            intro + 'for x in [1,2] {status=ok(x);} return ok(1);',
            'let r=attempt(); if flag {let r=ok(1);return r;} return r;',
        ]:
            with self.subTest(body=body):
                self.check(body,'E_UNUSED_RESULT')
        for body in [
            intro+'if flag {status=attempt();} return status;',
            'let r=attempt(); if flag {return r;} else {assert(is_ok(r));} return ok(0);',
            'var r=attempt(); while flag {assert(is_ok(r)); r=attempt();} return r;',
            'let r=attempt(); return match flag {true=>r,false=>r};',
            'let r=attempt(); let f=fn()->result<i64>{return r;}; return f();',
            'let r=attempt(); return match true {true=>r,false=>ok(0)};',
            'let r=attempt(); return match 8 {8=>r,_=>ok(0)};',
            'if false {attempt();}return ok(0);',
            'let r=attempt(); discard: r; return ok(0);',
            'let r=attempt(); assert(false || is_ok(r)); return ok(0);',
        ]:
            with self.subTest(body=body):
                self.check(body)

    def test_exception_paths(self):
        self.check('let r=attempt(); try {if flag {throw(1);} return r;} catch(x:i64){return ok(x);}',
                   'E_UNUSED_RESULT')
        self.check('let r=attempt(); try {if flag {throw(1);} return r;} catch(x:i64){return r;}')
        self.check('let r=attempt(); try {return ok(0);} finally {assert(is_ok(r));}')
        self.check('let r=attempt(); try {throw(1);} catch(x:i64){return r;}')
        self.check('let r=attempt(); try {if flag {throw(1);} return ok(1);} finally {assert(is_ok(r));}',
                   header='fn work(flag:bool)->result<i64> !{throw}')
        self.check('try {throw(1);} catch(x:i64){let r=attempt();return ok(x);}', 'E_UNUSED_RESULT')
        self.check('let r=attempt(); try {return attempt();} finally {if flag {assert(is_ok(r));}}',
                   'E_UNUSED_RESULT')

    def test_dead_values_and_shadowing(self):
        for body in ['let updated=push(xs,42); return xs;',
                     'var a=0; a=2;return push(xs,a);',
                     'let x=42; if true {let x=3;return push(xs,x);} return xs;']:
            self.check(body, 'E_UNUSED_VALUE', header='fn work(xs:list<i64>)->list<i64>')
        self.check('let updated=push(xs,42); if flag {return updated;}return xs;',
                   header='fn work(xs:list<i64>,flag:bool)->list<i64>')
        self.check('let r=attempt(); if flag {discard: r;} else {return r;} return ok(1);')

    def test_checked_repair(self):
        (self.root/'nex.json').write_text(json.dumps({'entry':'main.nex','strict_results':True}))
        for src, expected in [
            ('fn append(xs:list<i64>)->list<i64>{let updated=push(xs,42);return xs;}',
             'return updated;'),
            ('fn append(xs:list<i64>)->list<i64>{var values=xs;push(values,42);return values;}',
             'values = push(values,42);'),
            ('fn append(xs:list<i64>)->list<i64>{var values=xs;set(values,0,42);return values;}',
             'values = set(values,0,42);'),
        ]:
            self.source('module m;'+src+'test fn ok_test()->unit{let xs=append([1]);assert(xs[len(xs)-1]==42);}')
            before=self.file.read_bytes()
            preview=self.cli('fix')
            self.assertTrue(preview['checked'])
            self.assertFalse(preview['applied'])
            self.assertEqual(self.file.read_bytes(),before)
            self.assertTrue(self.cli('fix','--apply')['applied'])
            self.assertIn(expected,self.file.read_text())
            self.assertTrue(self.cli('test','--interpreter-only')['ok'])
        self.source('module m;fn bad()->result<i64>{return err<i64>("bad","");}'
                    'fn f()->result<i64>{bad();return ok(0);}'
                    'test fn failed()->unit{assert(!is_ok(f()));}')
        self.cli('fix','--apply')
        self.assertIn('bad()?;',self.file.read_text())
        self.assertTrue(self.cli('test','--interpreter-only')['ok'])
        self.source('module m;fn f()->unit{err<i64>("lost","");}')
        before=self.file.read_bytes()
        self.assertEqual(self.cli('fix','--apply',ok=False)['code'],'E_FIX_UNAVAILABLE')
        self.assertEqual(before,self.file.read_bytes())

    def test_struct_updates_and_labels(self):
        for src, expected in [
            ('return Item(valu:42);', 'value:42'),
            ('return item with {valu:42};', 'value:42'),
            ('var current=item;current with {value:42};return current;', 'current = current with'),
            ('let newer=item with {value:42};return item;', 'return newer;'),
        ]:
            self.source('module m;struct Item{value:i64;}fn change(item:Item)->Item{'+src+'}'
                        'test fn changes()->unit{assert(change(Item(1)).value==42);}')
            self.cli('fix','--apply')
            self.assertIn(expected,self.file.read_text())
            self.assertTrue(self.cli('test','--interpreter-only')['ok'])

    def test_batch_recheck(self):
        self.source('module m;fn f()->list<i64>{var xs=[1];push(xs,2);set(xs,0,0);return xs;}'
                    'test fn correct()->unit{assert(f()==[0,2]);}')
        before=self.file.read_bytes()
        self.assertEqual(len(self.cli('fix','--all')['edits']),2)
        self.assertEqual(before,self.file.read_bytes())
        self.cli('fix','--all','--apply')
        self.assertTrue(self.cli('test','--interpreter-only')['ok'])
        self.source('module m;fn f()->unit{var xs=[1];push(xs,2);discard: xs;err<i64>("lost","");}')
        before=self.file.read_bytes()
        error=self.cli('fix','--all','--apply',ok=False)
        self.assertIn(error['code'],['E_FIX_UNAVAILABLE','E_FIX_REJECTED'])
        self.assertEqual(self.file.read_bytes(),before)

    def test_fix_file_and_limit(self):
        self.source('module m;import "./sub/main.nex" as dep;fn f()->i64{return dep::value();}')
        helper=self.root/'sub'/'main.nex'
        helper.parent.mkdir()
        helper.write_text('module other;pub fn value()->i64{let total=7;return totl;}')
        before=(self.file.read_bytes(),helper.read_bytes())
        self.assertEqual(self.cli('fix','--all','--apply',ok=False)['code'],'E_FIX_FILE')
        self.assertEqual((self.file.read_bytes(),helper.read_bytes()),before)
        for count in (16,17):
            self.source('module m;fn f()->list<i64>{var xs=[1];'+'push(xs,2);'*count+'return xs;}')
            before=self.file.read_bytes()
            if count==16:
                result=self.cli('fix','--all')
                self.assertEqual(len(result['edits']),count)
                self.assertEqual(len({e['source_hash'] for e in result['edits']}),count)
            else:
                self.assertEqual(self.cli('fix','--all','--apply',ok=False)['code'],'E_FIX_REJECTED')
            self.assertEqual(self.file.read_bytes(),before)

    def test_brief_context(self):
        self.source('module m;fn lower(n:i64)->bool{return n>=0;}fn add(n:i64)->i64{return n+1;}'
                    'pub fn step(n:i64)->i64 requires(lower(n)) ensures(r=>r>n){return add(n);}'
                    'test fn check_it()->unit{assert(step(1)==3);}')
        rev=self.cli('check')['revision']
        for selector in [('main.nex',), ('--revision',rev)]:
            info=self.cli('context',*selector,'--kind','brief','--symbol','m::step')
            self.assertEqual(len(info['callees']),2)
            self.assertIn('m::lower(',str(info['callees']))
            self.assertIn('m::add(',str(info['callees']))
            self.assertNotIn('nex_source_contract_',str(info))
            self.assertIn('m::check_it',info['direct_tests'])
        full=self.cli('context','--symbol','m::step')
        self.assertNotIn('nex_source_contract_',str(full))
        self.assertEqual({c['name'] for c in full['callees']},{'m::lower','m::add'})
        self.assertEqual(self.cli('context','--symbol','m::lower')['callers'],['m::step'])
        err=self.cli('test','--repair-context','--interpreter-only',ok=False)
        self.assertNotIn('nex_source_contract_',str(err['repair_context']))
        self.assertIn('m::add',str(err['repair_context']))

    def test_body_and_contract_witnesses(self):
        for name,body,point in [
            ('mid','if x==5000 {return 0;}return x;',5000),
            ('expression','if x*2==746 {return 5;} return x;',373),
            ('nested','if x>10 {if x==37 {return 3;}}return x;',37),
            ('arms','return match x {71=>2,_=>x};',71),
            ('guarded','return match x {n if n==81=>2,_=>x};',81),
            ('statement','match x {97=>{return 2;},_=>{return x;}}',97),
        ]:
            self.source('module m;fn f(x:i64)->i64 requires(x>=0 && x<=10000) ensures(y=>y==x){'+body+'}')
            target=self.root/name
            r=self.cli('contract','--kind','boundaries','--symbol','m::f','--directory',target)
            xs={int(t['x']) for t in r['cases']}
            self.assertIn(point,xs)
            self.assertTrue(all(0<=n<=10000 for n in xs))
            self.assertTrue(any(int(w['input']['x'])==point for w in r['counterexamples']))
            self.assertFalse(r['proof_performed'] or r['executed'])
            self.assertEqual(self.cli('test','--symbol',r['test_symbol'],'--interpreter-only',
                                      cwd=target,ok=False)['code'],'E_ASSERT')
        self.source('module m;fn f(n:i64)->i64 requires(n>=0 && n<=10000) {if n==1234{return 0;}return n;}')
        info=self.cli('contract','--kind','boundaries','--symbol','m::f')
        self.assertIn('1234',[t['n'] for t in info['cases']])
        self.assertEqual(info['counterexamples'],[])
        self.source('module m;fn f(n:i64)->i64 requires(n>=0 && n<=10000) ensures(r=>r!=3881){return n;}')
        info=self.cli('contract','--kind','boundaries','--symbol','m::f')
        self.assertTrue(any(row['n']=='3881' for row in info['cases']))
        self.source('module m;fn f(n:i64)->i64 requires(n>=0 && n<10){var x=0;while x<n{x=x+1;}return x;}')
        result=self.cli('contract','--kind','boundaries','--symbol','m::f')
        self.assertTrue(result['cases'])
        self.assertEqual(result['body_analysis']['status'],'partial')


if __name__=='__main__':
    unittest.main()
