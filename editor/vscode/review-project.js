'use strict';

const {execFile} = require('node:child_process');
const {randomUUID} = require('node:crypto');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const {promisify, TextDecoder} = require('node:util');

const execute = promisify(execFile);
const utf8 = new TextDecoder('utf-8', {fatal: true});
const files = {comment: 'comments.json', bookmark: 'bookmarks.json'};
const noteSchema = 'nex.review-annotations/1';
const maxNotes = 500;
const maxNoteBytes = 1024 * 1024;
const objectId = /^(?:[a-f0-9]{40}|[a-f0-9]{64})$/;
const graphId = /^[a-f0-9]{32}$/;
const revision = /^[a-f0-9]{64}$/;
const qualified = /^(?:[A-Za-z_][A-Za-z0-9_]*::)+[A-Za-z_][A-Za-z0-9_]*$/;
const hasGraph = project => fs.existsSync(path.join(project.root, '.nex', 'graph.db'));

function inside(root, name) {
  const relative = path.relative(root, name);
  return relative !== '..' && !relative.startsWith('..' + path.sep) && !path.isAbsolute(relative);
}

function relativeSource(file) {
  return typeof file === 'string' && file.endsWith('.nex') && !/[\\:\0\r\n]/.test(file) &&
    file.split('/').every(part => part && !['.', '..', '.nex'].includes(part));
}

function findProject(folder, source) {
  const workspace = fs.realpathSync(folder);
  const file = fs.realpathSync(source);
  if (!inside(workspace, file) || !relativeSource(path.relative(workspace, file).split(path.sep).join('/'))) {
    throw new Error('Choose a NEX source file inside this workspace.');
  }
  let root = path.dirname(file);
  while (root !== workspace && !fs.existsSync(path.join(root, 'nex.json'))) root = path.dirname(root);
  return {root, file};
}

function projectSource(root, relative) {
  if (!relativeSource(relative)) throw new Error('Review entry must point to a project-relative NEX source.');
  const physical = fs.realpathSync(path.join(root, relative));
  if (!inside(root, physical)) throw new Error('Review entry points outside its project.');
  return physical;
}

function validateNote(record) {
  if (!record || !/^[a-f0-9-]{36}$/.test(record.id) ||
      typeof record.text !== 'string' || !record.text.trim() || record.text.length > 2000 ||
      typeof record.created !== 'string' || !Number.isFinite(Date.parse(record.created)) ||
      !relativeSource(record.file) || !qualified.test(record.symbol) ||
      !graphId.test(record.namespace) || !graphId.test(record.node) || !revision.test(record.revision) ||
      !(record.gitBase === null || objectId.test(record.gitBase))) {
    throw new Error('Invalid NEX review annotation.');
  }
  return record;
}

function notesPath(root, kind) {
  if (!Object.hasOwn(files, kind)) throw new Error('Unknown NEX annotation kind.');
  return path.join(root, files[kind]);
}

function readNotes(root, kind) {
  const file = notesPath(root, kind);
  let descriptor;
  try {
    const metadata = fs.lstatSync(file);
    if (!metadata.isFile() || metadata.size > maxNoteBytes) throw new Error('Expected a regular annotation file of at most 1 MiB.');
    descriptor = fs.openSync(file, fs.constants.O_RDONLY | (fs.constants.O_NOFOLLOW || 0));
    const buffer = Buffer.alloc(maxNoteBytes + 1);
    let size = 0;
    while (size < buffer.length) {
      const count = fs.readSync(descriptor, buffer, size, buffer.length - size, null);
      if (count === 0) break;
      size += count;
    }
    if (size > maxNoteBytes) throw new Error('Annotation file exceeds 1 MiB.');
    const data = JSON.parse(utf8.decode(buffer.subarray(0, size)));
    if (data.schema !== noteSchema || !Array.isArray(data.entries) || data.entries.length > maxNotes) {
      throw new Error('Unsupported NEX annotation file.');
    }
    const entries = data.entries.map(validateNote);
    if (new Set(entries.map(entry => entry.id)).size !== entries.length) throw new Error('Duplicate NEX annotation ID.');
    return entries;
  } catch (error) {
    if (error.code === 'ENOENT' && descriptor === undefined) return [];
    throw new Error(path.basename(file) + ': ' + error.message);
  } finally {
    if (descriptor !== undefined) fs.closeSync(descriptor);
  }
}

function updateNotes(root, kind, edit) {
  const file = notesPath(root, kind);
  const lock = file + '.nex-lock';
  try {
    fs.mkdirSync(lock);
  } catch (error) {
    if (error.code === 'EEXIST') throw new Error(path.basename(file) + ' is being edited in another window.');
    throw error;
  }
  const temporary = path.join(lock, 'next.json');
  try {
    const entries = edit(readNotes(root, kind)).map(validateNote);
    if (entries.length > maxNotes) throw new Error('This NEX annotation file is full (500 entries).');
    const output = JSON.stringify({schema: noteSchema, entries}, null, 2) + '\n';
    if (Buffer.byteLength(output) > maxNoteBytes) throw new Error('This NEX annotation file is full (1 MiB).');
    fs.writeFileSync(temporary, output, {flag: 'wx'});
    fs.renameSync(temporary, file);
  } finally {
    fs.rmSync(temporary, {force: true});
    fs.rmdirSync(lock);
  }
}

async function run(command, args, cwd, limit = 8 * 1024 * 1024) {
  const {stdout} = await execute(command, args, {cwd, timeout: 30000, maxBuffer: limit, windowsHide: true, encoding: 'buffer'});
  return utf8.decode(stdout);
}

async function compilerJson(project, args) {
  const compiler = !path.isAbsolute(project.compiler) && project.compiler.includes(path.sep) ? path.resolve(project.workspace, project.compiler) : project.compiler;
  try {
    return JSON.parse(await run(compiler, [...args, '--json'], project.root, 24 * 1024 * 1024));
  } catch (error) {
    let detail;
    try {detail = JSON.parse(utf8.decode(error.stdout));} catch (_) {}
    if (detail?.schema !== 'nex.diagnostic/1') throw error;
    throw Object.assign(new Error(detail.message), {code: detail.code});
  }
}

async function analyze(project, source) {
  if (source === undefined) return compilerJson(project, ['analyze', project.file]);
  if (Buffer.byteLength(source) > maxNoteBytes) throw new Error('The committed NEX source exceeds the 1 MiB overlay limit.');
  const scratch = fs.mkdtempSync(path.join(os.tmpdir(), 'nex-review-'));
  const overlay = path.join(scratch, 'source.json');
  try {
    fs.writeFileSync(overlay, JSON.stringify({schema: 'nex.overlay/1', files: {[project.file]: source}}), {flag: 'wx'});
    return await compilerJson(project, ['analyze', project.file, '--overlay', overlay]);
  } finally {
    fs.rmSync(scratch, {recursive: true, force: true});
  }
}

function functionsIn(project, index, text) {
  if (index.schema !== 'nex.analysis/1' || !index.ok) throw new Error('NEX did not return a checked source index.');
  const unit = index.files.find(unit => path.relative(project.file, unit.path) === '');
  if (!unit || unit.text !== text) throw new Error('The indexed NEX source differs from the selected text. Save it and try again.');
  return index.symbols.filter(symbol => symbol.kind === 'function' && symbol.file === unit.key && qualified.test(symbol.symbol));
}

function selectedFunction(project, index, text, character) {
  const byte = Buffer.byteLength(text.slice(0, character));
  const selected = functionsIn(project, index, text).find(symbol => symbol.range.begin <= byte && byte < symbol.range.end);
  if (!selected) throw new Error('Place the cursor inside a named NEX function.');
  return selected;
}

async function makeNote(project, selected, index, text) {
  const identity = await compilerJson(project, ['identities', project.file, '--entity', 'function', '--symbol', selected.symbol]);
  const [node] = identity.nodes ?? [];
  if (identity.schema !== 'nex.identities/1' || identity.nodes.length !== 1 ||
      node.symbol !== selected.symbol || identity.revision !== index.revision) {
    throw new Error('The checked function changed while its review annotation was being created.');
  }
  return validateNote({id: randomUUID(), file: path.relative(project.root, project.file).split(path.sep).join('/'),
    symbol: selected.symbol, namespace: identity.namespace, node: node.id, revision: identity.revision,
    gitBase: await gitBase(project.root), created: new Date().toISOString(), text});
}

async function archivedAnchor(project, entry) {
  if (!hasGraph(project)) return null;
  let archive;
  try {
    archive = await compilerJson(project, ['identities', '--entity', 'function', '--limit', '1000']);
  } catch (error) {
    if (error.code === 'E_REVISION') return null;
    throw error;
  }
  if (archive.namespace !== entry.namespace) {
    // Git shares the qualified symbol. Explicit graph reconciliation can
    // additionally preserve identity across independent local stores.
    try {
      const link = await compilerJson(project, ['identities', '--kind', 'resolve', '--origin', entry.namespace,
        '--from-revision', entry.revision, '--node', entry.node]);
      return {revision: link.target.revision, symbol: link.target.node.symbol};
    } catch (error) {
      if (error.code === 'E_IDENTITY_REF') return null;
      throw error;
    }
  }
  let hasReusedName = false;
  for (let page = 0; page < 5; page++) {
    const node = archive.nodes.find(item => item.id === entry.node);
    if (node) return {revision: archive.revision, symbol: node.symbol};
    hasReusedName ||= archive.nodes.some(item => item.symbol === entry.symbol);
    if (!archive.truncated || page === 4) break;
    archive = await compilerJson(project, ['identities', '--revision', archive.revision,
      '--entity', 'function', '--limit', '1000', '--offset', String((page + 1) * 1000)]);
  }
  if (hasReusedName) throw new Error('A different graph node now uses ' + entry.symbol + '.');
  return null;
}

async function resolveNote(project, entry) {
  const anchor = await archivedAnchor(project, entry);
  const name = anchor?.symbol ?? entry.symbol;
  let relative = entry.file;
  if (anchor && (name !== entry.symbol || !fs.existsSync(path.join(project.root, relative)))) {
    const context = await compilerJson(project, ['context', '--revision', anchor.revision,
      '--kind', 'brief', '--symbol', name]);
    relative = context.file;
  }
  const file = projectSource(project.root, relative);
  const current = {...project, file};
  const text = utf8.decode(fs.readFileSync(file));
  const definition = functionsIn(current, await analyze(current), text).find(item => item.symbol === name);
  if (!definition) throw new Error('The saved function ' + name + ' was not found in ' + relative + '.');
  return {file, text, offset: Buffer.from(text).subarray(0, definition.selection.begin).toString('utf8').length};
}

async function gitBase(root) {
  try {
    const hash = (await run('git', ['rev-parse', '--verify', 'HEAD'], root, 16384)).trim();
    return objectId.test(hash) ? hash : null;
  } catch (_) {
    return null;
  }
}

function parseGitHistory(output) {
  const pattern = /^\0([a-f0-9]{40}|[a-f0-9]{64})\0([^\0]*)\0([^\0]*)\0([^\0]*)\0([^\0]*)\0/gm;
  const matches = [...output.matchAll(pattern)];
  return matches.map((match, i) => ({
    commit: match[1], date: match[2], author: match[3], subject: match[4], body: match[5].trim(),
    patch: output.slice(match.index + match[0].length, matches[i + 1]?.index ?? output.length).replace(/^\n+|\n+$/g, '')
  }));
}

async function gitHistory(project, selected) {
  const head = await gitBase(project.root);
  if (!head) return {entries: [], truncated: false, message: 'This project has no Git HEAD.'};
  const directory = path.dirname(project.file);
  const repo = (await run('git', ['rev-parse', '--show-toplevel'], directory, 16384)).replace(/\r?\n$/, '');
  const prefix = (await run('git', ['rev-parse', '--show-prefix'], directory, 16384)).replace(/\r?\n$/, '');
  const file = prefix + path.basename(project.file);
  if (!relativeSource(file)) throw new Error('The Git source path cannot be used for NEX function history.');
  let text;
  try {text = await run('git', ['show', '--no-textconv', head + ':' + file], directory, maxNoteBytes);}
  catch (error) {
    if (typeof error.code !== 'number') throw error;
    return {entries: [], truncated: false, message: 'The source file is absent from Git HEAD.'};
  }
  const target = functionsIn(project, await analyze(project, text), text).find(symbol => symbol.symbol === selected.symbol);
  if (!target) return {entries: [], truncated: false, message: 'The selected function is absent from Git HEAD.'};
  const source = Buffer.from(text);
  const lineAt = offset => source.subarray(0, offset).toString('utf8').split('\n').length;
  const span = lineAt(target.range.begin) + ',' + lineAt(target.range.end - 1) + ':' + file;
  const raw = await run('git', ['--no-pager', '-c', 'i18n.logOutputEncoding=UTF-8', 'log', '-n', '41',
    '--no-notes', '--no-color', '--no-ext-diff', '--no-textconv', '--format=%x00%H%x00%aI%x00%an%x00%s%x00%b%x00',
    '-L', span, head], repo);
  const entries = parseGitHistory(raw);
  return {head, entries: entries.slice(0, 40), truncated: entries.length > 40};
}

async function graphHistory(project, selected) {
  if (!hasGraph(project)) return {entries: [], truncated: false, message: 'This project has no retained NEX change journal.'};
  let journal;
  try {journal = await compilerJson(project, ['changes', '--limit', '20']);}
  catch (error) {
    if (!['E_STORE', 'E_GRAPH', 'E_REVISION'].includes(error.code)) throw error;
    return {entries: [], truncated: false, message: 'This project has no retained NEX change journal.'};
  }
  if (journal.schema !== 'nex.changes/1') throw new Error('NEX did not return a change journal.');
  const versions = new Map();
  async function hashAt(rev) {
    if (!revision.test(rev)) return null;
    if (!versions.has(rev)) versions.set(rev, compilerJson(project,
      ['identities', '--revision', rev, '--entity', 'function', '--symbol', selected.symbol])
      .then(packet => packet.nodes?.find(item => item.symbol === selected.symbol)?.hash ?? null)
      .catch(error => {
        if (['E_NAME', 'E_IDENTITY_SYMBOL', 'E_REVISION'].includes(error.code)) return null;
        throw error;
      }));
    return versions.get(rev);
  }
  const entries = [];
  for (const change of journal.changes) {
    const [before, after] = await Promise.all([hashAt(change.previous_revision), hashAt(change.revision)]);
    if (before !== after) entries.push(change);
  }
  return {entries, scanned: journal.changes.length, truncated: journal.truncated};
}

module.exports = {analyze, findProject, functionsIn, gitHistory, graphHistory, makeNote, parseGitHistory, projectSource,
  readNotes, resolveNote, selectedFunction, updateNotes};
