const assert = require('node:assert/strict');
const fs = require('node:fs');
const {chromium} = require(process.argv[2]);
const [origin, operation] = process.argv.slice(3);
const data = JSON.parse(fs.readFileSync(0, 'utf8'));

async function forms(browser, secret) {
  const uploader = await browser.newPage();
  await uploader.goto(origin + '/files/upload');
  await uploader.getByLabel('Files').setInputFiles({
    name: 'chrome-upload.txt', mimeType: 'text/plain', buffer: Buffer.from('Chrome form'),
  });
  const upload = uploader.waitForResponse(result =>
    result.request().method() === 'POST' && result.url() === origin + '/files/upload');
  await uploader.getByRole('button', {name: 'Upload', exact: true}).click();
  const sent = await upload;
  if (sent.status() !== 303) assert.fail('Upload ' + sent.status() + ' ' + await sent.text());
  await uploader.close();

  const manager = await browser.newPage();
  await manager.goto(origin + '/files/manage#' + secret);
  await manager.getByRole('heading', {name: 'Manage shared uploads'}).waitFor();
  await manager.getByText('chrome-upload.txt', {exact: true}).waitFor();
  assert.equal(new URL(manager.url()).hash, '');
  await manager.getByRole('button', {name: 'Remove listed files'}).click();
  await manager.getByText('No files to remove.').waitFor();
  await manager.close();
}

async function playback(browser, fixtures) {
  const page = await browser.newPage();
  await page.goto(origin + '/files');
  for (const fixture of fixtures) {
    const measurement = await page.evaluate(async ({kind, url}) => {
      const media = document.createElement(kind);
      const events = [];
      for (const name of ['playing', 'seeked'])
        media.addEventListener(name, () => events.push(name));
      const until = async predicate => {
        const stop = performance.now() + 8000;
        while (!predicate()) {
          if (media.error) throw new Error(media.error.message || 'Media error ' + media.error.code);
          if (performance.now() >= stop) throw new Error('Timed out at ' + media.currentTime);
          await new Promise(resolve => setTimeout(resolve, 50));
        }
      };
      media.controls = true;
      media.preload = 'metadata';
      media.muted = true;
      document.body.append(media);
      try {
        media.src = url;
        await until(() => Number.isFinite(media.duration));
        await media.play();
        await until(() => media.currentTime > 0.25 && events.includes('playing'));
        media.pause();
        media.currentTime = 5.0;
        await until(() => events.includes('seeked') && !media.seeking);
        const seek = media.currentTime;
        await media.play();
        await until(() => media.currentTime > 5.25);
        return {duration: media.duration, seek, resumed: media.currentTime,
          width: media.videoWidth ?? 0, height: media.videoHeight ?? 0};
      } finally {
        media.pause();
        media.removeAttribute('src');
        media.load();
        media.remove();
      }
    }, fixture);
    assert.ok(measurement.duration >= 7.9 && measurement.duration < 8.3, JSON.stringify(measurement));
    assert.ok(Math.abs(measurement.seek - 5) < 0.2 && measurement.resumed > 5.25);
    if (fixture.kind === 'video') {
      assert.equal(measurement.width, 320);
      assert.equal(measurement.height, 180);
    }
    console.log(fixture.original.toUpperCase(), JSON.stringify(measurement));
  }
  await page.close();
}

(async () => {
  const browser = await chromium.launch({
    headless: true,
    executablePath: process.env.NEX_TEST_CHROME || undefined,
    args: ['--autoplay-policy=no-user-gesture-required'],
  });
  try {
    if (operation === 'forms') await forms(browser, data);
    else {
      assert.equal(operation, 'playback');
      await playback(browser, data);
    }
  } finally {
    await browser.close();
  }
})().catch(error => {
  console.error(error);
  process.exitCode = 1;
});
