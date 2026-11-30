// Audit every trial receipt and reproduce the all-attempt, cache-inclusive totals.
import assert from 'node:assert/strict';
import {createHash} from 'node:crypto';
import {readFileSync, readdirSync, writeFileSync} from 'node:fs';
import {join, resolve} from 'node:path';

const [rawDirectory, publicResult] = process.argv.slice(2);
if (!rawDirectory || !publicResult) throw new Error('Usage: node summarize.mjs <run-dir> <results.json>');
const root = resolve(rawDirectory);
const read = (...parts) => readFileSync(join(root, ...parts), 'utf8');
const json = (...parts) => JSON.parse(read(...parts));
const digest = text => createHash('sha256').update(text).digest('hex');
const protocol = json('protocol.json');
const order = protocol.order;
const languages = order[0];
const controls = {};
const trials = [];
const sessions = new Set();
const expectedDirs = new Set();
const empty = () => ({sessions: 0, accepted: 0, usageKnown: true, input: 0, cachedInput: 0,
                      uncachedInput: 0, output: 0, gross: 0, attempts: []});
const totals = Object.fromEntries(languages.map(lang => [lang, empty()]));
for (const lang of languages) {
  const control = json('control-'+lang+'.json');
  assert.equal(digest(read('control-'+lang+'.json')), protocol.controls_sha256[lang]);
  for (const gate of ['visible','hidden','browser']) {
    assert.equal(control.starter.gates[gate].ok, false);
    assert.equal(control.corrected.gates[gate].ok, true);
  }
  controls[lang] = {starter: control.starter.gates.browser.results, corrected: control.corrected.gates.browser.results};
}
for (const [index, block] of order.entries()) {
  for (const lang of block) {
    let accepted = false;
    for (let attempt=1; !accepted && attempt<=protocol.max_attempts_per_cell; attempt++) {
      const dir = 'b'+(index+1)+'-'+lang+'-'+attempt;
      expectedDirs.add(dir);
      const row = json(dir,'result.json');
      assert.deepEqual([row.block,row.language,row.attempt], [index+1,lang,attempt]);
      const raw = read(dir,'events.jsonl');
      assert.equal(digest(raw), row.events_sha256);
      const patch = read(dir,'accepted-or-rejected.patch');
      assert.equal(digest(patch),row.patch_sha256);
      const prompt = read(dir,'prompt.txt');
      assert.equal(digest(prompt),row.prompt_sha256);
      if (attempt === 1) assert.equal(prompt, protocol.prompt);
      const events = raw.trim().split('\n').filter(Boolean).map(line=>JSON.parse(line));
      for (const event of events.filter(e=>e.type==='thread.started')) {
        assert.ok(event.thread_id && !sessions.has(event.thread_id));
        sessions.add(event.thread_id);
      }
      const completed = events.filter(e=>e.type==='turn.completed');
      const tally = totals[lang];
      tally.sessions++;
      if (!row.meter.complete_usage) {
        tally.usageKnown = false;
      } else {
        assert.equal(completed.length,1);
        const usage=completed[0].usage;
        assert.deepEqual(usage,row.meter.usage);
        for (const field of ['input_tokens','cached_input_tokens','output_tokens']) {
          assert.ok(Number.isSafeInteger(usage[field]) && usage[field]>=0,field);
        }
        assert.ok(usage.cached_input_tokens<=usage.input_tokens);
        tally.input+=usage.input_tokens;
        tally.cachedInput+=usage.cached_input_tokens;
        tally.uncachedInput+=usage.input_tokens-usage.cached_input_tokens;
        tally.output+=usage.output_tokens;
        const gross=usage.input_tokens+usage.output_tokens;
        tally.gross+=gross;
        tally.attempts.push(gross);
      }
      if (row.accepted) {
        assert.equal(row.exit,0);
        assert.equal(row.timeout,false);
        assert.equal(completed.length,1);
        assert.ok(patch.length>0 && row.acceptance.ok);
        const gates=row.acceptance.gates;
        assert.ok(gates.visible.ok && gates.hidden.ok && gates.browser.ok);
        assert.deepEqual(gates.browser.results,controls[lang].corrected);
        tally.accepted++;
        accepted=true;
      }
      trials.push({...row,patch});
    }
  }
}
assert.deepEqual(new Set(readdirSync(root).filter(n=>/^b\d+-/.test(n))),expectedDirs);
for (const total of Object.values(totals)) {
  total.grossPerAccepted=total.usageKnown && total.accepted ? total.gross/total.accepted : null;
  assert.equal(total.uncachedInput+total.cachedInput+total.output,total.gross);
}
const report = {protocol,controls,trials,totals};
writeFileSync(publicResult, JSON.stringify(report,null,2)+'\n');
console.log(JSON.stringify(totals,null,2));
