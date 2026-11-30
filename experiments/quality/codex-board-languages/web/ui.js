import {openBoard} from './adapter.js';

const board = await openBoard();
let received = 0;
function render() {
  for (const lane of ['Queue', 'Doing']) {
    const section = document.getElementById(lane);
    const heading = document.createElement('h2');
    heading.textContent = lane;
    section.replaceChildren(heading);
    for (const row of board.rows().filter(row => row.lane === lane)) {
      const button = document.createElement('button');
      button.dataset.key = row.key;
      button.textContent = row.key + (row.pending ? ' pending' : ' saved');
      button.onclick = () => move(row.key);
      section.append(button);
    }
  }
  document.getElementById('received').textContent = String(received);
}
async function move(key) {
  board.move(key);
  const {lane, edition} = board.rows().find(row => row.key === key);
  render();
  const response = await fetch('/api/shift/' + key, {method: 'PUT', body: JSON.stringify({key, lane, edition})});
  if (response.status === 200) {
    board.receive(await response.json());
    received++;
    render();
  }
}
render();
