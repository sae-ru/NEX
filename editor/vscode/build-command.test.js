'use strict';

const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const test = require('node:test');
const {createBuildProjectCommand} = require('./build-command');

function fixture(context) {
  const root = fs.realpathSync(fs.mkdtempSync(path.join(os.tmpdir(), 'nex-build project-')));
  context.after(() => fs.rmSync(root, {recursive: true, force: true}));
  const server = path.join(root, 'server app.nex');
  const client = path.join(root, 'client.nex');
  const binary = path.join(root, 'server executable');
  const dist = path.join(root, 'web dist');
  for (const file of [server, client, binary]) fs.writeFileSync(file, '');
  fs.mkdirSync(dist);
  fs.writeFileSync(path.join(root, 'nex.json'), '{"entry":"client.nex"}');
  const calls = [], logs = [], errors = [], prompts = [], progress = [];
  const compiler = path.join(root, 'SDK with spaces', 'nex');
  const settings = {'compilerPath': compiler, 'build.entries': {server: path.basename(server), web: path.basename(client)}};
  const folder = {uri: {scheme: 'file', fsPath: root}, name: 'example'};
  const vscode = {
    workspace: {isTrusted: true, workspaceFolders: [folder], textDocuments: [],
      getConfiguration() {return {get: (key, fallback) => settings[key] ?? fallback};}},
    ProgressLocation: {Notification: 15},
    window: {
      async showQuickPick(items, options) {
        prompts.push({items, options});
        return prompts.length === 1 ? 'release' : items[0];
      },
      async withProgress(_, task) {return task({report: event => progress.push(event.message)});},
      async showInformationMessage() {},
      async showErrorMessage(value) {errors.push(value);}
    }
  };
  const output = {appendLine: line => logs.push(line), show() {}};
  const response = value => ({stdout: JSON.stringify(value)});
  const run = async (command, args, options) => {
    calls.push({command, args, options});
    return args.includes('web') ? response({ok: true, schema: 'nex.web-build/1', profile: 'release', dist}) :
      response({ok: true, kind: 'http_server', executable: binary});
  };
  return {vscode, output, settings, root, compiler, server, client, binary, dist, calls, logs, errors, prompts, progress, response, run};
}

test('builds both declared source targets in release with literal arguments and reports the paths', async context => {
  const h = fixture(context);
  const result = await createBuildProjectCommand(h.vscode, h.output, h.run)();
  assert.equal(result.profile, 'release');
  assert.deepEqual(result.artifacts.map(artifact => artifact.file), [h.binary, h.dist]);
  assert.deepEqual(h.prompts[0].items, ['debug', 'release']);
  assert.equal(h.prompts[1].items[0].label, 'Server and Web');
  assert.deepEqual(h.calls.map(call => call.args), [
    ['build', h.server, '--target', 'server', '--profile', 'release', '--json'],
    ['build', h.client, '--target', 'web', '--profile', 'release', '--json']
  ]);
  assert.ok(h.calls.every(call => call.command === h.compiler && call.options.cwd === h.root && call.options.shell === false));
  assert.deepEqual(h.progress, ['Server', 'Web']);
  assert.ok(h.logs.includes('Server: ' + h.binary) && h.logs.includes('Web: ' + h.dist));
});

test('uses the architecture configuration and returns both component artifacts from one SDK build', async context => {
  const h = fixture(context);
  const manifest = path.join(h.root, 'nex.build.json');
  fs.writeFileSync(manifest, JSON.stringify({schema: 'nex.project-build/1', components: {service: {}, browser: {}},
    configurations: {dev: {profile: 'debug'}, shipping: {profile: 'release'}, measured: {profile: 'profile'}}}));
  h.vscode.window.showQuickPick = async choices => {
    assert.deepEqual(choices.map(item => item.label), ['dev', 'shipping']);
    return choices[1];
  };
  const run = async (_, args) => {
    assert.deepEqual(args, ['project', manifest, '--kind', 'build', '--configuration', 'shipping', '--json']);
    return h.response({ok: true, schema: 'nex.project-build-result/1', plan: {configuration: {profile: 'release'}}, artifacts: [
      {component: 'service', kind: 'server', artifact: h.binary}, {component: 'browser', kind: 'web', result: {dist: h.dist}}
    ]});
  };
  const result = await createBuildProjectCommand(h.vscode, h.output, run)();
  assert.equal(result.configuration, 'shipping');
  assert.deepEqual(result.artifacts.map(artifact => artifact.file), [h.binary, h.dist]);
});

test('cancels before the SDK runs and stops after the first compiler failure', async context => {
  const h = fixture(context);
  const run = async (_, args) => {
    h.calls.push(args);
    throw Object.assign(new Error('Process exited'), {stdout: JSON.stringify({schema: 'nex.diagnostic/1',
      code: 'E_TYPE', message: 'expected i64', file: 'server app.nex', line: 4, column: 5})});
  };
  const build = createBuildProjectCommand(h.vscode, h.output, run);
  const original = h.vscode.window.showQuickPick;
  h.vscode.window.showQuickPick = async () => undefined;
  assert.equal(await build(), false);
  assert.deepEqual(h.calls, []);
  h.vscode.window.showQuickPick = original;
  assert.equal(await build(), false);
  assert.equal(h.calls.length, 1);
  assert.ok(h.calls[0].includes('server'));
  assert.ok(h.errors[0].includes(h.server + ':4:5 E_TYPE: expected i64'));
});
