export async function openBoard() {
  const py = await loadPyodide({indexURL: '/pyodide/'});
  for (const name of ['cards', 'receipts', 'board', 'app']) {
    const source = await (await fetch('/' + name + '.py')).text();
    py.FS.writeFile('/home/pyodide/' + name + '.py', source);
  }
  const app = py.pyimport('app');
  return {
    move(key) { app.move_card(key); },
    receive(reply) { app.receive(reply.key, reply.lane, reply.edition); },
    rows() { return JSON.parse(app.snapshot()); }
  };
}
