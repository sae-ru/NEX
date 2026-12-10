'use strict';

const {execFile} = require('node:child_process');
const fs = require('node:fs/promises');
const path = require('node:path');
const {promisify} = require('node:util');
const {chooseProjectFolder, identifier, readArchitecture} = require('./project-command');

const execute = promisify(execFile);
const targets = {native: 'Native', server: 'Server', web: 'Web'};
const profiles = ['debug', 'release'];

function inside(root, file) {
  const relative = path.relative(root, file);
  return relative !== '..' && !relative.startsWith('..' + path.sep) && !path.isAbsolute(relative);
}

async function sourceTargets(root, entries) {
  if (!entries || typeof entries !== 'object' || Array.isArray(entries)) throw new Error('Set nex.build.entries to an object.');
  const configured = Object.entries(entries);
  if (!configured.length) {
    const manifest = await fs.stat(path.join(root, 'nex.json')).catch(error => {
      if (error.code !== 'ENOENT') throw error;
    });
    if (!manifest?.isFile()) throw new Error('Open a NEX project containing nex.json.');
    return Object.entries(targets).map(([target, label]) => ({label, args: ['build', '--target', target], target}));
  }
  const physicalRoot = await fs.realpath(root);
  return Promise.all(configured.map(async ([target, entry]) => {
    if (!Object.hasOwn(targets, target) || typeof entry !== 'string' || path.extname(entry) !== '.nex' || path.isAbsolute(entry)) {
      throw new Error('Set nex.build.entries to project-relative .nex files for native, server or web.');
    }
    const source = path.resolve(root, entry);
    if (!inside(root, source) || !inside(physicalRoot, await fs.realpath(source)) || !(await fs.stat(source)).isFile()) {
      throw new Error('A NEX build entry must be a source file inside this project.');
    }
    return {label: targets[target], description: entry, args: ['build', source, '--target', target], target};
  }));
}

async function selectBuild(vscode, root, config) {
  const manifest = path.join(root, 'nex.build.json');
  let architecture;
  try {architecture = await readArchitecture(manifest);}
  catch (error) {if (error.code !== 'ENOENT') throw error;}

  if (architecture) {
    const configurations = Object.entries(architecture.configurations).filter(([name, value]) =>
      identifier(name) && value && profiles.includes(value.profile ?? 'debug')).map(([name, value]) => (
      {label: name, profile: value.profile ?? 'debug', description: [value.profile ?? 'debug', value.target].filter(Boolean).join(' · ')}));
    if (!configurations.length) throw new Error('Declare a debug or release configuration in nex.build.json.');
    configurations.sort((a, b) => profiles.indexOf(a.profile) - profiles.indexOf(b.profile));
    const selected = await vscode.window.showQuickPick(configurations, {placeHolder: 'Select the NEX build configuration'});
    return selected && {label: selected.label, profile: selected.profile,
      jobs: [{label: 'Project', target: 'project', args: ['project', manifest, '--kind', 'build', '--configuration', selected.label]}]};
  }

  const entries = config.get('build.entries', {});
  const choices = await sourceTargets(root, entries);
  const profile = await vscode.window.showQuickPick(profiles, {placeHolder: 'Select the NEX build profile'});
  if (!profile) return;
  let jobs = choices;
  if (choices.length > 1) {
    const individual = choices.map(choice => ({label: choice.label, description: choice.description, jobs: [choice]}));
    const all = {label: choices.map(choice => choice.label).join(' and '), jobs: choices};
    const selected = await vscode.window.showQuickPick(Object.keys(entries).length ? [all, ...individual] : individual,
      {placeHolder: 'Select what to build'});
    if (!selected) return;
    jobs = selected.jobs;
  }
  return {label: profile, profile, jobs: jobs.map(job => ({...job, args: [...job.args, '--profile', profile]}))};
}

function reportArtifacts(result, job, profile) {
  if (result?.ok !== true) throw new Error('The SDK did not report a successful build.');
  if (job.target === 'project') {
    if (result.schema !== 'nex.project-build-result/1' || result.plan?.configuration?.profile !== profile || !Array.isArray(result.artifacts)) {
      throw new Error('The SDK returned an unexpected project build report.');
    }
    return result.artifacts.map(row => ({label: row.component, kind: row.kind,
      file: row.kind === 'web' ? row.result?.dist : row.artifact, hostCompatible: row.host_compatible !== false}));
  }
  if (job.target === 'web') {
    if (result.schema !== 'nex.web-build/1' || result.profile !== profile) throw new Error('The SDK returned an unexpected web build report.');
    return [{label: job.label, kind: 'web', file: result.dist}];
  }
  if (result.kind !== (job.target === 'server' ? 'http_server' : 'executable')) throw new Error('The SDK returned an unexpected native build report.');
  return [{label: job.label, kind: job.target, file: result.executable, hostCompatible: result.host_compatible !== false}];
}

function buildFailure(error, root, output) {
  if (error.stderr) output.appendLine(error.stderr.trimEnd());
  let diagnostic;
  try {diagnostic = JSON.parse(error.stdout);} catch (_) {
    if (error.stdout) output.appendLine(error.stdout.trimEnd());
  }
  if (diagnostic?.schema === 'nex.diagnostic/1') {
    const location = diagnostic.file ? path.resolve(root, diagnostic.file) + ':' + diagnostic.line + ':' + diagnostic.column + ' ' : '';
    return location + diagnostic.code + ': ' + diagnostic.message;
  }
  return error.message.split('\n')[0];
}

function compilerFor(config, root) {
  const tool = config.get('compilerPath', 'nex');
  if (typeof tool !== 'string' || !tool || tool.includes('\0')) throw new Error('Set nex.compilerPath to the NEX executable.');
  return !path.isAbsolute(tool) && /[/\\]/.test(tool) ? path.resolve(root, tool) : tool;
}

function createBuildProjectCommand(vscode, output, run = execute, onBuilt = async () => {}) {
  const active = new Set();
  return async chosenFolder => {
    try {
      if (!vscode.workspace.isTrusted) throw new Error('Trust the workspace before building NEX.');
      const folder = chosenFolder ?? await chooseProjectFolder(vscode);
      if (!folder) return false;
      const root = folder.uri.fsPath;
      const physicalRoot = await fs.realpath(root);
      if (active.has(physicalRoot)) throw new Error('A NEX build is already running for this project.');
      active.add(physicalRoot);
      try {
        const config = vscode.workspace.getConfiguration('nex', folder.uri);
        const compiler = compilerFor(config, root);
        const selected = await selectBuild(vscode, root, config);
        if (!selected) return false;
        const ensureReady = () => {
          if (!vscode.workspace.isTrusted) throw new Error('Workspace trust changed before the NEX build.');
          if ((vscode.workspace.textDocuments || []).some(doc => doc.isDirty && doc.uri.scheme === 'file' &&
              (inside(root, doc.uri.fsPath) || inside(physicalRoot, doc.uri.fsPath)))) {
            throw new Error('Save the project files before building NEX.');
          }
        };

        ensureReady();
        output.show(true);
        const artifacts = await vscode.window.withProgress({location: vscode.ProgressLocation.Notification,
          title: 'NEX Build (' + selected.label + ')'}, async progress => {
          const outputs = [];
          for (const job of selected.jobs) {
            ensureReady();
            progress.report({message: job.label});
            output.appendLine('Building ' + job.label + ' (' + selected.label + ')');
            const args = [...job.args, '--json'];
            let response;
            try {
              response = await run(compiler, args, {cwd: root, encoding: 'utf8', maxBuffer: 16 * 1024 * 1024, windowsHide: true, shell: false});
            } catch (error) {throw new Error(buildFailure(error, root, output));}
            if (response.stderr) output.appendLine(response.stderr.trimEnd());
            const result = JSON.parse(response.stdout);
            for (const artifact of reportArtifacts(result, job, selected.profile)) {
              if (typeof artifact.file !== 'string' || !path.isAbsolute(artifact.file) || /[\0\r\n]/.test(artifact.file)) {
                throw new Error('The SDK returned an invalid build artifact path.');
              }
              const info = await fs.stat(artifact.file);
              if (artifact.kind === 'web' ? !info.isDirectory() : !info.isFile()) throw new Error('The SDK build artifact was not found.');
              output.appendLine(artifact.label + ': ' + artifact.file);
              outputs.push(artifact);
            }
          }
          return outputs;
        });

        const result = {configuration: selected.label, profile: selected.profile, artifacts};
        await onBuilt(physicalRoot, result);
        void vscode.window.showInformationMessage('NEX ' + selected.label + ' build completed.', 'Show Output')
          .then(choice => {if (choice === 'Show Output') output.show();});
        return result;
      } finally {
        active.delete(physicalRoot);
      }
    } catch (error) {
      output.appendLine(error.message);
      output.show(true);
      void vscode.window.showErrorMessage('NEX Build: ' + error.message.split('\n')[0]);
      return false;
    }
  };
}

module.exports = {compilerFor, createBuildProjectCommand};
