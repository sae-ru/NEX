'use strict';

const assert = require('node:assert/strict');
const {EventEmitter} = require('node:events');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const {PassThrough} = require('node:stream');
const test = require('node:test');
const {createRunProjectCommands, saveBuild, serverAddress} = require('./run-command');

function fixture(t) {
  const root = fs.realpathSync(fs.mkdtempSync(path.join(os.tmpdir(), 'nex-local run-')));
  t.after(() => fs.rmSync(root, {recursive: true, force: true}));
  const assetDir = path.join(root, 'web assets');
  const binary = path.join(root, 'server executable');
  fs.mkdirSync(assetDir);
  fs.writeFileSync(path.join(assetDir, 'index.html'), '<!doctype html>');
  fs.writeFileSync(binary, '');
  const opened = [], errors = [], output = [], copied = [], launches = [];
  const folder = {name: 'Example', uri: {scheme: 'file', fsPath: root}};
  const result = {configuration: 'release', artifacts: [
    {label: 'Server', kind: 'server', file: binary, hostCompatible: true},
    {label: 'Web', kind: 'web', file: assetDir}
  ]};
  const context = {storageUri: {scheme: 'file', fsPath: path.join(root, 'Private data')}};
  const persist = () => saveBuild(context.storageUri, root, result);
  const values = {'run.serverArgs': ['--workers', '2'], 'run.developmentUser': 'demo', 'run.developmentFiles': true};
  const vscode = {
    workspace: {isTrusted: true, workspaceFolders: [folder], getConfiguration: () => ({get: (key, fallback) => values[key] ?? fallback})},
    env: {openExternal: async uri => {opened.push(uri); return true;},
      clipboard: {writeText: async value => copied.push(value)}},
    Uri: {parse: value => value}, ProgressLocation: {Notification: 15},
    window: {withProgress: async (_, task) => task(), showInformationMessage: async () => undefined,
      showErrorMessage: async error => errors.push(error)}
  };
  const channel = {append: line => output.push(line), appendLine: line => output.push(line), show() {}};
  const token = 'nex_' + 'd'.repeat(64);
  const sdk = async (_, args) => {
    const file = args[4];
    fs.writeFileSync(file, 'managed auth');
    return {stdout: JSON.stringify({ok: true, user: 'demo', token, auth: file})};
  };
  function childFor(exitEarly = false) {
    return (file, args, options) => {
      const child = new EventEmitter();
      Object.assign(child, {stdout: new PassThrough(), stderr: new PassThrough(), exitCode: null, signalCode: null,
        kill(signal) {
          child.signalCode = signal;
          child.emit('close', null, signal);
          return true;
        }});
      launches.push({file, args, options, child});
      setImmediate(() => {
        if (exitEarly) {
          child.stderr.write('Invalid runtime configuration\n');
          child.exitCode = 1;
          child.emit('close', 1, null);
        } else {
          child.stdout.write('NEX server http://127.');
          child.stdout.write('0.0.1:43210\r\n');
        }
      });
      return child;
    };
  }
  return {vscode, context, channel, copied, values, output, errors, opened, launches, binary, assetDir, token, sdk, childFor, persist};
}

test('uses one loopback address from the SDK server readiness line', () => {
  assert.equal(serverAddress('NEX server http://127.0.0.1:50321'), 'http://127.0.0.1:50321');
  assert.equal(serverAddress('NEX server https://127.0.0.1:65535'), 'https://127.0.0.1:65535');
  for (const line of ['NEX server http://0.0.0.0:80', 'NEX server http://127.0.0.1:65536',
    'NEX server http://127.0.0.1:80/elsewhere', 'NEX server http://127.0.0.1:0']) {
    assert.equal(serverAddress(line), undefined);
  }
});

test('runs the saved server with its web artifacts, copies its token on demand, and stops it', async t => {
  const h = fixture(t);
  await h.persist();
  const commands = createRunProjectCommands(h.vscode, h.context, h.channel,
    async () => assert.fail('A saved successful build should not be rebuilt'), {start: h.childFor(), sdk: h.sdk});
  t.after(commands.dispose);
  const result = await commands.run();
  assert.deepEqual(result, {configuration: 'release', url: 'http://127.0.0.1:43210/', browserOpened: true});
  const [launched] = h.launches;
  assert.equal(launched.file, h.binary);
  assert.equal(launched.options.shell, false);
  assert.deepEqual(launched.args.slice(-6), ['--host', '127.0.0.1', '--port', '0', '--static', h.assetDir]);
  const auth = launched.args[launched.args.indexOf('--auth') + 1];
  const database = launched.args[launched.args.indexOf('--database') + 1];
  assert.ok(fs.existsSync(auth));
  assert.deepEqual(h.opened, [result.url]);
  assert.ok(await commands.copy());
  assert.deepEqual(h.copied, [h.token]);
  assert.ok(!h.output.join('').includes(h.token));
  assert.ok(await commands.stop());
  assert.equal(launched.child.signalCode, 'SIGTERM');
  assert.ok(!fs.existsSync(auth));
  assert.ok(await commands.run());
  assert.equal(h.launches[1].args[h.launches[1].args.indexOf('--database') + 1], database);
  await commands.dispose();
});

test('keeps browser closed on startup failure or conflicting loopback options', async t => {
  const h = fixture(t);
  await h.persist();
  const commands = createRunProjectCommands(h.vscode, h.context, h.channel, async () => false,
    {start: h.childFor(true), sdk: h.sdk});
  t.after(commands.dispose);
  assert.equal(await commands.run(), false);
  assert.equal(h.launches.length, 1);
  assert.deepEqual(h.opened, []);
  assert.match(h.errors.at(-1), /exited before listening/);
  h.values['run.serverArgs'] = ['--host', '0.0.0.0'];
  assert.equal(await commands.run(), false);
  assert.equal(h.launches.length, 1);
  assert.match(h.errors.at(-1), /launch options managed by NEX Run/);
});
