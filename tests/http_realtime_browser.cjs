const assert = require('node:assert/strict');
const {chromium} = require(process.argv[2]);
const origin = process.argv[3];
const tokens = JSON.parse(process.argv[4]);

async function signedIn(browser, user) {
  const context = await browser.newContext({
    httpCredentials: {username: user, password: tokens[user]},
  });
  const response = await context.request.get(origin + '/events/login', {
    headers: {Authorization: 'Basic ' + Buffer.from(user + ':' + tokens[user]).toString('base64')},
  });
  assert.equal(response.status(), 200);
  return context;
}

async function submit(page) {
  await page.getByLabel('Message', {exact: true}).fill('hello from Bob');
  const response = page.waitForResponse(result => result.url().endsWith('/events/publish'));
  await page.getByRole('button', {name: 'Publish', exact: true}).click();
  assert.equal((await response).status(), 202);
}

(async () => {
  const browser = await chromium.launch({
    headless: true,
    executablePath: process.env.NEX_TEST_CHROME || undefined,
  });
  try {
    const alice = await signedIn(browser, 'alice');
    const bob = await signedIn(browser, 'bob');
    const chart = await alice.newPage();
    const errors = [];
    chart.on('pageerror', error => errors.push(error.message));
    await chart.addInitScript(() => {
      const Native = window.EventSource;
      window.openStreams = 0;
      window.closedStreams = 0;
      window.EventSource = class extends Native {
        constructor(...args) {
          super(...args);
          this.addEventListener('open', () => ++window.openStreams);
        }
        close() {
          ++window.closedStreams;
          super.close();
        }
      };
    });
    await chart.goto(origin + '/');
    await chart.getByRole('img', {name: 'Events received'}).waitFor();
    await chart.waitForFunction(() => window.openStreams === 1);
    const form = await bob.newPage();
    await form.goto(origin + '/events');
    await submit(form);
    await chart.locator('output').filter({hasText: 'bob: hello from Bob'}).waitFor();
    const pixels = await chart.locator('canvas').evaluate(canvas =>
      canvas.getContext('2d').getImageData(0, 0, canvas.width, canvas.height).data.some(value => value !== 0));
    assert.equal(pixels, true);
    const toggle = chart.getByRole('switch', {name: 'Show chart'});
    await toggle.click();
    await chart.getByText('Chart hidden').waitFor();
    await chart.waitForFunction(() => window.closedStreams === 1);
    await toggle.click();
    await chart.getByRole('img', {name: 'Events received'}).waitFor();
    await chart.waitForFunction(() => window.openStreams === 2);
    const websocket = await chart.evaluate(async () => {
      const url = new URL('/events/live', location.href);
      url.protocol = 'ws:';
      const socket = new WebSocket(url);
      const messages = [];
      return new Promise((resolve, reject) => {
        socket.addEventListener('message', event => {
          messages.push(event.data);
          if (messages.length === 1) socket.send('from Chromium');
          else socket.close();
        });
        socket.addEventListener('error', reject);
        socket.addEventListener('close', () => resolve(messages));
      });
    });
    assert.deepEqual(websocket, ['joined:alice', 'from Chromium']);
    await form.goto(origin + '/events');
    await form.getByLabel('Unique job key').fill('browser-job');
    await form.getByLabel('Message to publish').fill('from background');
    const accepted = form.waitForResponse(result => result.url().endsWith('/events/jobs'));
    await form.getByRole('button', {name: 'Run in background'}).click();
    assert.equal((await accepted).status(), 202);
    await chart.locator('output').filter({hasText: 'bob: from background'}).waitFor();
    assert.deepEqual(errors, []);
    await alice.close();
    await bob.close();
  } finally {
    await browser.close();
  }
})().catch(error => { console.error(error); process.exitCode = 1; });
