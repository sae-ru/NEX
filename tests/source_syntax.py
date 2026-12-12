"""Source extensions, compatibility policy and differential execution."""
import json
import unittest

import support as h


class SourceSyntax(h.ToolchainCase):
    def agree(self, cwd=None, symbol=None):
        selection = ['--symbol', symbol] if symbol else []
        for target in ('native', 'web'):
            flags = ['--target', target] if target == 'web' else []
            report = self.cli('test', *selection, *flags, cwd=cwd, timeout=180)
            self.assertTrue(report['ok'] and report['tests'])
            self.assertTrue(all(case[target] for case in report['tests']))

    def test_batch_repairs_agree_on_both_targets(self):
        (self.root/'nex.json').write_text(json.dumps({'entry':'main.nex','strict_results':True}))
        self.source("""module repair;
struct Entry {amount:i64;}
fn update(item:Entry)->Entry{
  var current=item;
  current with {amout: item.amount+1};
  return current;
}
fn append(xs:list<i64>)->list<i64>{let updated=push(xs,42);return xs;}
fn attempt()->result<i64>{return err<i64>("bad","");}
fn require_success()->result<i64>{attempt();return ok(0);}
test fn exercise()->unit {
  assert(update(Entry(1)).amount==2);
  assert(append([0])==[0,42]);
  assert(!is_ok(require_success()));
}
""")
        before=self.file.read_bytes()
        preview=self.cli('fix','--all')
        self.assertEqual(before,self.file.read_bytes())
        applied=self.cli('fix','--all','--apply')
        self.assertEqual([e['diagnostic']['code'] for e in applied['edits']],
                         ['E_FIELD','E_UNUSED_VALUE','E_UNUSED_VALUE','E_UNUSED_RESULT'])
        self.assertEqual(preview['edits'],applied['edits'])
        self.assertEqual(preview['candidate_hash'],applied['source_hash'])
        self.assertEqual(self.cli('check','--strict')['revision'],applied['revision'])
        self.agree()

    def test_strict_init_warnings_and_graph(self):
        new = self.root / 'new'
        receipt = self.cli('init', new)
        self.assertTrue(json.loads((new / 'nex.json').read_text())['strict_results'])
        self.cli('check', cwd=new)
        wrong = ('module wrong; fn validate()->result<i64>{return err<i64>("AMOUNT","bad");}'
                 'fn main()->unit {validate(); push([1],2); let forgotten=validate();}')
        (new / receipt['entry']).write_text(wrong)
        self.assertEqual(self.cli('check', cwd=new, ok=False)['code'], 'E_UNUSED_RESULT')
        self.source('module old; fn main()->unit{}')
        original = self.cli('check')['revision']
        self.source(wrong)
        self.assertEqual(self.cli('check', '--strict', ok=False)['code'], 'E_UNUSED_RESULT')
        self.assertEqual(self.cli('history')['head'], original)
        issues = self.cli('check')['warnings']
        self.assertEqual([x['code'] for x in issues], ['E_UNUSED_RESULT', 'E_UNUSED_VALUE', 'E_UNUSED_RESULT'])
        for body in ['push([1],2);', 'set([1],0,2);', '1+2;', 'pure();']:
            self.source('module m;fn pure()->i64{return 2;}fn main()->unit{'+body+'}')
            self.assertEqual(self.cli('check', '--strict', ok=False)['code'], 'E_UNUSED_VALUE')
        self.source('module m;fn work()->result<i64>{ok(1)?;return ok(3);}'
                    'fn main()->unit{let r=work(); assert(is_ok(r)); discard: work(); discard: push([1],2);}')
        self.assertNotIn('warnings', self.cli('check', '--strict'))

    def test_result_reassignment_and_checked_patch(self):
        for body in ['var r=ok(1);r=ok(2);return r;',
                     'var r=ok(1);assert(is_ok(r));r=ok(2);return ok(3);',
                     'let r=ok(1);if true {let r=ok(2);return r;}return ok(0);']:
            self.source('module m;fn work()->result<i64>{' + body + '}')
            self.assertEqual(self.cli('check', '--strict', ok=False)['code'], 'E_UNUSED_RESULT')
        self.source('module m;fn work()->result<i64>{var r=ok(1);r=ok(unwrap(r)+1);return r;}')
        self.cli('check', '--strict')
        self.source('module m;fn work()->result<i64>{ok(1);return ok(2);}')
        self.cli('check')
        graph = self.cli('graph')
        path = self.root / 'bad-graph.json'
        path.write_text(json.dumps(graph))
        manifest = self.root / 'nex.json'
        manifest.write_text(json.dumps({'entry':'main.nex', 'language':'0.30', 'strict_results':True}))
        self.source('module m;fn work()->result<i64>{return ok(2);}')
        rev = self.cli('check')['revision']
        patch = self.root / 'invalid.json'
        patch.write_text(json.dumps({'expected_revision':rev, 'replacements':[
            {'name':'m::work', 'source':'fn work()->result<i64>{ok(1);return ok(2);}'}]}))
        for command in [('apply', '--patch', patch), ('import', path)]:
            self.assertEqual(self.cli(*command, ok=False)['code'], 'E_UNUSED_RESULT')
            self.assertEqual(self.cli('history')['head'], rev)
        manifest.write_text('{"entry":"main.nex","strict_results":"yes"}')
        self.assertEqual(self.cli('check', ok=False)['code'], 'E_MANIFEST')

    def test_named_fields_updates_for_and_generic_closures(self):
        (self.root / 'pair.nex').write_text('module pairs; pub struct Pair<T>{a:T;b:T;}')
        self.source("""module app;
import "./pair.nex" as pairs;
fn tick(n:cell<i64>)->i64 !{state} {
  cell_write(n,cell_read(n)+1); return cell_read(n);
}
fn initial(n:cell<i64>)->pairs::Pair<i64> !{state} {
  return pairs::Pair(b:tick(n),a:tick(n));
}
fn change<T>(p:pairs::Pair<T>,x:T)->pairs::Pair<T> { return p with {b:x}; }
fn make<T>(x:T,y:T)->pairs::Pair<T> { return pairs::Pair(b:y,a:x); }
fn early(n:cell<i64>)->result<pairs::Pair<i64>> !{state} {
  return ok(initial(n) with {b:err<i64>("stop","")?,a:tick(n)});
}
fn values(n:cell<i64>)->list<i64> !{state} {return [tick(n),tick(n)];}
fn first(xs:list<i64>)->i64 {for x in xs{return x;} return 0;}
test fn ordered()->unit !{state} {
  let n=cell_new(0);
  let p=initial(n);
  let q=p with {b:tick(n),a:tick(n)};
  assert(p==pairs::Pair(2,1) && q==pairs::Pair(4,3));
  assert(initial(n) with {a:tick(n)} == pairs::Pair(7,5));
  assert(!is_ok(early(n)) && cell_read(n)==9);
  let x=make("left","right");
  assert(change(x,"new")==pairs::Pair("left","new") && x.b=="right");
  var total=0;
  let nex_iter_values_1=42;
  for x in values(n) { total=total+x; }
  assert(total==21 && cell_read(n)==11 && nex_iter_values_1==42);
  var xs=[1,2,3];
  for item in xs {xs=push(xs,item);}
  assert(xs==[1,2,3,1,2,3] && first(xs)==1 && first([])==0);
  var scalars:list<str>=[];
  for ch in "A🌍" {scalars=push(scalars,ch);}
  assert(scalars==["A","🌍"]);
  for byte in utf8_bytes("A") {assert(byte==65);}
  for v in [2,3] {assert(v>0);}
  let nested:pairs::Pair<list<i64>>=pairs::Pair(b:[],a:[1]);
  assert((nested with {a:[]}).a==nested.b);
}
""")
        rev = self.cli('check', '--strict')['revision']
        self.agree()
        self.cli('fmt', 'main.nex', '--write')
        formatted = self.file.read_text()
        self.assertIn('for v in [2, 3]', formatted)
        self.assertIn('p with { b: x }', formatted)
        self.assertEqual(self.cli('check')['revision'], rev)
        self.assertTrue(self.cli('test', '--revision', rev, '--interpreter-only')['ok'])

    def test_editor_and_contextual_identifiers(self):
        text = (h.REPO / 'examples/source-syntax/main.nex').read_text(encoding='utf-8')
        self.source(text)
        report = self.cli('analyze', 'main.nex', '--details')
        self.assertEqual({s['name'] for s in report['symbols']},
                         {'Transfer', 'fee', 'net', 'total', 'main', 'totals'})
        tokens = {x['range']['begin']: x for x in report['identifiers']}
        for start in [text.index('cents: payment.'), text.index('cents: 500')]:
            self.assertEqual(tokens[start]['kind'], 'field')
            self.assertEqual(tokens[start]['definition']['range']['begin'], text.index('cents: i64'))
        read = tokens[text.index('payment).cents')]
        self.assertEqual(read['kind'], 'local')
        self.assertEqual(read['definition']['range']['begin'], text.index('payment in payments'))
        self.source("""module m;
struct Flag{enabled:bool;}
fn for(in:i64)->i64{return in;}
fn discard(n:i64)->i64{return n;}
test fn combined()->unit{
  let with=Flag(false);
  let on=match with with {enabled:true}.enabled {true=>for(1),false=>0};
  assert(on==discard(1));
}
""")
        self.cli('check', '--strict')
        self.assertTrue(self.cli('test', '--interpreter-only')['ok'])

    def test_rejections(self):
        for body, code in [
            ('let a=[];', 'E_INFER'), ('let a=assert(true);', 'E_TYPE'),
            ('var a=1; a=true;', 'E_TYPE'), ('let a=P(a:1);', 'E_FIELD'),
            ('let a=P(a:1,b:2,a:3);', 'E_DUPLICATE'),
            ('let a=P(a:1,b:true);', 'E_TYPE'), ('let a=P(a:1,2);', 'E_PARSE'),
            ('let a=P(1,2) with {c:1};', 'E_FIELD'),
            ('let a=P(1,2) with {b:1,b:2};', 'E_DUPLICATE'),
            ('let a=1 with {a:1};', 'E_TYPE'), ('let a=len(x:[1]);', 'E_CONSTRUCTOR'),
            ('for x in 3 {}', 'E_TYPE'), ('for x in [1] {x=2;}', 'E_MUTABILITY'),
            ('for x in [1] {} let y=x;', 'E_NAME'),
            ('for x in [1] {print(x);}', 'E_EFFECT'),
        ]:
            with self.subTest(body=body):
                self.source('module rejected;struct P{a:i64;b:i64;}fn main()->unit{'+body+'}')
                self.assertEqual(self.cli('check', ok=False)['code'], code)

    def test_comparison_values_without_reexecution(self):
        self.source('module m;struct R{items:list<str>;}'
                    'fn emit(x:str)->R !{io}{print(7);return R([x]);}'
                    'test fn fail()->unit !{io}{assert(emit("hidden")==emit("expected"));}')
        failure = self.cli('test', '--interpreter-only', ok=False)
        self.assertNotIn('values', failure['test_failure'])
        self.assertNotIn('hidden', json.dumps(failure))
        failure = self.cli('test', '--show-values', ok=False)
        self.assertEqual(failure['stdout'], '7\n7\n')
        preview = failure['test_failure']['values']
        self.assertEqual(preview['actual'], {'items': ['hidden']})
        self.assertEqual(preview['expected'], {'items': ['expected']})
        self.assertFalse(preview['truncated'])
        self.source('module m;test fn fail()->unit{assert("'+'世'*100+'"=="🌍");}')
        preview = self.cli('test', '--show-values', ok=False)['test_failure']['values']
        self.assertTrue(preview['truncated'])
        self.assertEqual(preview['expected'], '🌍')
        self.assertLessEqual(len(preview['actual'].encode()), 256)
        self.source('module m;test fn fail()->unit{assert(false && 10/0==0);}')
        self.assertFalse(self.cli('test', '--show-values', ok=False)['test_failure']['values']['actual'])

    def test_boundary_inputs_and_unsatisfied_postcondition(self):
        text = (h.REPO / 'examples/source-syntax/main.nex').read_text(encoding='utf-8')
        self.source(text)
        command = ('contract', '--kind', 'boundaries', '--symbol', 'transfers::fee')
        output = self.root / 'candidate'
        report = self.cli(*command, '--directory', output)
        self.assertEqual({int(row['cents']) for row in report['cases']}, {0, 1, 9999, 10000})
        self.assertEqual(self.file.read_text(), text)
        self.assertEqual(self.cli('history')['head'], report['origin_revision'])
        self.assertNotEqual(report['revision'], report['origin_revision'])
        self.assertEqual(self.cli('check', cwd=output)['revision'], report['revision'])
        self.agree(output, report['test_symbol'])
        self.assertEqual(self.cli(*command, '--directory', output, ok=False)['code'], 'E_EXISTS')
        self.source(text.replace('return cents / 100;', 'return cents + 1;'))
        broken = self.root / 'broken'
        self.cli(*command, '--directory', broken)
        failure = self.cli('test', '--symbol', report['test_symbol'], '--interpreter-only', cwd=broken, ok=False)
        self.assertEqual(failure['code'], 'E_ASSERT')

    def test_boundary_constraints(self):
        command = ('contract', '--kind', 'boundaries', '--symbol', 'm::f')
        self.source('module m; fn f(n:i64,flag:bool)->i64 requires(n>2 && n<10 && n!=6) '
                    'requires(!flag || n>4) ensures(r=>r==n) {return n;}')
        result = self.cli(*command)
        self.assertEqual({row['flag'] for row in result['cases']}, {True, False})
        self.assertTrue({3,5,7,9} <= {int(row['n']) for row in result['cases']})
        for row in result['cases']:
            self.assertTrue(2 < int(row['n']) < 10 and int(row['n']) != 6)
            self.assertTrue(not row['flag'] or int(row['n']) > 4)
        self.source('module m;fn f(x:i64)->i64 requires(x+1>x) ensures(y=>y==x){return x;}')
        xs = {int(row['x']) for row in self.cli(*command)['cases']}
        self.assertEqual((min(xs), max(xs)), (-(2**63), 2**63-2))
        self.source('module m;fn f(x:i64)->i64 requires(x==0 || 100/x>3) ensures(y=>y==x){return x;}')
        xs = {int(row['x']) for row in self.cli(*command)['cases']}
        self.assertTrue({0, 25} <= xs and all(0 <= x <= 25 for x in xs))
        for signature in ['(n:i64)->i64 requires(n<0 && n>0){return n;}',
                          '(n:i64)->i64 {return n;}', '(s:str)->i64 requires(len(s)>0){return 1;}',
                          '(n:i64)->i64 !{io} requires(n>0){print(n);return 1;}']:
            self.source('module m; fn f'+signature)
            self.assertEqual(self.cli(*command, ok=False)['code'], 'E_CONTRACT')


if __name__ == '__main__':
    unittest.main()
