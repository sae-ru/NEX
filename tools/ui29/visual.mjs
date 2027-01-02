// Use a disposable starter store. The test changes the demo record.
import {mkdir,readFile,writeFile} from "node:fs/promises";
import {join} from "node:path";
import assert from "node:assert/strict";
import {startBrowser,printReport} from "./report.mjs";

const [, , root, base, output, baseline] = process.argv;
const token = process.env.NEX_UI_TOKEN;
assert(token && /^http:\/\/127\.0\.0\.1:\d+$/.test(base), "Test requires a temporary loopback server and token");
await mkdir(output);
const browser = await startBrowser(root);
try {
  const context = await browser.newContext({viewport:{width:1220,height:820},reducedMotion:"reduce",locale:"en-US"});
  const page = await context.newPage();
  page.setDefaultTimeout(10000);
  const errors = [];
  page.on("pageerror",e => { errors.push(e.message); console.error(e.message); });
  const button = name => page.getByRole("button",{name,exact:true});
  async function picture(name) {
    await page.mouse.move(0,0);
    await page.evaluate(async () => {
      await document.fonts.ready;
      if(document.activeElement instanceof HTMLElement) document.activeElement.blur();
    });
    // Wait for Ant's portal to leave the document after a language selection.
    await page.locator(".ant-select-dropdown:visible").first().waitFor({state:"hidden"});
    await page.evaluate(() => new Promise(done => requestAnimationFrame(() => requestAnimationFrame(done))));
    const png = await page.screenshot({animations:"disabled",caret:"hide",fullPage:true});
    await writeFile(join(output,name+".png"),png,{flag:"wx"});
    if (baseline) assert(png.equals(await readFile(join(baseline,name+".png"))),name+" changed");
    assert(await page.evaluate(() => document.documentElement.scrollWidth <= innerWidth),name+" overflows");
  }
  async function login(label) {
    await page.getByLabel("Token").fill(token);
    await button(label).click();
    await button("demo").waitFor();
  }
  await page.goto(base);
  await login("Sign in");
  await page.getByLabel("Filter").fill("demo");
  await page.getByLabel("Filter").press("Enter");
  await button("archive").waitFor({state:"detached"});
  await button("demo").click();
  await page.getByLabel("Title",{exact:true}).fill("");
  await button("Save").click();
  await page.getByText("Required",{exact:true}).waitFor();
  await page.getByLabel("Title",{exact:true}).fill("Offline edit");
  await page.locator(".ant-select").first().click();
  await page.locator('.ant-select-item-option[title="Русский"]').click();
  await button("Сохранить").waitFor();
  await page.reload();
  await login("Войти");
  await button("demo").click();
  const title = page.getByLabel("Название",{exact:true});
  assert.equal(await title.inputValue(),"Offline edit");
  await picture("editor-ru");
  await context.setOffline(true);
  await button("Сохранить").click();
  await page.getByText("Сохранено на устройстве",{exact:true}).waitFor();
  const snapshot = await context.storageState({indexedDB:true});
  assert(!JSON.stringify(snapshot).includes(token));
  assert(JSON.stringify(snapshot).includes("Offline edit"));
  await context.setOffline(false);
  await page.getByText("Принято",{exact:true}).waitFor();
  await page.getByRole("cell",{name:"Offline edit",exact:true}).waitFor();
  await page.setViewportSize({width:390,height:840});
  await picture("mobile-ru");
  await page.setViewportSize({width:1220,height:820});
  await page.getByRole("link",{name:"Обзор"}).click();
  await page.locator("figure svg").first().waitFor();
  await page.locator(".maplibregl-canvas").waitFor();
  await page.locator(".maplibregl-marker").waitFor();
  await picture("overview");
  await page.goBack();
  await button("demo").waitFor();
  await page.locator(".ant-select").first().click();
  await page.locator('.ant-select-item-option[title="Հայերեն"]').click();
  await button("Ելք").waitFor();
  await picture("records-hy");
  await page.emulateMedia({media:"print"});
  assert(!await page.locator("nav").isVisible());
  assert(await page.locator(".ant-table").isVisible());
  const pdf = join(output,"report.pdf");
  await printReport(browser,{title:"Records",columns:["ID","Название"],rows:[["demo","Տվյալներ"]]},pdf);
  assert((await readFile(pdf)).subarray(0,5).equals(Buffer.from("%PDF-")));
  assert.deepEqual(errors,[]);
  console.log("Visual, localization, offline replay, navigation, map, chart, print and PDF passed");
} finally { await browser.close(); }
