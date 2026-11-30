import assert from 'node:assert/strict';
import {readFile} from 'node:fs/promises';
import {resolve, extname} from 'node:path';
import {pathToFileURL} from 'node:url';

const [dist, modules, chrome] = process.argv.slice(2);
const {chromium} = await import(pathToFileURL(resolve(modules, 'playwright/index.mjs')));
const browser = await chromium.launch({executablePath: chrome, headless: true});
const results = [];
async function scenario(name, exercise) {
  const page = await browser.newPage();
  const held = new Map();
  const faults = [];
  page.on('pageerror', err => faults.push(err.message));
  try {
    await page.route('http://shift.test/**', async route => {
      const path = new URL(route.request().url()).pathname;
      if (path.startsWith('/api/shift/')) {
        const body = route.request().postDataJSON();
        assert.equal(route.request().method(), 'PUT');
        assert.equal(path, '/api/shift/' + body.key);
        held.set(body.key + '/' + body.edition, {route, body});
        return;
      }
      const file = path === '/' ? 'index.html' : path.slice(1);
      const mime = {'.js':'application/javascript','.html':'text/html','.css':'text/css'};
      await route.fulfill({contentType: mime[extname(file)] || 'application/octet-stream', body: await readFile(resolve(dist, file))});
    });
    await page.goto('http://shift.test/');
    const card = key => page.locator('button[data-key="' + key + '"]');
    async function click(key, edition) {
      await card(key).click({timeout: 4000});
      for (let spin=0; spin<200 && !held.has(key+'/'+edition); spin++) await new Promise(r=>setTimeout(r,10));
      assert.ok(held.has(key+'/'+edition), 'no request for '+key+'/'+edition);
    }
    let receipts = 0;
    async function answer(key, edition, lane) {
      const {route, body} = held.get(key+'/'+edition);
      await route.fulfill({json:{...body, lane}});
      await page.waitForFunction(n=>document.querySelector('#received')?.textContent===String(n), ++receipts, {timeout:4000});
    }
    async function expectCard(key, lane, state) {
      assert.equal(await card(key).evaluate(el=>el.closest('section').id),lane);
      assert.equal(await card(key).innerText(),key+' '+state);
    }
    await exercise(click, answer, expectCard);
    assert.deepEqual(faults, []);
    results.push({name,pass:true});
  } catch (err) {
    results.push({name,pass:false,detail:String(err.message),faults});
  } finally {await page.close();}
}
try {
  await scenario('late after newest was confirmed', async (click, answer, expect) => {
    await click('cut',1); await click('cut',2);
    await answer('cut',2,'Queue'); await expect('cut','Queue','saved');
    await answer('cut',1,'Doing'); await expect('cut','Queue','saved');
  });
  await scenario('late while newest pending and independent card normalizes', async (click, answer, expect) => {
    await click('pack',1); await click('cut',1); await click('pack',2);
    await answer('cut',1,'Queue'); await expect('cut','Queue','saved');
    await answer('pack',1,'Doing'); await expect('pack','Queue','pending');
    await answer('pack',2,'Doing'); await expect('pack','Doing','saved');
    await expect('cut','Queue','saved');
  });
} finally {await browser.close();}
console.log(JSON.stringify({browser:browser.version(),results}));
process.exitCode = results.every(row=>row.pass) ? 0 : 1;
