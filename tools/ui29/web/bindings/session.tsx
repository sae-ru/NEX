import {useEffect, useRef, useState} from "react";
import {Button} from "antd";
import type {BrowserBindingProps as Props} from "../binding-contract.ts";

export function Session({attributes:{csrf,label},emit}:Props) {
  const send = useRef(emit);
  send.current = emit;
  const [failed,setFailed] = useState(false);
  useEffect(() => {
    if (csrf) return;
    const controller = new AbortController();
    void fetch("/oidc/session", {credentials:"same-origin",mode:"same-origin",redirect:"error",
      cache:"no-store",signal:controller.signal}).then(async response => {
        if (response.status === 401) return;
        if (!response.ok) throw new Error("Unavailable");
        const info = await response.json();
        if (typeof info.can_write !== "boolean" || !/^[0-9a-f]{64}$/.test(info.csrf)) throw new Error("Missing CSRF");
        if (!controller.signal.aborted) send.current("ready",JSON.stringify({csrf:info.csrf,can_write:info.can_write}));
      }).catch(() => { if (!controller.signal.aborted) setFailed(true); });
    return () => controller.abort();
  },[csrf]);
  async function activate() {
    if (!csrf) { location.assign("/oidc/login"); return; }
    try {
      const response = await fetch("/oidc/logout",{method:"POST",mode:"same-origin",
        credentials:"same-origin",redirect:"error",headers:{"X-NEX-CSRF":csrf}});
      if (response.ok || response.status === 401) send.current("logout","");
      else setFailed(true);
    } catch { setFailed(true); }
  }
  return <Button onClick={activate} danger={failed}>{label}</Button>;
}
