// Opt-in end-to-end test of the native server. Requires Node, Chrome, Docker and the NEX SDK.
// Usage: NEX_CHROME=... node tests/sdk29_keycloak.mjs /absolute/path/to/nex [--tls|--cluster]
import assert from "node:assert/strict";
import {execFileSync, spawn} from "node:child_process";
import {createHash, randomBytes, X509Certificate} from "node:crypto";
import {existsSync, mkdtempSync, readFileSync, rmSync, writeFileSync} from "node:fs";
import {request, createServer as httpsServer} from "node:https";
import {request as httpRequest} from "node:http";
import {createServer} from "node:net";
import {tmpdir} from "node:os";
import {join, resolve} from "node:path";
import {setTimeout as pause} from "node:timers/promises";
import {runBrowser} from "./sdk29_oidc.mjs";

const compiler = resolve(process.argv[2]);
const cluster = process.argv.includes("--cluster");
const tls = cluster || process.argv.includes("--tls");
const lifetime = 10;
const ready = process.argv.indexOf("--built");
const work = mkdtempSync(join(tmpdir(),"nex-oidc-"));
const app = ready < 0 ? join(work,"app") : resolve(process.argv[ready+1]);
const site = join(app,"www");
const scheme = tls ? "https" : "http";
const secret = () => randomBytes(32).toString("hex");
const image = "quay.io/keycloak/keycloak:26.5.6";
const users = ["writer","reader"].map((username,i) => ({
  id:"00000000-0000-4000-9000-00000000000"+(i+1), username,
  firstName:"Test", lastName:username, email:username+"@example.test", emailVerified:true,
  enabled:true, realmRoles:i ? [] : ["edit"],
  credentials:[{type:"password",value:secret(),temporary:false}]
}));

function run(exe,args,cwd=work,extra={}) {
  const result = execFileSync(exe,args,{cwd,timeout:300000,encoding:"utf8",maxBuffer:10*1024*1024,
    env:{...process.env,NEX_PYTHON:join(work,"python-missing"),...extra},stdio:["ignore","pipe","pipe"]});
  return result.trim();
}
function file(name,data,mode=0o600) {
  const path = join(work,name);
  writeFileSync(path,data,{mode});
  return path;
}
function build() {
  run(compiler,["ui","oidc","--directory",app]);
  assert(!existsSync(join(app,"gateway.py")) && !existsSync(join(app,"requirements.txt")));
  run(compiler,["build","server.nex","--target","server","--profile","release","-o",join(app,"native")],app);
  run(compiler,["build","provision.nex","-o",join(app,"setup")],app);
  run(compiler,["web","main.nex","--directory",site],app);
  run("npm",["ci","--ignore-scripts","--no-audit","--no-fund"],site);
  run("npm",["run","build"],site);
}
async function freePort() {
  const socket=createServer();
  await new Promise((ok,fail)=>socket.once("error",fail).listen(0,"127.0.0.1",ok));
  const port=socket.address().port;
  await new Promise(ok=>socket.close(ok));
  return port;
}
async function waitFor(probe, child, label) {
  for (let i=0;i<100;i++) {
    if (child && child.exitCode !== null) throw new Error(label+" exited");
    try {if (await probe()) return;} catch {}
    await pause(700);
  }
  throw new Error(label+" did not start");
}

let container, postgres;
const servers=[], proxies=[];
const docker=(...args)=>run("docker",args);
const sql=statement=>docker("exec",postgres,"psql","-U","postgres","-XqAt","-v","ON_ERROR_STOP=1","-c",statement);
const stop=async child=>{
  if(!child||child.exitCode!==null||child.signalCode!==null)return;
  const done=new Promise(ok=>child.once("exit",ok));
  child.kill();
  await Promise.race([done,pause(4000,undefined,{ref:false})]);
  if(child.exitCode===null && child.signalCode===null)child.kill("SIGKILL");
};
const listen=async(proxy,port)=>{
  proxies.push(proxy);
  await new Promise((ok,fail)=>proxy.once("error",fail).listen(port,"127.0.0.1",ok));
};
let releaseToken;

try {
  if (ready < 0) build();
  const port=await freePort();
  const origin=scheme+"://127.0.0.1:"+port;
  const clientSecret=secret();
  const realm=file("nex-realm.json", JSON.stringify({
    accessTokenLifespan:lifetime,revokeRefreshToken:true,refreshTokenMaxReuse:0,
    realm:"nex",enabled:true,sslRequired:tls?"all":"none",roles:{realm:[{name:"edit"}]},
    clients:[{clientId:"nex-app",enabled:true,secret:clientSecret,publicClient:false,standardFlowEnabled:true,
      directAccessGrantsEnabled:false,redirectUris:[origin+"/oidc/callback"],
      attributes:{"pkce.code.challenge.method":"S256"},
      protocolMappers:[{name:"permissions",protocol:"openid-connect",protocolMapper:"oidc-usermodel-realm-role-mapper",
        config:{"claim.name":"nex_roles",multivalued:"true","jsonType.label":"String",
          "id.token.claim":"true","access.token.claim":"false"}}]}],
    users
  }),0o644);
  const publish=tls?"8443":"8080";
  const volume=(source,target)=>["--mount","type=bind,source="+source+",target="+target+",readonly"];
  const mounts=volume(realm,"/opt/keycloak/data/import/nex-realm.json");
  const kc=["start-dev","--import-realm"];
  const serverFlags=[];
  let cert, spki, tlsOptions;
  if (tls) {
    cert=join(work,"site.crt");
    const key=join(work,"site.key");
    run("openssl",["req","-x509","-newkey","rsa:2048","-nodes","-days","1","-subj","/CN=127.0.0.1",
      "-addext","subjectAltName=IP:127.0.0.1","-keyout",key,"-out",cert]);
    // The only readable copy is in this process's private temporary directory.
    const copy=file("fixture.key",readFileSync(key),0o644);
    mounts.push(...volume(cert,"/opt/keycloak/conf/test.crt"),...volume(copy,"/opt/keycloak/conf/test.key"));
    kc.push("--https-certificate-file=/opt/keycloak/conf/test.crt","--https-certificate-key-file=/opt/keycloak/conf/test.key");
    tlsOptions={key:readFileSync(key),cert:readFileSync(cert)};
    if(!cluster)serverFlags.push("--cert",cert,"--key",key);
    spki=createHash("sha256").update(new X509Certificate(readFileSync(cert)).publicKey.export(
      {format:"der",type:"spki"})).digest("base64");
  }
  const publicPort=cluster?await freePort():null;
  if(cluster)kc.push("--hostname","https://127.0.0.1:"+publicPort);
  container=docker("run","--rm","-d","-p","127.0.0.1::"+publish,...mounts,image,...kc);
  const idpPort=Number(docker("port",container,publish+"/tcp").split(":").at(-1));
  const issuer=scheme+"://127.0.0.1:"+(publicPort||idpPort)+"/realms/nex";
  let exchanges=0, onToken;
  if(cluster){
    // Test-only relay. Count token endpoint responses without observing their
    // contents. Hold one response so that logout races a completed rotation.
    await listen(httpsServer(tlsOptions,(req,res)=>{
      const dest=request({hostname:"127.0.0.1",port:idpPort,ca:tlsOptions.cert,
        path:req.url,method:req.method,headers:req.headers},up=>{
        const deliver=()=>{res.writeHead(up.statusCode,up.headers); up.pipe(res);};
        if(req.method==="POST"&&req.url.endsWith("/protocol/openid-connect/token")){
          exchanges++;
          if(onToken){releaseToken=deliver; onToken(); onToken=undefined;return;}
        }
        deliver();
      });
      dest.on("error",()=>{res.writeHead(502);res.end();});
      req.pipe(dest);
    }),publicPort);
  }
  async function probe(url,options={}) {
    if(!tls) return (await fetch(url,{...options,redirect:"manual",signal:AbortSignal.timeout(2000)})).status;
    return new Promise((ok,fail)=>{
      const req=request(url,{...options,ca:readFileSync(cert),timeout:18000},res=>{
        res.resume(); ok(res.statusCode);
      });
      req.on("error",fail).on("timeout",()=>req.destroy()).end(options.body);
    });
  }
  await waitFor(async()=>await probe(issuer+"/.well-known/openid-configuration")===200,null,"Keycloak");
  console.log("Keycloak HTTPS="+tls+" discovery ready");
  const auth=join(work,"auth.json"), db=join(work,"test.sqlite");
  const operator=JSON.parse(run(compiler,["token","--user","operator","--auth",auth,"--json"])).token;
  const provision=join(app,"setup"), executable=join(app,"native");
  for(const {id} of users) {
    const principal="oidc-"+createHash("sha256").update(JSON.stringify([issuer,id])).digest("hex");
    run(provision,[],work,{NEX_DATABASE:db,NEX_STORAGE_OWNER:principal,PATH:join(work,"empty")});
  }
  const config=JSON.parse(readFileSync(join(app,"oidc.example.json"),"utf8"));
  Object.assign(config,{issuer,origin,client_id:"nex-app",client_secret_file:file("client.secret",clientSecret),
                        loopback_test:!tls,ca_file:cert});
  const ports=[], visits=[];
  if(cluster) {
    const password=secret();
    postgres=run("docker",["run","--rm","-d","-p","127.0.0.1::5432","-e","POSTGRES_PASSWORD",
                           "postgres:16-alpine"],work,{POSTGRES_PASSWORD:password});
    const pgPort=Number(docker("port",postgres,"5432/tcp").split(":").at(-1));
    await waitFor(async()=>docker("exec",postgres,"pg_isready","-h","127.0.0.1","-U","postgres").includes("accepting"),null,"PostgreSQL");
    sql(readFileSync(join(app,"oidc-postgres.sql"),"utf8"));
    config.session_store={driver:"postgres",key_file:file("session.key",randomBytes(32)),
       dsn_file:file("session.dsn","host=127.0.0.1 port="+pgPort+" user=postgres password="+password+" sslmode=disable")};
    // One TLS origin, two independent application processes. Neither routing
    // nor the load balancer persist any user identity or provider credentials.
    let sequence=0;
    await listen(httpsServer(tlsOptions,(req,res)=>{
      const path=new URL(req.url,origin).pathname;
      const route={"/oidc/login":0,"/oidc/callback":1,"/oidc/logout":0,"/api/page":1,"/api/change":0};
      const index=Number(req.headers["x-fixture-node"]??route[path]??(sequence++%2));
      delete req.headers["x-fixture-node"];
      visits.push([path,index]);
      const dest=httpRequest({hostname:"127.0.0.1",port:ports[index],method:req.method,
        path:req.url,headers:req.headers,agent:false},up=>{res.writeHead(up.statusCode,up.headers);up.pipe(res);});
      dest.on("error",()=>{res.writeHead(502);res.end();});
      req.pipe(dest);
    }),port);
  }
  const path=file("oidc.json",JSON.stringify(config));
  const environment={PATH:join(work,"empty"),NEX_PYTHON:join(work,"absent")};
  if(process.env.SystemRoot)environment.SystemRoot=process.env.SystemRoot;
  if(cluster && process.env.NEX_LIBPQ_PATH)environment.NEX_LIBPQ_PATH=process.env.NEX_LIBPQ_PATH;
  async function start(index){
    const local=cluster?await freePort():port;
    ports[index]=local;
    const args=["--auth",auth,"--database",db,"--port",String(local),"--static",join(site,"dist"),
                "--oidc",path,...serverFlags];
    const child=spawn(executable,args,{cwd:work,env:environment,stdio:["ignore","ignore","inherit"]});
    servers[index]=child;
    await waitFor(async()=>await probe(origin+"/health",{headers:{"X-Fixture-Node":index}})===200,child,"NEX "+index);
  }
  await start(0);
  if(cluster)await start(1);
  assert.equal(await probe(origin+"/api/session",{headers:{Authorization:"Bearer "+operator}}),401);
  const nodeProbe=(index,Cookie,headers={})=>probe(origin+"/api/session",
         {headers:{Cookie,...headers,"X-Fixture-Node":index}});
  const rows=expected=>{
    if(cluster)assert.equal(Number(sql("SELECT count(*) FROM public.nex_oidc_sessions_v1")),expected);
  };
  // Guests, pending logins and declined callbacks must never reserve a row.
  assert.equal(await probe(origin+"/oidc/session"),401);
  rows(0);
  assert.equal(await probe(origin+"/oidc/login"),302);
  rows(0);
  assert.equal(await probe(origin+"/oidc/callback?error=access_denied"),401);
  rows(0);
  const renew=async(cookie,headers)=>{
    if(cluster){
      assert(visits.some(([path,index])=>path==="/oidc/login"&&index===0));
      assert(visits.some(([path,index])=>path==="/oidc/callback"&&index===1));
      rows(1);
      assert.equal(sql("SELECT count(*) FROM public.nex_oidc_sessions_v1 WHERE handle LIKE 's%' AND payload ~ '^[A-Za-z0-9_-]+$'"),"1");
      await stop(servers[1]);
      await start(1);
      assert.equal(await nodeProbe(1,cookie,headers),200);
      console.log("Login A, callback B, session after restarting B passed");
    }
    const before=exchanges;
    for(let iteration=1;iteration<=(cluster?2:1);iteration++){
      await pause((lifetime+1)*1000);
      const results=await Promise.all(Array.from({length:8},(_,i)=>nodeProbe(cluster?i%2:0,cookie,headers)));
      assert(results.every(code=>code===200),"Concurrent /api/session responses: "+results.join(","));
      if(cluster){
        assert.equal(exchanges,before+iteration);
        assert.equal(Number(sql("SELECT revision FROM public.nex_oidc_sessions_v1 WHERE handle LIKE 's%'")),iteration*2);
      }
      console.log("Rotation "+iteration+": all 8 requests accepted after original expiry");
    }
    if(cluster){
      sql("ALTER TABLE public.nex_oidc_sessions_v1 RENAME TO unavailable");
      try {assert.equal(await nodeProbe(0,cookie,headers),503);}
      finally {sql("ALTER TABLE public.unavailable RENAME TO nex_oidc_sessions_v1");}
      assert.equal(await nodeProbe(1,cookie,headers),200);
      console.log("Store unavailable -> 503, then recovery on B passed");
    }
  };
  const logout=async(page,cookie,headers,writer)=>{
    let race;
    if(cluster&&!writer){
      await pause((lifetime+1)*1000);
      const gate=new Promise(ok=>{onToken=ok;});
      race=nodeProbe(1,cookie,headers);
      await Promise.race([gate,pause(8000,undefined,{ref:false}).then(()=>{throw Error("No rotation in flight");})]);
    }
    try{
      await page.getByRole("button",{name:"Sign out"}).click();
      await page.getByRole("button",{name:"Sign in"}).waitFor();
    }finally{
      if(releaseToken){releaseToken(); releaseToken=undefined;}
    }
    if(race)assert.equal(await race,401);
    for(let i=0;i<servers.length;i++)assert.equal(await nodeProbe(i,cookie,headers),401);
    rows(0);
    if(race)console.log("Logout on A concurrent with refresh on B passed, no session resurrection");
  };
  await runBrowser({origin,site,users,probe,spki,renew,logout,rows});
  if(cluster)console.log("Session rows: guest 0, pending 0, declined 0, verified 1, logout 0");
} finally {
  if(releaseToken)releaseToken();
  for(const proxy of proxies){proxy.close();proxy.closeAllConnections();}
  await Promise.all(servers.map(stop));
  for(const id of [postgres,container])if(id)run("docker",["rm","-f",id]);
  rmSync(work,{force:true,recursive:true});
}
