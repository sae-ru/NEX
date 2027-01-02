import { useEffect, useRef, useState } from "react";
import type { BrowserBindingProps as Props } from "../binding-contract.ts";

type Sample = {label:string; amount:number};
type Marker = {id:string; lon:number; lat:number; label:string};
type Model = {tiles:string; lon:number; lat:number; zoom:string; markers:Marker[]};

export function Chart({attributes:{model,label}}:Props) {
  const div = useRef<HTMLDivElement>(null);
  const samples: Sample[] = JSON.parse(model);
  useEffect(() => {
    let cancelled = false;
    let release = () => {};
    void import("echarts").then(lib => {
      if (cancelled || !div.current) return;
      const chart = lib.init(div.current, undefined, {renderer:"svg"});
      chart.setOption({animation:false,xAxis:{type:"category",data:samples.map(s => s.label)},
        yAxis:{type:"value"},series:[{type:"bar",data:samples.map(s => s.amount)}]});
      const resize = new ResizeObserver(() => chart.resize());
      resize.observe(div.current);
      release = () => { resize.disconnect(); chart.dispose(); };
    }).catch(() => { /* the data table remains available */ });
    return () => { cancelled=true; release(); };
  }, [model]);
  return <figure><figcaption>{label}</figcaption>
    <div style={{height:260}} ref={div} aria-hidden="true" />
    <table aria-label={label}><tbody>{samples.map((s,i) =>
      <tr key={i}><th scope="row">{s.label}</th><td>{s.amount}</td></tr>)}</tbody></table>
  </figure>;
}

function position(p:{lon:number;lat:number}):[number,number] {
  if (!(Math.abs(p.lon)<=180 && Math.abs(p.lat)<=90)) throw new Error("Invalid coordinate");
  return [p.lon,p.lat];
}

export function LocalMap({attributes:{model},emit}: Props) {
  const div = useRef<HTMLDivElement>(null), send = useRef(emit);
  send.current = emit;
  const [failed,setFailed] = useState(false);
  const config: Model = JSON.parse(model);
  useEffect(() => {
    let closed = false;
    let release = () => {};
    setFailed(false);
    void Promise.all([import("maplibre-gl"),import("maplibre-gl/dist/maplibre-gl.css")]).then(([lib]) => {
      if (closed || !div.current) return;
      const {tiles,markers} = config;
      if (tiles && !/^\/[A-Za-z0-9_/-]+\/\{z\}\/\{x\}\/\{y\}\.(png|webp|jpg)$/.test(tiles))
        throw new Error("Expected a local raster tile template");
      const positions = markers.map(position);
      const map = new lib.Map({container:div.current,center:position(config),zoom:Number(config.zoom),
        transformRequest:url => {
          const resolved = new URL(url, location.href);
          if (resolved.origin !== location.origin) throw new Error("External map request");
          return {url:resolved.href, credentials:"same-origin"};
        },
        style:{version:8,sources:tiles ? {base:{type:"raster",tiles:[location.origin + tiles],tileSize:256}} : {},
          layers:tiles ? [{id:"base",type:"raster",source:"base"}] :
            [{id:"base",type:"background",paint:{"background-color":"#e3eef2"}}]}});
      release = () => map.remove();
      markers.forEach((m,i) => {
        const node = document.createElement("button");
        node.type = "button";
        node.textContent = m.label;
        node.onclick = () => send.current("select",m.id);
        new lib.Marker({element:node}).setLngLat(positions[i]).addTo(map);
      });
    }).catch(() => { if (!closed) setFailed(true); });
    return () => { closed=true; release(); };
  }, [model]);
  return <section><div hidden={failed} style={{height:320}} ref={div}/>
    <ul>{config.markers.map(m => <li key={m.id}>
      <button onClick={() => emit("select",m.id)}>{m.label}</button> ({m.lon}, {m.lat})
    </li>)}</ul>
  </section>;
}
