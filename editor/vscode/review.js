'use strict';

const fs = require('node:fs');
const path = require('node:path');
const review = require('./review-project');

const titles = {comment: 'Review comments', bookmark: 'Bookmarks'};
const settings = {comment: 'review.showComments', bookmark: 'review.showBookmarks'};
const itemContext = 'nexReviewAnnotation';

function registerReview(vscode, context) {
  const refresh = new vscode.EventEmitter();
  const projectFor = document => {
    const folder = document && vscode.workspace.getWorkspaceFolder(document.uri);
    if (!vscode.workspace.isTrusted || !folder || document.languageId !== 'nex' || document.uri.scheme !== 'file') {
      throw new Error('Open a local NEX source in a trusted workspace.');
    }
    const workspace = folder.uri.fsPath;
    const compiler = vscode.workspace.getConfiguration('nex', document.uri).get('compilerPath', 'nex');
    return {...review.findProject(workspace, document.uri.fsPath), workspace, compiler};
  };
  const activeProject = () => projectFor(vscode.window.activeTextEditor?.document);
  const config = () => vscode.workspace.getConfiguration('nex', vscode.window.activeTextEditor?.document?.uri);
  const message = error => error instanceof Error ? error.message.split('\n')[0] : String(error);

  function trackedRow(item) {
    const project = activeProject();
    if (!item || project.root !== item.root || !Object.hasOwn(titles, item.kind)) throw new Error('Select an annotation in the active NEX project.');
    const entry = review.readNotes(project.root, item.kind).find(value => value.id === item.id);
    if (!entry) throw new Error('This review annotation was removed.');
    return {project, entry};
  }

  async function selection({writesGraph = false} = {}) {
    const editor = vscode.window.activeTextEditor;
    const document = editor?.document;
    const project = projectFor(document);
    const version = document.version;
    const text = document.getText();
    const offset = document.offsetAt(editor.selection.active);
    function current() {
      if (document.version !== version || document.isClosed) throw new Error('The selected source changed. Try again.');
      const dirty = vscode.workspace.textDocuments.some(doc => doc.languageId === 'nex' && doc.isDirty &&
        (doc === document || vscode.workspace.getWorkspaceFolder(doc.uri)?.uri.fsPath === project.workspace));
      if (dirty) throw new Error(writesGraph ? 'Save the open NEX sources before recording a graph revision.' :
        'Save the open NEX sources before opening function history.');
    }
    current();
    const index = await review.analyze(project);
    current();
    return {project, index, symbol: review.selectedFunction(project, index, text, offset), current};
  }

  function row(kind, root, entry) {
    const label = entry.text.split('\n')[0];
    const item = new vscode.TreeItem(label);
    item.contextValue = itemContext;
    item.description = entry.symbol;
    item.tooltip = entry.symbol + '\n' + entry.text + '\n\n' + entry.file + '\nNEX ' + entry.revision;
    item.iconPath = new vscode.ThemeIcon(kind === 'bookmark' ? 'bookmark' : 'comment');
    item.command = {command: 'nex.review.open', title: 'Go to Function', arguments: [{kind, root, id: entry.id}]};
    return item;
  }

  const tree = {
    onDidChangeTreeData: refresh.event,
    getTreeItem: item => item,
    getChildren(parent) {
      if (parent) return parent.entries ?? [];
      let project;
      try {project = activeProject();} catch (_) {return [];}
      const groups = [];
      for (const kind of Object.keys(titles)) {
        if (!config().get(settings[kind], true)) continue;
        const group = new vscode.TreeItem(titles[kind], vscode.TreeItemCollapsibleState.Expanded);
        try {
          group.entries = review.readNotes(project.root, kind).map(entry => row(kind, project.root, entry));
          group.description = String(group.entries.length);
        } catch (error) {
          const problem = new vscode.TreeItem(message(error));
          problem.iconPath = new vscode.ThemeIcon('warning');
          group.entries = [problem];
        }
        groups.push(group);
      }
      return groups;
    }
  };

  function command(name, action) {
    return vscode.commands.registerCommand('nex.review.' + name, async (...args) => {
      try {return await action(...args);}
      catch (error) {void vscode.window.showErrorMessage('NEX Review: ' + message(error));}
    });
  }

  async function add(kind, annotatedText) {
    const selected = await selection({writesGraph: true});
    const {project, index, symbol, current} = selected;
    const text = typeof annotatedText === 'string' ? annotatedText : await vscode.window.showInputBox({title: kind === 'comment' ? 'NEX review comment' : 'NEX bookmark',
      prompt: symbol.symbol, value: kind === 'bookmark' ? symbol.name : undefined,
      validateInput: value => !value.trim() ? 'Enter a description.' : value.length > 2000 ? 'Use at most 2,000 characters.' : undefined});
    if (text === undefined) return;
    current();
    const record = await review.makeNote(project, symbol, index, text.trim());
    current();
    review.updateNotes(project.root, kind, entries => [...entries, record]);
    refresh.fire();
    return record.id;
  }

  async function open(item) {
    const {project, entry} = trackedRow(item);
    const location = await review.resolveNote(project, entry);
    const workspaceFile = path.join(project.workspace, path.relative(fs.realpathSync(project.workspace), location.file));
    const document = await vscode.workspace.openTextDocument(vscode.Uri.file(workspaceFile));
    if (document.isDirty || document.getText() !== location.text) throw new Error('Save the target source and reopen the annotation.');
    const editor = await vscode.window.showTextDocument(document);
    const position = document.positionAt(location.offset);
    editor.selection = new vscode.Selection(position, position);
    editor.revealRange(new vscode.Range(position, position), vscode.TextEditorRevealType.InCenterIfOutsideViewport);
    return true;
  }

  async function remove(treeItem) {
    const item = treeItem?.command?.arguments?.[0];
    const {project, entry} = trackedRow(item);
    const result = await vscode.window.showWarningMessage('Delete the NEX annotation for ' + entry.symbol + '?',
      {modal: true}, 'Delete');
    if (result !== 'Delete') return;
    review.updateNotes(project.root, item.kind, entries => entries.filter(value => value.id !== entry.id));
    refresh.fire();
  }

  async function history() {
    const selected = await selection();
    const collect = async pending => {
      try {return await pending;} catch (error) {return {entries: [], message: message(error), failed: true};}
    };
    const [git, graph] = await Promise.all([collect(review.gitHistory(selected.project, selected.symbol)),
      collect(review.graphHistory(selected.project, selected.symbol))]);
    selected.current();
    const comments = review.readNotes(selected.project.root, 'comment').filter(entry => entry.symbol === selected.symbol.symbol);
    const bookmarks = review.readNotes(selected.project.root, 'bookmark').filter(entry => entry.symbol === selected.symbol.symbol);
    return {schema: 'nex.review-history/1', symbol: selected.symbol.symbol, revision: selected.index.revision, git, graph, comments, bookmarks};
  }

  async function exportHistory(destination) {
    const data = await history();
    const target = destination instanceof vscode.Uri ? destination : await vscode.window.showSaveDialog({filters: {JSON: ['json']}, saveLabel: 'Export NEX History'});
    if (!target) return;
    if (target.scheme !== 'file') throw new Error('Choose a local destination for the history export.');
    fs.writeFileSync(target.fsPath, JSON.stringify(data, null, 2) + '\n', {flag: 'wx'});
    void vscode.window.showInformationMessage('NEX review history exported.');
    return true;
  }

  async function showHistory() {
    const preferences = config();
    const data = await history();
    const media = vscode.Uri.joinPath(context.extensionUri, 'media');
    const panel = vscode.window.createWebviewPanel('nex.review.history', 'NEX History: ' + data.symbol,
      vscode.ViewColumn.Beside, {enableScripts: true, localResourceRoots: [media]});
    const listener = panel.webview.onDidReceiveMessage(request => {
      if (request?.type === 'ready') {
        void panel.webview.postMessage({...data, comments: preferences.get(settings.comment, true) ? data.comments : [],
          bookmarks: preferences.get(settings.bookmark, true) ? data.bookmarks : []});
      }
    });
    panel.onDidDispose(() => listener.dispose());
    const style = panel.webview.asWebviewUri(vscode.Uri.joinPath(media, 'review-history.css'));
    const script = panel.webview.asWebviewUri(vscode.Uri.joinPath(media, 'review-history.js'));
    panel.webview.html = `<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta http-equiv="Content-Security-Policy" content="default-src 'none'; style-src ${panel.webview.cspSource}; script-src ${panel.webview.cspSource};">
<meta name="viewport" content="width=device-width, initial-scale=1">
<link rel="stylesheet" href="${style}">
<title>NEX Function History</title>
</head>
<body>
<h1 id="symbol"></h1>
<section>
  <h2>Git commits</h2>
  <p id="git-status"></p>
  <div id="commit" hidden>
    <label for="revisions">Commit</label>
    <input id="revisions" type="range" min="0" value="0" step="1">
    <span id="position"></span>
    <h3 id="subject"></h3>
    <p id="author"></p>
    <p><code id="hash"></code></p>
    <p id="body"></p>
    <ul id="linked-notes"></ul>
    <pre id="patch"></pre>
  </div>
</section>
<section>
  <h2>NEX changes</h2>
  <p id="graph-status"></p>
  <div id="changes"></div>
</section>
<script src="${script}" defer></script>
</body>
</html>`;
    return {git: data.git.entries.length, graph: data.graph.entries.length, failed: Boolean(data.git.failed || data.graph.failed)};
  }

  const annotations = vscode.workspace.createFileSystemWatcher('**/{comments,bookmarks}.json');
  context.subscriptions.push(refresh, annotations,
    annotations.onDidCreate(() => refresh.fire()), annotations.onDidChange(() => refresh.fire()),
    annotations.onDidDelete(() => refresh.fire()), vscode.window.onDidChangeActiveTextEditor(() => refresh.fire()),
    vscode.workspace.onDidChangeConfiguration(event => {if (event.affectsConfiguration('nex.review')) refresh.fire();}),
    vscode.window.registerTreeDataProvider('nex.review', tree),
    command('addComment', text => add('comment', text)),
    command('addBookmark', text => add('bookmark', text)),
    command('open', open), command('remove', remove),
    command('history', showHistory), command('export', exportHistory),
    command('toggleComments', () => toggle('comment')), command('toggleBookmarks', () => toggle('bookmark')));

  async function toggle(kind) {
    activeProject();
    const values = config();
    await values.update(settings[kind], !values.get(settings[kind], true), vscode.ConfigurationTarget.WorkspaceFolder);
  }
}

module.exports = {registerReview};
