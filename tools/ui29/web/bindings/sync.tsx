import { useEffect, useRef, useState } from "react";
import type { BrowserBindingProps as Props } from "../binding-contract.ts";
import { configuredAPIOrigin } from "../net.ts";
import { enqueue, deliver, pending, forget } from "./outbox.ts";

const discard = {
  en:"Discard the local change?",ru:"Удалить локальную правку?",hy:"Ջնջե՞լ տեղային փոփոխությունը։"
};

export function Queue({attributes:{actor,token,intent,sequence,session},emit}:Props) {
  const send = useRef(emit);
  send.current = emit;
  const [retry,setRetry] = useState(0);
  const [blocked,setBlocked] = useState<{id:string;target:string;state:string}[]>([]);
  const origin = configuredAPIOrigin(document) ?? location.origin;
  const scope = JSON.stringify([origin,actor]);
  useEffect(() => {
    if (!actor || !token) return;
    let alive = true, running = false, delay = 2000;
    let timer:number|undefined;
    const stop = new AbortController();
    function report(value:string) { if (alive) send.current("status",value); }
    async function flush() {
      if (!alive || running) return;
      running = true;
      window.clearTimeout(timer);
      let again = false;
      try {
        for (const item of await pending(scope)) {
          if (!alive || item.state !== "pending") continue;
          if (!navigator.onLine) { report("offline"); again = true; break; }
          const timeout = new AbortController();
          const abort = () => timeout.abort();
          stop.signal.addEventListener("abort",abort,{once:true});
          const deadline = window.setTimeout(abort,10000);
          try {
            const status = await deliver(item,origin,actor,token,session === "true",timeout.signal);
            report(status);
            if (status === "login") break;
            if (status === "pending") { again = true; break; }
          } finally {
            window.clearTimeout(deadline);
            stop.signal.removeEventListener("abort",abort);
          }
        }
        const entries = await pending(scope);
        if (alive) setBlocked(entries.filter(e=>e.state !== "pending").map(e=>({
          id:e.change.operation,target:e.change.target,state:e.state
        })));
      } catch {
        report("retrying"); again = true;
      } finally {
        running = false;
        if (alive && again) {
          timer=window.setTimeout(flush,delay);
          delay = Math.min(60000,2*delay);
        }
      }
    }
    const online = () => { delay=2000; void flush(); };
    window.addEventListener("online", online);
    window.addEventListener("pageshow", online);
    void flush();
    return () => {
      alive=false;
      window.clearTimeout(timer);
      stop.abort();
      window.removeEventListener("online",online);
      window.removeEventListener("pageshow",online);
    };
  }, [actor,token,scope,origin,session,retry]);

  useEffect(() => {
    if (!actor || !token || !intent) return;
    let alive = true;
    void enqueue(scope,actor,JSON.parse(intent)).then(status=>{
      if (alive) {
        send.current("status",status);
        setRetry(n=>n+1);
      }
    }).catch(()=>{ if (alive) send.current("status","storage"); });
    return () => { alive=false; };
  },[scope,actor,token,intent,sequence,session]);
  return <aside className="nex-screen">
    {blocked.map(item=><button key={item.id} onClick={async()=>{
      const prompt = discard[document.documentElement.lang as keyof typeof discard] ?? discard.en;
      if (window.confirm(item.target + " · " + prompt)) {
        try { await forget(scope,item.id); } catch { send.current("status","storage"); return; }
        setRetry(n=>n+1);
        send.current("status","discarded");
      }
    }}>{item.target} · {item.state} ×</button>)}
  </aside>;
}
