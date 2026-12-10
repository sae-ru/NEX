'use strict';

const {execFile, spawn} = require('node:child_process');
const {createHash, randomUUID} = require('node:crypto');
const fs = require('node:fs/promises');
const path = require('node:path');
const {createInterface} = require('node:readline');
const {promisify} = require('node:util');
const {compilerFor} = require('./build-command');
const {chooseProjectFolder} = require('./project-command');
const {programArguments} = require('./session');

const execute = promisify(execFile);
const projectKey = root => createHash('sha256').update(root).digest('hex');
const buildSchema = 'nex.vscode-build/1';

function projectStorage(storageUri, root) {
  if (storageUri?.scheme !== 'file') throw new Error('Open a workspace with local extension storage for NEX Run.');
  return path.join(storageUri.fsPath, projectKey(root));
}

async function saveBuild(storageUri, root, result) {
  const storage = projectStorage(storageUri, root);
  await fs.mkdir(storage, {recursive: true, mode: 0o700});
  const temporary = path.join(storage, 'build-' + randomUUID() + '.json');
  try {
    await fs.writeFile(temporary, JSON.stringify({schema: buildSchema, ...result}) + '\n', {flag: 'wx', mode: 0o600});
    await fs.rename(temporary, path.join(storage, 'last-build.json'));
  } finally {
    await fs.rm(temporary, {force: true});
  }
}

async function lastBuild(storageUri, root) {
  const filename = path.join(projectStorage(storageUri, root), 'last-build.json');
  try {
    const build = JSON.parse(await fs.readFile(filename, 'utf8'));
    if (build.schema !== buildSchema || typeof build.configuration !== 'string' || !Array.isArray(build.artifacts)) {
      throw new Error('The saved NEX build record is invalid. Run NEX: Build Project again.');
    }
    return build;
  } catch (error) {
    if (error.code === 'ENOENT') return undefined;
    throw error;
  }
}

function serverAddress(line) {
  const matches = /^NEX server (https?):\/\/127\.0\.0\.1:([1-9][0-9]{0,4})$/.exec(line);
  if (!matches || Number(matches[2]) > 65535) return undefined;
  return matches[1] + '://127.0.0.1:' + matches[2];
}

function launchServer(start, executable, args, cwd, output) {
  const child = start(executable, args,
    {cwd, windowsHide: true, shell: false, stdio: ['ignore', 'pipe', 'pipe']});
  let address;
  let stopping;
  const closed = new Promise(resolve => child.once('close', (code, signal) => resolve({code, signal})));
  child.stdout.setEncoding('utf8').on('data', data => output.append(data));
  child.stderr.setEncoding('utf8').on('data', data => output.append(data));
  const lines = createInterface({input: child.stdout, crlfDelay: Infinity});
  const ready = new Promise((resolve, reject) => {
    let settled = false;
    const timer = setTimeout(() => finish(new Error('The server did not report a listening address within 30 seconds.')), 30000);
    const error = failure => settled ? output.appendLine(failure.message) : finish(failure);
    const line = text => {
      address = serverAddress(text);
      if (address) finish();
    };
    function finish(failure) {
      if (settled) return;
      settled = true;
      clearTimeout(timer);
      lines.off('line', line);
      lines.close();
      child.stdout.resume();
      if (failure) reject(failure);
      else resolve(address);
    }
    child.on('error', error);
    lines.on('line', line);
    void closed.then(({code, signal}) => {
      child.off('error', error);
      if (!address) finish(new Error('The server exited before listening (' + (signal ?? code) + '). See NEX Run output.'));
    });
  });

  async function stop() {
    if (child.exitCode !== null || child.signalCode !== null) return closed;
    if (!stopping) {
      stopping = closed;
      child.kill('SIGTERM');
      const timer = setTimeout(() => child.kill('SIGKILL'), 5000);
      void closed.then(() => clearTimeout(timer));
    }
    return stopping;
  }
  return {ready, closed, stop};
}

async function chooseArtifact(vscode, artifacts, kind) {
  const choices = artifacts.filter(item => item.kind === kind);
  if (choices.length < 2) return choices[0];
  const selected = await vscode.window.showQuickPick(choices.map(item => ({label: item.label, description: item.file, item})),
    {placeHolder: 'Select the NEX ' + kind + ' component'});
  return selected?.item ?? null;
}

async function requireArtifact(file, directory = false) {
  if (typeof file !== 'string' || !path.isAbsolute(file) || /[\0\r\n]/.test(file)) throw new Error('Build the project again to select valid artifacts.');
  const item = await fs.stat(directory ? path.join(file, 'index.html') : file).catch(error => {
    if (error.code !== 'ENOENT') throw error;
  });
  if (!item?.isFile()) throw new Error('A previous NEX build artifact is missing. Run NEX: Build Project again.');
}

async function prepareRuntime(config, root, storageUri, sdk, signal) {
  const user = config.get('run.developmentUser', '');
  const args = programArguments(config.get('run.serverArgs', []));
  const reserved = ['--host', '--port', '--static'];
  if (user) reserved.push('--auth', '--database', '--files-root', '--files-write');
  if (args.some(arg => reserved.includes(arg))) throw new Error('Remove the launch options managed by NEX Run from nex.run.serverArgs.');
  if (user === '') return {args};
  if (typeof user !== 'string' || Buffer.byteLength(user) > 256 || !user.trim() || user.includes('\0')) {
    throw new Error('nex.run.developmentUser must be a nonempty name of at most 256 UTF-8 bytes.');
  }
  const storage = projectStorage(storageUri, root);
  await fs.mkdir(storage, {recursive: true, mode: 0o700});
  const temporary = await fs.mkdtemp(path.join(storage, 'session-'));
  const cleanup = () => fs.rm(temporary, {recursive: true, force: true});
  try {
    const auth = path.join(temporary, 'auth.json');
    let minted;
    try {
      const {stdout} = await sdk(compilerFor(config, root), ['token', '--user', user, '--auth', auth, '--json'],
        {cwd: root, encoding: 'utf8', maxBuffer: 65536, windowsHide: true, shell: false, signal});
      minted = JSON.parse(stdout);
    } catch (error) {
      let diagnostic;
      try {diagnostic = JSON.parse(error.stdout);} catch (_) {}
      throw new Error('Could not create the NEX development login' + (diagnostic?.message ? ': ' + diagnostic.message : '.'));
    }
    if (minted?.ok !== true || minted.user !== user || !/^nex_[a-f0-9]{64}$/.test(minted.token)) {
      throw new Error('The SDK did not issue a development login token.');
    }
    args.push('--auth', auth, '--database', path.join(storage, 'development.sqlite'));
    if (config.get('run.developmentFiles', false)) {
      const files = path.join(storage, 'files');
      await fs.mkdir(files, {recursive: true, mode: 0o700});
      args.push('--files-root', files, '--files-write', '1');
    }
    return {args, token: minted.token, cleanup};
  } catch (error) {
    await cleanup();
    throw error;
  }
}

function createRunProjectCommands(vscode, context, output, build, {start = spawn, sdk = execute} = {}) {
  const sessions = new Map();
  let disposed = false;

  async function project() {
    if (disposed || !vscode.workspace.isTrusted) throw new Error('Trust the workspace before running NEX.');
    const folder = await chooseProjectFolder(vscode);
    return folder && {folder, root: await fs.realpath(folder.uri.fsPath)};
  }

  function command(handler) {
    return async () => {
      try {
        const selected = await project();
        return selected ? await handler(selected) : false;
      } catch (error) {
        output.appendLine(error.message);
        output.show(true);
        void vscode.window.showErrorMessage('NEX Run: ' + error.message.split('\n')[0]);
        return false;
      }
    };
  }

  async function copyToken(session) {
    if (!session.url || !session.token) return false;
    await vscode.env.clipboard.writeText(session.token);
    void vscode.window.showInformationMessage('NEX development login token copied.');
    return true;
  }

  async function stop(session) {
    session.controller.abort();
    if (session.process) {
      await session.process.stop();
      await session.finished;
    }
  }

  const run = command(async ({folder, root}) => {
    const old = sessions.get(root);
    if (old) {
      if (!old.url) throw new Error('A NEX server launch is already in progress for this project.');
      await stop(old);
      if (sessions.has(root)) throw new Error('Another NEX server launch is in progress for this project.');
    }
    const session = {controller: new AbortController()};
    sessions.set(root, session);
    let runtime;
    try {
      const previous = await lastBuild(context.storageUri, root);
      const result = previous ?? await build(folder);
      if (!result || session.controller.signal.aborted) return false;
      const server = await chooseArtifact(vscode, result.artifacts, 'server');
      if (server === null) return false;
      if (!server) throw new Error('Use NEX: Build Project to build a server or Server and Web.');
      if (server.hostCompatible === false) throw new Error('Build the server for this host before running it.');
      const web = await chooseArtifact(vscode, result.artifacts, 'web');
      if (web === null) return false;
      await requireArtifact(server.file);
      if (web) await requireArtifact(web.file, true);
      const config = vscode.workspace.getConfiguration('nex', folder.uri);
      runtime = await prepareRuntime(config, root, context.storageUri, sdk, session.controller.signal);
      if (session.controller.signal.aborted) return false;
      if (disposed || !vscode.workspace.isTrusted) throw new Error('Workspace trust changed before the NEX launch.');
      const args = [...runtime.args, '--host', '127.0.0.1', '--port', '0'];
      if (web) args.push('--static', web.file);
      output.appendLine('Starting ' + server.label + ' (' + result.configuration + ')');
      output.show(true);
      session.token = runtime.token;
      session.process = launchServer(start, server.file, args, root, output);
      session.finished = session.process.closed.then(async ({code, signal}) => {
        if (sessions.get(root) === session) sessions.delete(root);
        session.token = undefined;
        await runtime.cleanup?.().catch(error => output.appendLine('NEX launch cleanup: ' + error.message));
        output.appendLine('NEX server stopped (' + (signal ?? code) + ').');
      });
      const address = await vscode.window.withProgress({location: vscode.ProgressLocation.Notification, title: 'Starting NEX server'},
        () => session.process.ready);
      if (session.controller.signal.aborted || sessions.get(root) !== session) return false;
      session.url = address + (web ? '/' : '/health');
      let browserOpened = false;
      try {browserOpened = await vscode.env.openExternal(vscode.Uri.parse(session.url));}
      catch (error) {output.appendLine('Could not open the browser: ' + error.message);}
      output.appendLine('Local URL: ' + session.url);
      const actions = session.token ? ['Copy Login Token'] : [];
      void vscode.window.showInformationMessage('NEX server running at ' + session.url, ...actions)
        .then(choice => {if (choice === 'Copy Login Token') return copyToken(session);});
      return {configuration: result.configuration, url: session.url, browserOpened};
    } catch (error) {
      const cancelled = session.controller.signal.aborted;
      if (session.process) await stop(session);
      if (cancelled) return false;
      throw error;
    } finally {
      if (!session.process) {
        if (sessions.get(root) === session) sessions.delete(root);
        await runtime?.cleanup?.();
      }
    }
  });

  const stopProject = command(async ({root}) => {
    const session = sessions.get(root);
    if (!session) return false;
    await stop(session);
    return true;
  });

  const copy = command(async ({root}) => {
    const session = sessions.get(root);
    if (!session?.url || !session.token) throw new Error('Start a project with a NEX development login first.');
    return copyToken(session);
  });

  return {run, stop: stopProject, copy, async dispose() {
    disposed = true;
    await Promise.all([...sessions.values()].map(stop));
  }};
}

module.exports = {createRunProjectCommands, saveBuild, serverAddress};
