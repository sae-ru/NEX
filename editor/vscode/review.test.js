'use strict';

const {strict: assert} = require('node:assert');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const test = require('node:test');
const {findProject, parseGitHistory, projectSource, readNotes, selectedFunction, updateNotes} = require('./review-project');

function fixture(context) {
  const root = fs.realpathSync(fs.mkdtempSync(path.join(os.tmpdir(), 'nex-review-test-')));
  context.after(() => fs.rmSync(root, {recursive: true, force: true}));
  return root;
}

function note(id, text) {
  return {id: '12345678-1234-1234-1234-' + String(id).padStart(12, '0'), file: 'src/main.nex',
    symbol: 'app::main', namespace: 'a'.repeat(32), node: 'b'.repeat(32), revision: 'c'.repeat(64),
    gitBase: null, created: '2026-12-10T12:00:00.000Z', text};
}

test('project annotations survive separate edits and never replace invalid or out-of-project data', context => {
  const root = fixture(context);
  const project = path.join(root, 'examples', 'Новый проект');
  const source = path.join(project, 'src', 'main.nex');
  fs.mkdirSync(path.dirname(source), {recursive: true});
  fs.writeFileSync(path.join(project, 'nex.json'), '{}');
  const original = 'module app;\n// inline docs 🙂\nfn main() -> i64 { return 1; }\n';
  fs.writeFileSync(source, original);
  assert.deepEqual(findProject(root, source), {root: project, file: source});
  assert.equal(projectSource(project, 'src/main.nex'), source);
  assert.throws(() => projectSource(project, '../main.nex'), /project-relative/);

  const entry = note(1, 'Explain the Unicode limit.');
  assert.deepEqual(readNotes(project, 'comment'), []);
  updateNotes(project, 'comment', entries => [...entries, entry]);
  updateNotes(project, 'bookmark', entries => [...entries, note(2, 'Start here')]);
  assert.deepEqual(readNotes(project, 'comment'), [entry]);
  assert.deepEqual(readNotes(project, 'bookmark').map(item => item.text), ['Start here']);

  assert.throws(() => updateNotes(project, 'comment', () => [note(3, '')]), /Invalid NEX/);
  assert.deepEqual(readNotes(project, 'comment'), [entry]);
  fs.mkdirSync(path.join(project, 'comments.json.nex-lock'));
  assert.throws(() => updateNotes(project, 'comment', () => []), /another window/);
  assert.deepEqual(readNotes(project, 'comment'), [entry]);
  assert.equal(fs.readFileSync(source, 'utf8'), original);
});

test('selects a function by its checked UTF-8 interval with Unicode before it', context => {
  const root = fixture(context);
  const file = path.join(root, 'main.nex');
  const line = 'fn main() -> i64 { return 0; }';
  const prefix = 'module app;\n// Название 🙂\n';
  const source = prefix + line;
  const range = {begin: Buffer.byteLength(prefix), end: Buffer.byteLength(source)};
  const main = {kind: 'function', file: 'main.nex', symbol: 'app::main', range};
  const index = {schema: 'nex.analysis/1', ok: true, files: [{key: 'main.nex', path: file, text: source}], symbols: [main]};
  assert.equal(selectedFunction({file}, index, source, source.indexOf('return')), main);
  assert.throws(() => selectedFunction({file}, index, source, prefix.indexOf('🙂')), /named NEX function/);
  assert.throws(() => selectedFunction({file}, index, '\n' + source, source.indexOf('return')), /differs/);
});

test('Git patches keep their own commit metadata and exclude subsequent entries', () => {
  const first = 'a'.repeat(40), second = 'b'.repeat(64);
  const output = '\0' + first + '\0time1\0Alice\0First\0Review body\n\0\n\n@@ first\n-old\n+new\n\n' +
    '\0' + second + '\0time2\0Boris\0Second\0\0\n\n@@ second\n+old\n';
  assert.deepEqual(parseGitHistory(output), [
    {commit: first, date: 'time1', author: 'Alice', subject: 'First', body: 'Review body', patch: '@@ first\n-old\n+new'},
    {commit: second, date: 'time2', author: 'Boris', subject: 'Second', body: '', patch: '@@ second\n+old'}
  ]);
});

test('history slider takes the user from the newest patch to the original commit', () => {
  const vm = require('node:vm');
  const events = new Map();
  const elements = new Map();
  function node() {
    return {children: [], textContent: '', append(...children) {this.children.push(...children);},
      replaceChildren(...children) {this.children = children;}};
  }
  const window = {addEventListener: (event, listener) => events.set(event, listener)};
  const document = {createElement: node, createDocumentFragment: node,
    getElementById(id) {
      if (!elements.has(id)) elements.set(id, node());
      return elements.get(id);
    }};
  let request;
  vm.runInNewContext(fs.readFileSync(path.join(__dirname, 'media', 'review-history.js'), 'utf8'),
    {window, document, acquireVsCodeApi: () => ({postMessage: value => {request = value.type;}})});
  assert.equal(request, 'ready');
  events.get('message')({data: {symbol: 'app::main', git: {entries: [
    {commit: 'second', date: 'now', author: 'Author', subject: 'Second', body: '', patch: '- old\n+ new'},
    {commit: 'first', date: 'then', author: 'Author', subject: 'Initial', body: '', patch: '+ old'}
  ]}, graph: {entries: []}, comments: [{gitBase: 'first', text: 'Original decision'}], bookmarks: []}});
  const slider = elements.get('revisions');
  assert.equal(slider.value, '1');
  assert.equal(elements.get('hash').textContent, 'second');
  slider.value = '0';
  slider.oninput();
  assert.equal(elements.get('hash').textContent, 'first');
  assert.equal(elements.get('linked-notes').children[0].textContent, 'Original decision');
});
