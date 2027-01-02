import { useContext, useEffect, useRef, useState, createContext } from "react";
import { Button, ConfigProvider, Form, Input, Select, Table } from "antd";
import en from "antd/locale/en_US";
import hy from "antd/locale/hy_AM";
import ru from "antd/locale/ru_RU";
import { configuredAPIOrigin } from "../net.ts";
import type { BrowserBindingProps as Props } from "../binding-contract.ts";

const languages = {en, hy, ru};
const messages = {
  en: ["Filter", "Required", "Too long", "Draft storage unavailable"],
  hy: ["Զտել", "Պարտադիր է", "Չափազանց երկար է", "Սևագիրը չի պահպանվել"],
  ru: ["Фильтр", "Обязательное поле", "Слишком длинное значение", "Черновик не сохранён"]
};
const Translation = createContext(messages.en);
type Language = keyof typeof languages;
function supported(value: string | null): value is Language {
  return value !== null && Object.hasOwn(languages, value);
}

export function Locale({attributes: a, emit, children}: Props) {
  const selected = supported(a.locale) ? a.locale : "en";
  const key = a.preference && "nex.language." + a.preference;
  const emitRef = useRef(emit);
  emitRef.current = emit;
  useEffect(() => {
    if (!key) return;
    let saved: string | null = null;
    try { saved = localStorage.getItem(key); } catch { return; }
    if (supported(saved)) emitRef.current("change", saved);
  }, [key]);
  useEffect(() => { document.documentElement.lang = selected; }, [selected]);
  return <ConfigProvider locale={languages[selected]}>
    <Translation.Provider value={messages[selected]}>
      <Select aria-label="Language" className="nex-screen" value={selected}
        options={[{value:"en",label:"English"}, {value:"ru",label:"Русский"}, {value:"hy",label:"Հայերեն"}]}
        onChange={(value: Language) => {
          if (key) try { localStorage.setItem(key, value); } catch { /* session only */ }
          emit("change", value);
        }} />
      {children}
    </Translation.Provider>
  </ConfigProvider>;
}

type Row = {id: string; cells: string[]};
type GridModel = {headers: string[]; rows: Row[]; total: string;
  page: {index: string; size: string; filter: string}};
function positive(value: string, maximum = Number.MAX_SAFE_INTEGER) {
  const n = Number(value);
  if (!Number.isSafeInteger(n) || n < 1 || n > maximum) throw new Error("Invalid grid bounds");
  return n;
}

export function Grid({attributes, emit}: Props) {
  const {headers, rows, page, total}: GridModel = JSON.parse(attributes.model);
  const current = positive(page.index, 1000000), size = positive(page.size, 100);
  const labels = useContext(Translation);
  const [filter, setFilter] = useState(page.filter);
  useEffect(() => { setFilter(page.filter); }, [page.filter]);
  if (rows.length > size || rows.some(r => r.cells.length !== headers.length) ||
      new Set(rows.map(r => r.id)).size !== rows.length) throw new Error("Invalid table rows");
  function request(index: number, query: string) {
    emit("page", JSON.stringify({index:String(index),size:page.size,filter:query}));
  }
  return <section className="nex-grid">
    <Input.Search className="nex-screen" aria-label={labels[0]} value={filter} maxLength={120}
      onChange={e => setFilter(e.target.value)} onSearch={value => request(1, value)} />
    <Table<Row> rowKey="id" dataSource={rows}
      columns={headers.map((title,i) => ({title,key:String(i),render:(_,row) => i === 0 ?
        <Button type="link" onClick={() => emit("select", row.id)}>{row.cells[0]}</Button> : row.cells[i]}))}
      pagination={{current, pageSize:size, total:total === "0" ? 0 : positive(total), showSizeChanger:false,
        onChange:index => request(index, page.filter)}} />
  </section>;
}

type Field = {id:string; label:string; initial:string; required:boolean; limit:string};
type EditorModel = {fields:Field[]; submit:string; draft:string};
export function Editor(props:Props) {
  const {draft,fields}:EditorModel = JSON.parse(props.attributes.model);
  return <Draft key={JSON.stringify([draft,fields.map(f => [f.id,f.initial])])} {...props} />;
}

function Draft({attributes,emit}: Props) {
  const {fields,submit,draft}: EditorModel = JSON.parse(attributes.model);
  const key = draft && "nex.draft." + JSON.stringify([configuredAPIOrigin(document) ?? location.origin,draft]);
  const labels = useContext(Translation);
  const [failed, setFailed] = useState(false);
  if (fields.length > 64 || new Set(fields.map(f => f.id)).size !== fields.length ||
      fields.some(f => !/^[a-z][a-z0-9_-]{0,62}$/.test(f.id) || f.id === "constructor" || f.id === "prototype"))
    throw new Error("Invalid form schema");
  const [initial] = useState(() => {
    let saved: Record<string,unknown> = {};
    try { if (key) saved = JSON.parse(sessionStorage.getItem(key) ?? "{}") ?? {}; } catch { /* restored defaults */ }
    return Object.fromEntries(fields.map(f => [f.id, Object.hasOwn(saved,f.id) &&
      typeof saved[f.id] === "string" ? saved[f.id] : f.initial]));
  });
  const [form] = Form.useForm();
  useEffect(() => {
    const invalid = form.getFieldsError().filter(f => f.errors.length).map(f => f.name);
    if (invalid.length) void form.validateFields(invalid).catch(() => {});
  }, [form,labels]);
  return <Form form={form} layout="vertical" initialValues={initial} onValuesChange={(_,values) => {
    if (key) try { sessionStorage.setItem(key, JSON.stringify(values)); setFailed(false); }
    catch { setFailed(true); }
  }} onFinish={values => {
    emit("submit", JSON.stringify(fields.map(f => ({id:f.id,value:values[f.id] ?? ""}))));
  }}>
    {fields.map(f => <Form.Item key={f.id} name={f.id} label={f.label} rules={[
      {required:f.required, whitespace:true, message:labels[1]},
      {validator:(_,v:string) => Array.from(v ?? "").length <= positive(f.limit,8192) ?
        Promise.resolve() : Promise.reject(new Error(labels[2]))}
    ]}><Input autoComplete="off" /></Form.Item>)}
    {failed && <div role="alert">{labels[3]}</div>}
    <Button type="primary" htmlType="submit">{submit}</Button>
  </Form>;
}

export function Print({children}: Props) {
  return <Button className="nex-screen" onClick={() => window.print()}>{children}</Button>;
}
