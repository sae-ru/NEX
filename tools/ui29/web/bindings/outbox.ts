// Durable foreground delivery for browsers and Android WebView. No credentials in IndexedDB.
export type Edit = {target:string; expected:string; value:string};
type Change = Edit & {actor:string; operation:string};
type Pending = {scope:string; change:Change; state:"pending"|"conflict"|"denied"};
const STORE = "commands";
const key = (scope:string, id:string) => [scope,id];

function database():Promise<IDBDatabase> {
  return new Promise((resolve,reject) => {
    const request = indexedDB.open("nex.ui.outbox.v1",1);
    request.onupgradeneeded = () => {
      const store = request.result.createObjectStore(STORE, {keyPath:["scope","change.operation"]});
      store.createIndex("scope","scope");
      store.createIndex("target",["scope","change.target"], {unique:true});
    };
    request.onsuccess = () => resolve(request.result);
    request.onerror = () => reject(request.error);
    request.onblocked = () => reject(new Error("Queue upgrade blocked"));
  });
}

async function transaction<T>(work:(store:IDBObjectStore,finish:(v:T)=>void)=>void):Promise<T> {
  const db = await database();
  try {
    return await new Promise<T>((resolve,reject) => {
      const tx = db.transaction(STORE,"readwrite");
      let result:T;
      tx.oncomplete = () => resolve(result);
      tx.onabort = () => reject(tx.error ?? new Error("Queue transaction failed"));
      work(tx.objectStore(STORE), v => { result = v; });
    });
  } finally { db.close(); }
}

export function pending(scope:string) {
  return transaction<Pending[]>((store,finish) => {
    const request = store.index("scope").getAll(scope);
    request.onsuccess = () => finish(request.result);
  });
}

export function enqueue(scope:string, actor:string, edit:Edit) {
  return transaction<string>((store,finish) => {
    if (!globalThis.crypto?.randomUUID) { finish("storage"); return; }
    const operation = crypto.randomUUID();
    const request = store.index("target").get(key(scope,edit.target));
    request.onsuccess = () => {
      const prior:Pending|undefined = request.result;
      if (prior) {
        const {expected,value} = prior.change;
        finish(expected===edit.expected && value===edit.value ? prior.state : "busy");
        return;
      }
      const count = store.index("scope").count(scope);
      count.onsuccess = () => {
        if (count.result >= 128) { finish("full"); return; }
        const {target,expected,value} = edit;
        store.add({scope,change:{actor,target,expected,value,operation},state:"pending"});
        finish("pending");
      };
    };
  });
}

export function forget(scope:string, id:string) {
  return transaction<void>((store,finish) => {
    store.delete(key(scope,id));
    finish();
  });
}

export async function deliver(item:Pending, origin:string, actor:string, token:string, session:boolean, signal:AbortSignal) {
  const {scope, change} = item;
  if (change.actor !== actor || scope !== JSON.stringify([origin,actor]) || item.state !== "pending")
    return item.state;
  if (session && (origin !== location.origin || !/^[a-f0-9]{64}$/.test(token))) throw new Error("Invalid browser session");
  const response = await fetch(origin + "/api/change", {
    method:"POST", redirect:"error", credentials:session ? "same-origin" : "omit", cache:"no-store", signal,
    headers:{"Content-Type":"application/json", ...(session ? {"X-NEX-CSRF":token} : {Authorization:"Bearer " + token})},
    body:JSON.stringify(change)
  });
  if (response.status === 200) {
    const receipt = await response.json();
    if (receipt.operation !== change.operation || receipt.target !== change.target ||
        receipt.version !== String(BigInt(change.expected)+1n)) throw new Error("Receipt mismatch");
    await forget(scope,change.operation);
    return "accepted";
  }
  if (response.status === 401) return "login";
  if (response.status === 408 || response.status === 429 || response.status >= 500) return "pending";
  const status = response.status === 409 ? "conflict" : "denied";
  await transaction<void>((store,finish) => {
    const existing = store.get(key(scope,change.operation));
    existing.onsuccess = () => {
      if (existing.result) store.put({...existing.result, state:status});
      finish();
    };
  });
  return status;
}
