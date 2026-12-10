'use strict';
function nativeFixturePath(value) {return require('node:path').resolve(process.platform==='win32'?value.replaceAll('"',"'"):value);}
function nativeFixtureURI(value) {return require('node:url').pathToFileURL(nativeFixturePath(value)).href;}
function nativeFixtureSourceMap(values) {return 'settings set target.source-map '+values.map(v=>JSON.stringify(nativeFixturePath(v))).join(' ');}

const test = require('node:test');
const assert = require('node:assert/strict');
const {EventEmitter} = require('node:events');
const {PassThrough} = require('node:stream');
const {pathToFileURL, fileURLToPath} = require('node:url');
const {LanguageClient} = require('./lsp-client');
const {createLanguageIntegration} = require('./language');

function frame(value) {
  const body = Buffer.from(JSON.stringify({jsonrpc: '2.0', ...value}));
  return Buffer.concat([Buffer.from(`Content-Length: ${body.length}\r\n\r\n`), body]);
}
function processFixture() {
  const child = new EventEmitter();
  Object.assign(child, {stdin: new PassThrough(), stdout: new PassThrough(), stderr: new PassThrough(), exitCode: null, signalCode: null, messages: []});
  child.stdin.on('data', raw => {
    const message = JSON.parse(raw.subarray(raw.indexOf('\r\n\r\n') + 4).toString());
    child.messages.push(message);
    if (message.method === 'shutdown') child.stdout.write(frame({id: message.id, result: null}));
    if (message.method === 'exit') {child.exitCode = 0; queueMicrotask(() => child.emit('close', 0));}
  });
  child.kill = () => {child.signalCode = 'SIGTERM'; child.emit('close', null, 'SIGTERM');};
  return child;
}

test('LSP starts one literal executable and decodes fragmented UTF-8 responses', async () => {
  const child = processFixture(); let observed;
  const client = new LanguageClient(nativeFixturePath("/sdk with $(literal)/nex"), nativeFixturePath("/project with spaces"), {spawn: (...args) => {observed = args; return child;}});
  try {
    const pending = client.request('echo', {text: 'Я🧠'});
    const raw = frame({id: 1, result: 'Я🧠'});
    for (const byte of raw) child.stdout.write(Buffer.from([byte]));
    assert.equal(await pending, 'Я🧠');
    assert.equal(observed[0], nativeFixturePath("/sdk with $(literal)/nex"));
    assert.deepEqual(observed[1], ['lsp']); assert.equal(observed[2].shell, false);
    assert.equal(child.messages[0].params.text, 'Я🧠');
  } finally {await client.dispose();}
});

test('malformed LSP frames reject pending requests and cannot supply editor data', async () => {
  for (const raw of [Buffer.from('Content-Length: 0\r\n\r\n'), Buffer.from('Content-Length: 2\r\nContent-Length: 2\r\n\r\n{}'),
    Buffer.from('Content-Length: 2\r\n\r\n\xff\xff', 'binary'), Buffer.from('x'.repeat(8193))]) {
    const child = processFixture(), client = new LanguageClient('nex', nativeFixturePath("/project"), {spawn: () => child});
    const pending = client.request('pending'); child.stdout.write(raw);
    await assert.rejects(pending); child.kill(); await client.dispose();
  }
});

test('cancellation forwards the exact request ID and ignores its late response', async () => {
  const child = processFixture(), client = new LanguageClient('nex', nativeFixturePath("/project"), {spawn: () => child});
  let cancel;
  try {
    const token = {isCancellationRequested: false, onCancellationRequested(callback) {cancel = callback; return {dispose() {}};}};
    const pending = client.request('hover', {}, token); cancel();
    await assert.rejects(pending, error => error.code === -32800);
    assert.deepEqual(child.messages[1], {jsonrpc: '2.0', method: '$/cancelRequest', params: {id: 1}});
    child.stdout.write(frame({id: 1, result: 'obsolete'}));
    const next = client.request('next'); child.stdout.write(frame({id: 2, result: 'current'}));
    assert.equal(await next, 'current');
  } finally {await client.dispose();}
});

test('LSP initialization requires matching UTF-16/full-sync capabilities', async () => {
  const child = processFixture(), client = new LanguageClient('nex', nativeFixturePath("/project"), {spawn: () => child});
  try {
    const pending = client.start(nativeFixtureURI("/project"));
    child.stdout.write(frame({id: 1, result: {capabilities: {positionEncoding: 'utf-8'}}}));
    await assert.rejects(pending, /matching language-server/);
  } finally {await client.dispose();}
});

function host() {
  const messages = [], errors = [], logs = [], published = new Map();
  class URI {
    constructor(value) {this.value = value; this.scheme = new URL(value).protocol.slice(0, -1); this.fsPath = this.scheme === 'file' ? fileURLToPath(value) : '';}
    toString() {return this.value;}
    static file(value) {return new URI(pathToFileURL(value).href);}
    static parse(value) {return new URI(value);}
  }
  const document = {uri: URI.file(nativeFixturePath("/project/main.nex")), languageId: 'nex', isClosed: false, isDirty: false, version: 1,
    text: 'module app; fn main()->i64{return 42;}', getText() {return this.text;},
    positionAt(offset) {
      const lines = this.text.slice(0, offset).split('\n');
      return {line: lines.length - 1, character: lines.at(-1).length};
    }};
  const vscode = {Uri: URI, DiagnosticSeverity: {Error: 0, Warning: 1, Information: 2, Hint: 3}, SymbolKind: {Function: 11, Struct: 22, Enum: 9, Interface: 10, Class: 4, Variable: 12},
    Range: class {constructor(a,b,c,d) {this.start = {line:a,character:b}; this.end = {line:c,character:d};}},
    TextEdit: {replace: (range, newText) => ({range, newText})},
    Diagnostic: class {constructor(range,message,severity) {Object.assign(this,{range,message,severity});}},
    MarkdownString: class {appendCodeblock(value) {this.value = value;}},
    Hover: class {constructor(contents,range) {Object.assign(this,{contents,range});}},
    Location: class {constructor(uri,range) {Object.assign(this,{uri,range});}},
    DocumentSymbol: class {constructor(name,detail,kind,range,selectionRange) {Object.assign(this,{name,detail,kind,range,selectionRange});}},
    workspace: {isTrusted: true, textDocuments: [document], enabled: true,
      getWorkspaceFolder: () => ({uri: URI.file(nativeFixturePath("/project"))}),
      getConfiguration() {return {get: (key,fallback) => key === 'compilerPath' ? nativeFixturePath("/sdk/bin/nex") : key === 'languageServer.enabled' ? vscode.workspace.enabled : fallback};}},
    window: {showErrorMessage: async text => errors.push(text), createOutputChannel: () => ({appendLine: text => logs.push(text), dispose() {}})},
    languages: {createDiagnosticCollection: () => ({set: (uri,values) => published.set(uri.toString(),values), delete: uri => published.delete(uri.toString()), dispose() {published.clear();}})}};
  const clients = [];
  const factory = (compiler,cwd) => {
    const client = new EventEmitter(); Object.assign(client, {compiler,cwd,disposed:false,
      async start(uri) {messages.push(['initialize',uri]);},
      notify(method,params) {messages.push([method,params]);},
      async request(method,params) {messages.push([method,params]); return client.answer?.(method,params);},
      async dispose() {client.disposed = true;}});
    clients.push(client); return client;
  };
  return {vscode, document, factory, clients, messages, errors, logs, published};
}
const span = {start: {line:0,character:3}, end: {line:0,character:7}};

test('references pass declaration context and exact physical locations', async () => {
  const h = host(), integration = createLanguageIntegration(h.vscode,{createClient:h.factory});
  try {
    await integration.sync(h.document);
    h.clients[0].answer = (method,params) => {
      assert.equal(method,'textDocument/references');
      assert.deepEqual(params.context,{includeDeclaration:false});
      return [{uri:nativeFixtureURI("/project/model.nex"),range:span}];
    };
    const values = await integration.providers.references.provideReferences(h.document,{line:0,character:3},{includeDeclaration:false});
    assert.equal(values.length,1); assert.equal(values[0].uri.fsPath,nativeFixturePath("/project/model.nex"));
    assert.deepEqual(values[0].range.start,span.start);
    h.clients[0].answer = () => [{uri:'https://example.test/model.nex',range:span}];
    await assert.rejects(integration.providers.references.provideReferences(h.document,{line:0,character:3},{includeDeclaration:true}),/non-file reference/);
  } finally {await integration.dispose();}
});

test('queries flush imported buffers and suppress replies after any connected document changes', async () => {
  const h = host(), integration = createLanguageIntegration(h.vscode,{createClient:h.factory,delay:5000});
  const imported = {...h.document,uri:h.vscode.Uri.file(nativeFixturePath("/project/model.nex")),text:'module model;fn answer()->i64{return 42;}'};
  h.vscode.workspace.textDocuments.push(imported);
  try {
    await integration.sync(h.document); await integration.sync(imported);
    imported.version = 2; imported.text += '\n// 🧠'; integration.change(imported);
    let finish;
    h.clients[0].answer = () => new Promise(resolve => {finish = resolve;});
    const pending = integration.providers.references.provideReferences(h.document,{line:0,character:3},{includeDeclaration:false});
    while (!finish) await new Promise(resolve => setImmediate(resolve));
    const changed = h.messages.findIndex(([method,params]) => method === 'textDocument/didChange' && params.textDocument.uri === imported.uri.toString());
    const queried = h.messages.findIndex(([method]) => method === 'textDocument/references');
    assert.ok(changed >= 0 && changed < queried);
    assert.equal(h.messages[changed][1].textDocument.version,2);
    imported.version = 3;
    finish([{uri:imported.uri.toString(),range:span}]);
    assert.deepEqual(await pending,[]);
  } finally {await integration.dispose();}
});

test('untrusted, virtual and disabled language features never start a compiler', async () => {
  const h = host(), integration = createLanguageIntegration(h.vscode, {createClient:h.factory});
  try {
    h.vscode.workspace.isTrusted = false; await integration.sync(h.document);
    h.vscode.workspace.isTrusted = true; h.document.uri = h.vscode.Uri.parse('untitled:/main.nex'); await integration.sync(h.document);
    h.document.uri = h.vscode.Uri.file(nativeFixturePath("/project/main.nex")); h.vscode.workspace.enabled = false; await integration.sync(h.document);
    assert.equal(h.clients.length,0);
  } finally {await integration.dispose();}
});

test('editor sends unsaved versions and flushes debounced edits before a query', async () => {
  const h = host(), integration = createLanguageIntegration(h.vscode, {createClient:h.factory,delay:5000});
  try {
    await integration.sync(h.document);
    assert.equal(h.messages[1][0],'textDocument/didOpen');
    h.document.version = 2; h.document.isDirty = true; h.document.text += '\n// Я🧠'; integration.change(h.document);
    h.clients[0].answer = () => ({contents:{kind:'plaintext',value:'i64'},range:span});
    const value = await integration.providers.hover.provideHover(h.document,{line:0,character:3});
    assert.equal(h.messages[2][0],'textDocument/didChange'); assert.equal(h.messages[2][1].textDocument.version,2);
    assert.equal(h.messages[2][1].contentChanges[0].text,h.document.text);
    assert.equal(value.contents.value,'i64'); assert.equal(value.contents.isTrusted,false);
    assert.equal(h.clients.length,1);
  } finally {await integration.dispose();}
});

test('stale diagnostics and responses cannot overwrite a newer editor version', async () => {
  const h = host(), integration = createLanguageIntegration(h.vscode, {createClient:h.factory});
  try {
    await integration.sync(h.document); const client = h.clients[0];
    const publish = version => client.emit('notification','textDocument/publishDiagnostics',{uri:h.document.uri.toString(),version,
      diagnostics:[{range:span,severity:1,code:'E_TYPE',message:'expected i64'}]});
    h.document.version = 2; h.document.isDirty = true; publish(1); assert.equal(h.published.size,0);
    publish(2); assert.equal(h.published.get(h.document.uri.toString())[0].code,'E_TYPE');
    let resolve; client.answer = () => new Promise(yes => {resolve = yes;});
    const pending = integration.providers.hover.provideHover(h.document,{line:0,character:3});
    while (!resolve) await new Promise(yes => setImmediate(yes));
    h.document.version = 3; resolve({contents:{kind:'plaintext',value:'obsolete'},range:span});
    assert.equal(await pending,undefined);
    integration.close(h.document); assert.equal(h.published.size,0); assert.equal(client.disposed,true);
  } finally {await integration.dispose();}
});

test('definitions and outline use physical URIs and checked source ranges', async () => {
  const h = host(), integration = createLanguageIntegration(h.vscode,{createClient:h.factory});
  try {
    await integration.sync(h.document);
    h.clients[0].answer = method => method === 'textDocument/definition' ? [{uri:nativeFixtureURI("/project/model.nex"),range:span}] :
      [{name:'main',detail:'shared fn main() -> i64',kind:12,range:span,selectionRange:span}];
    const locations = await integration.providers.definition.provideDefinition(h.document,{line:0,character:3});
    assert.equal(locations[0].uri.fsPath,nativeFixturePath("/project/model.nex")); assert.deepEqual(locations[0].range.start,span.start);
    const symbols = await integration.providers.symbols.provideDocumentSymbols(h.document);
    assert.equal(symbols[0].kind,h.vscode.SymbolKind.Function); assert.equal(symbols[0].name,'main');
  } finally {await integration.dispose();}
});

test('formatting uses the unsaved buffer and ignores cancelled or partial edits', async () => {
  const h = host(), integration = createLanguageIntegration(h.vscode, {createClient: h.factory});
  try {
    await integration.sync(h.document);
    h.document.version = 2;
    h.document.text += '\n// Я🧠';
    const format = integration.providers.formatting.provideDocumentFormattingEdits;
    const options = {tabSize: 4, insertSpaces: false};
    const edit = {range: {start: {line: 0, character: 0}, end: {line: 1, character: 6}},
      newText: 'module app;\nfn main() -> i64 {\n  return 42;\n}\n// Я🧠\n'};
    const client = h.clients[0];
    client.answer = (method, params) => {
      assert.equal(method, 'textDocument/formatting');
      assert.deepEqual(params, {textDocument: {uri: h.document.uri.toString()}, options});
      const [, update] = h.messages.at(-2);
      assert.deepEqual(update.contentChanges, [{text: h.document.text}]);
      return [edit];
    };
    const [replacement] = await format(h.document, options);
    assert.deepEqual(replacement.range.end, edit.range.end);
    assert.equal(replacement.newText, edit.newText);

    client.answer = () => [{...edit, range: span}];
    assert.deepEqual(await format(h.document, options), []);
    client.answer = () => [];
    assert.deepEqual(await format(h.document, options), []);

    const token = {isCancellationRequested: false};
    client.answer = () => {
      token.isCancellationRequested = true;
      return [edit];
    };
    assert.deepEqual(await format(h.document, options, token), []);
  } finally {
    await integration.dispose();
  }
});

test('restart disposes the old process and ignores its later diagnostics', async () => {
  const h = host(), integration = createLanguageIntegration(h.vscode,{createClient:h.factory});
  try {
    await integration.sync(h.document); const old = h.clients[0]; await integration.restart();
    assert.equal(old.disposed,true); assert.equal(h.clients.length,2);
    old.emit('notification','textDocument/publishDiagnostics',{uri:h.document.uri.toString(),version:1,diagnostics:[{range:span,message:'obsolete'}]});
    assert.equal(h.published.size,0);
  } finally {await integration.dispose();}
});

test('rejected large or malformed editor text cannot reuse an older semantic index', async () => {
  const h = host(), integration = createLanguageIntegration(h.vscode,{createClient:h.factory});
  try {
    await integration.sync(h.document); const old = h.clients[0];
    h.document.version = 2; h.document.text = 'x'.repeat(1048577);
    assert.equal(await integration.providers.hover.provideHover(h.document,{line:0,character:3}),undefined);
    assert.equal(old.disposed,true);
    assert.equal(h.published.get(h.document.uri.toString())[0].code,'E_EDITOR_LIMIT');
    h.document.version = 3; h.document.text = '\ud800'; await integration.sync(h.document);
    assert.equal(h.clients.length,1);
    h.document.version = 4; h.document.text = 'module app;'; await integration.sync(h.document);
    assert.equal(h.clients.length,2); assert.equal(h.published.size,0);
  } finally {await integration.dispose();}
});

test('frozen debugger projections use the debugger rather than a live source index', async () => {
  const h = host(), integration = createLanguageIntegration(h.vscode,{createClient:h.factory,isFrozenDocument:uri => uri.fsPath.startsWith(nativeFixturePath("/private/tmp/nex-debug-owned/"))});
  try {
    h.document.uri=h.vscode.Uri.file(nativeFixturePath("/project/.nex/build/frozen.nex"));await integration.sync(h.document);
    h.document.uri=h.vscode.Uri.file(nativeFixturePath("/private/tmp/nex-debug-owned/source.nex"));await integration.sync(h.document);
    assert.equal(h.clients.length,0);
    h.document.uri=h.vscode.Uri.file(nativeFixturePath("/project/main.nex"));await integration.sync(h.document);assert.equal(h.clients.length,1);
  } finally {await integration.dispose();}
});

test('known manifest changes invalidate an in-flight semantic reply', async () => {
  const h = host(), changes = [], disposable = () => ({dispose() {}});
  Object.assign(h.vscode.languages, {registerHoverProvider:disposable,registerDefinitionProvider:disposable,
    registerReferenceProvider:disposable,registerDocumentSymbolProvider:disposable,
    registerDocumentFormattingEditProvider:disposable});
  for (const name of ['onDidOpenTextDocument','onDidChangeTextDocument','onDidCloseTextDocument','onDidSaveTextDocument','onDidChangeConfiguration']) h.vscode.workspace[name] = disposable;
  h.vscode.workspace.createFileSystemWatcher = pattern => ({dispose() {},onDidCreate:disposable,onDidDelete:disposable,
    onDidChange(callback) {changes.push([pattern,callback]);return disposable();}});
  h.vscode.commands = {registerCommand:disposable};
  const integration = createLanguageIntegration(h.vscode,{createClient:h.factory});
  try {
    integration.register(); await integration.sync(h.document);
    let finish; h.clients[0].answer = () => new Promise(resolve => {finish = resolve;});
    const pending = integration.providers.references.provideReferences(h.document,{line:0,character:3},{includeDeclaration:false});
    while (!finish) await new Promise(resolve => setImmediate(resolve));
    changes.find(([pattern]) => pattern === '**/nex.json')[1](h.vscode.Uri.file(nativeFixturePath("/project/nex.json")));
    finish([{uri:h.document.uri.toString(),range:span}]);
    assert.deepEqual(await pending,[]);
    assert.ok(h.messages.some(([method]) => method === 'workspace/didChangeWatchedFiles'));
  } finally {await integration.dispose();}
});
