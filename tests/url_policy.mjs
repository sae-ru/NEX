import assert from 'node:assert/strict';
import {pathToFileURL} from 'node:url';
const {safeViewURL, sameApplicationOrigin} = await import(pathToFileURL(process.argv[2]));
const mobile = new URL('capacitor://localhost/start');
const desktop = new URL('nex://app/index.html');
const web = new URL('https://example.test/start');
for (const value of ['/', '/active?filter=a#end', './item', '../item', '?a=1', '#end', 'assets/main.png', '']) {
  assert.equal(safeViewURL(value, 'href', mobile), value);
  assert.equal(safeViewURL(value, 'src', mobile), value);
  assert.equal(safeViewURL(value, 'href', web), value);
  assert.equal(safeViewURL(value, 'href', desktop), value);
  assert.equal(safeViewURL(value, 'src', desktop), value);
}
for (const base of [mobile, web, new URL('file:///tmp/index.html'), new URL('capacitor://evil/index'),
                    new URL('capacitor://user@localhost/'), new URL('capacitor://localhost:8080/')]) {
  for (const value of ['javascript:alert(1)', 'data:text/html,a', 'file:///tmp/private', 'blob:https://example.test/id',
                       'capacitor://localhost/active', 'capacitor://evil/active', ' \n/active', '/ac\tive']) {
    assert.throws(() => safeViewURL(value, 'href', base), e => e.code === 'E_UI');
  }
}
for (const value of ['//localhost/active', '//evil/active', '\\active'])
  assert.throws(() => safeViewURL(value, 'href', mobile), e => e.code === 'E_UI');
for (const value of ['/', './item', 'asset.png']) {
  assert.throws(() => safeViewURL(value, 'href', new URL('file:///private/index.html')), e => e.code === 'E_UI');
  assert.throws(() => safeViewURL('nex://app/active', 'href', desktop), e => e.code === 'E_UI');
  assert.throws(() => safeViewURL(value, 'href', new URL('capacitor://evil/')), e => e.code === 'E_UI');
}
for (const value of ['https://example.test/path', 'http://example.test/path', 'mailto:a@example.test', 'tel:123'])
  assert.equal(safeViewURL(value, 'href', mobile), value);
assert.throws(() => safeViewURL('mailto:a@example.test', 'src', mobile), e => e.code === 'E_UI');
assert(sameApplicationOrigin(new URL('/active', mobile), mobile));
assert(sameApplicationOrigin(new URL('/active', desktop), desktop));
assert(sameApplicationOrigin(new URL('/active', web), web));
for (const value of ['capacitor://evil/', 'file:///private', 'mailto:a@example.test', 'data:text/html,x',
                     'https://localhost/', 'capacitor://localhost:8080/', 'capacitor://a@localhost/'])
  assert.equal(sameApplicationOrigin(new URL(value), mobile), false, value);
assert.equal(sameApplicationOrigin(new URL('file:///a'), new URL('file:///b')), false);
console.log('URL policy passed: relative local mobile routes/assets; HTTP behavior; opaque-origin isolation; rejected schemes/authorities');
const {RequestRunner} = await import(new URL('../web/net.ts', import.meta.url));
let fetches = 0;
const request = {kind:'request',id:'one',method:'GET',path:'/api/tasks',body:'',token:'',action:'response',timeout_ms:1000n};
for (const base of ['capacitor://localhost/', 'file:///tmp/app.html', 'data:text/plain,x']) {
  const runner = new RequestRunner(() => assert.fail('unexpected delivery'), base, async () => {fetches++;throw Error('unexpected fetch');});
  runner.run([]);
  assert.throws(() => runner.run([request]), error => error.code === 'E_REQUEST');
}
assert.equal(fetches,0);
console.log('Network policy passed: offline origins cannot send API requests');

const {readFile} = await import('node:fs/promises');
const {runInNewContext} = await import('node:vm');
const deviceTemplate = await readFile(new URL('../mobile/device-bridge.js', import.meta.url), 'utf8');
const enabled = ['location.current','location.track','device.info','gpu.affine','gpu.matmul'];
const script = deviceTemplate.replace('/*NEX_ALLOWED*/[]', JSON.stringify(enabled));
const calls = [], events = [];
const fake = {Capacitor:{nativePromise:async (plugin,method,args)=>{
  calls.push({plugin,method,args});
  if (args.action === 'location.current') throw {code:'E_MOBILE_DENIED'};
  if (args.action === 'location.track') return new Promise(()=>{});
  return {value:'OK'};
}}};
fake.top = fake;
function context(origin) {
  return {window:fake, location:new URL(origin),document:{hidden:false},queueMicrotask,setTimeout,clearTimeout};
}
runInNewContext(script,context('https://nex.invalid/'));
assert.equal(fake.NexDevice,undefined);
runInNewContext(script,context('https://localhost/'));
globalThis.NexDevice = fake.NexDevice;
const host = new RequestRunner(() => assert.fail('unexpected HTTP reply'), mobile.href,
    async () => { throw Error('not an HTTP request'); }, undefined,
    (name,body) => events.push([name,body && JSON.parse(body)]));
const cmd = {kind:'mobile',id:'m1',method:'',path:'device.info',body:'',token:'',action:'',timeout_ms:0n};
const tick = () => new Promise(resolve=>setTimeout(resolve,4));
await tick();
assert.deepEqual(events.shift(),['mobile:ready','']);
for (const invalid of [{path:'camera.photo'}, {body:'a'.repeat(524289)}, {token:'bad'}, {id:'bad/id'}]) {
  assert.throws(()=>host.run([cmd,{...cmd,id:'m2',...invalid}]),e=>e.code==='E_REQUEST');
}
assert.equal(calls.length,0);
host.run([cmd,{...cmd,id:'m2',path:'location.current'}]);
await tick();
assert.equal(calls.length,2);
assert.deepEqual(events.shift(),['mobile:device.info',{id:'m1',code:'',data:'"OK"'}]);
assert.deepEqual(events.shift(),['mobile:location.current',{id:'m2',code:'E_MOBILE_DENIED',data:''}]);
host.run([{...cmd,path:'gpu.matmul',body:'{"rows":"2","inner":"1","cols":"1","left":[],"right":[3]}'}]);
await tick();
assert.equal(events.shift()[1].code,'E_MOBILE_RANGE');
assert.equal(calls.length,2);
host.run([{...cmd,path:'location.track',body:'1000'}]);
host.run([{...cmd,kind:'mobile_cancel',path:''}]);
await tick();
assert.equal(events.shift()[1].code,'E_MOBILE_CANCELLED');
assert.equal(calls.at(-1).method,'cancel');
host.close();
delete globalThis.NexDevice;
assert.equal(events.length,0);
console.log('Mobile actions passed: origin, manifest, atomic validation, typed replies, limits and cancellation');
