import assert from "node:assert/strict";
import {createRequire} from "node:module";
import {join} from "node:path";

export async function runBrowser({origin,site,users,probe,spki,renew,logout,rows}) {
  const {chromium}=createRequire(join(site,"package.json"))("@playwright/test");
  // Limit Chromium's self-signed test trust to the one ephemeral fixture key.
  const browser=await chromium.launch({executablePath:process.env.NEX_CHROME||undefined,
    args:spki?["--ignore-certificate-errors-spki-list="+spki]:[]});
  try {
    for (const {username,credentials} of users) {
      const writer=username==="writer";
      const context=await browser.newContext();
      const page=await context.newPage();
      page.setDefaultTimeout(15000);
      page.on("pageerror",e=>console.error(e.message));
      page.on("response",r=>{
        const path=new URL(r.url()).pathname;
        if (path==="/oidc/callback" && r.status()!==303) console.log("Callback status",r.status());
      });
      await page.goto(origin);
      assert.equal((await context.cookies(origin)).filter(c=>c.name.startsWith("__Host-nex-")||c.name.startsWith("nex-test-")).length,0);
      rows(0);
      await page.getByRole("button",{name:"Sign in"}).click();
      await page.locator("#username").fill(username);
      const pending=(await context.cookies(origin)).filter(c=>c.name.startsWith("__Host-nex-")||c.name.startsWith("nex-test-"));
      assert(pending.length===1&&pending[0].name.endsWith("-login")&&pending[0].httpOnly);
      rows(0);
      await page.locator("#password").fill(credentials[0].value);
      await page.locator("#kc-login").click();
      await page.getByRole("button",{name:"demo",exact:true}).click();
      rows(1);
      assert(!(await context.cookies(origin)).some(c=>c.name==="__Host-nex-login"||c.name==="nex-test-login"));
      const title=page.getByLabel("Title",{exact:true});
      const status=await page.evaluate(async()=>{
        const session=await (await fetch("/oidc/session")).json();
        const headers={"X-NEX-CSRF":session.csrf,"Content-Type":"application/json"};
        const info=await (await fetch("/api/session",{headers})).json();
        const body=JSON.stringify({actor:info.actor,operation:"test",target:"demo",expected:"1",value:"Changed"});
        const invalid=await fetch("/api/change",{method:"POST",body,headers:{"Content-Type":"application/json"}});
        return {code:invalid.status,headers,body,write:session.can_write};
      });
      assert.equal(status.code,403);
      assert.equal(status.write,writer);
      const session=(await context.cookies(origin)).find(c=>c.name.endsWith("nex-session")||c.name==="nex-test-session");
      assert(session?.httpOnly && session.sameSite==="Lax" && session.secure===Boolean(spki));
      const cookie=session.name+"="+session.value;
      assert.equal(await probe(origin+"/api/change",{method:"POST",body:status.body,
        headers:{...status.headers,Origin:"https://other.example",Cookie:cookie}}),403);
      if(writer) {
        await renew(cookie,status.headers);
        await title.fill("Saved");
        await page.getByRole("button",{name:"Save",exact:true}).click();
        await page.getByRole("cell",{name:"Saved",exact:true}).waitFor();
      } else {
        assert.equal(await title.count(),0);
        const code=await page.evaluate(async({headers,body})=>{
          return (await fetch("/api/change",{method:"POST",headers,body})).status;
        },status);
        assert.equal(code,403);
        await page.getByRole("cell",{name:"Sample",exact:true}).waitFor();
      }
      await logout(page,cookie,status.headers,writer);
      assert.equal(await probe(origin+"/oidc/session",{headers:{Cookie:cookie}}),401);
      await context.close();
    }
    console.log("Native Keycloak login, PKCE, write/read roles, CSRF and server logout passed");
  } finally {await browser.close();}
}
