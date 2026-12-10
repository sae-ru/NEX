'use strict';

const vscode = acquireVsCodeApi();
const element = id => document.getElementById(id);
const set = (id, value) => {element(id).textContent = value;};

function showCommit(history, notes) {
  if (!history.entries.length) return;
  const slider = element('revisions');
  const last = history.entries.length - 1;
  const {subject, date, author, commit, patch, body} = history.entries[last - Number(slider.value)];
  set('position', (Number(slider.value) + 1) + ' / ' + history.entries.length);
  set('subject', subject);
  set('author', [date, author].filter(Boolean).join(' · '));
  set('hash', commit);
  set('body', body);
  const list = element('linked-notes');
  list.replaceChildren(...notes.filter(note => note.gitBase === commit).map(note => {
    const item = document.createElement('li');
    item.textContent = note.text;
    return item;
  }));
  const rows = document.createDocumentFragment();
  for (const line of patch.split('\n')) {
    const row = document.createElement('span');
    if (line.startsWith('@@')) row.className = 'range';
    else if (line.startsWith('+') && !line.startsWith('+++')) row.className = 'added';
    else if (line.startsWith('-') && !line.startsWith('---')) row.className = 'removed';
    row.textContent = line + '\n';
    rows.append(row);
  }
  element('patch').replaceChildren(rows);
}

window.addEventListener('message', event => {
  const {symbol, git, graph, comments, bookmarks} = event.data;
  const notes = [...comments, ...bookmarks];
  set('symbol', symbol);
  set('git-status', git.message || (git.truncated ? 'Showing the 40 newest commits for this function.' :
    git.entries.length ? '' : 'No Git commits for this function.'));
  element('commit').hidden = git.entries.length === 0;
  const slider = element('revisions');
  slider.max = String(Math.max(0, git.entries.length - 1));
  slider.value = slider.max;
  slider.disabled = git.entries.length < 2;
  slider.oninput = () => showCommit(git, notes);
  showCommit(git, notes);
  const status = graph.message || (graph.scanned ? 'Checked ' + graph.scanned + ' recent project changes.' :
    'No retained changes for this function.');
  set('graph-status', status + (graph.truncated ? ' Older changes are available with nex changes.' : ''));
  const changes = graph.entries.map(change => {
    const details = document.createElement('details');
    const summary = document.createElement('summary');
    summary.textContent = [change.created, change.action, change.actor].filter(Boolean).join(' · ');
    const revision = document.createElement('code');
    revision.textContent = change.revision;
    const note = document.createElement('p');
    note.textContent = change.note;
    details.append(summary, revision, note);
    return details;
  });
  element('changes').replaceChildren(...changes);
}, {once: true});

vscode.postMessage({type: 'ready'});
