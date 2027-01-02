// Usage: node report.mjs /path/to/generated-web report.json output.pdf
import {readFile,writeFile} from "node:fs/promises";
import {createRequire} from "node:module";
import {resolve} from "node:path";

export async function printReport(browser, report, filename) {
  if (typeof report.title !== "string" || !Array.isArray(report.columns) || !report.columns.length ||
      !Array.isArray(report.rows) || report.rows.length > 5000 ||
      report.rows.some(r => !Array.isArray(r) || r.length !== report.columns.length) ||
      ![report.columns, ...report.rows].every(row => row.every(v => typeof v === "string")))
    throw new Error("Expected title, columns and rows of strings");
  const page = await browser.newPage({offline:true});
  try {
    await page.setContent('<!doctype html><meta charset=utf-8><style>body{font:12pt sans-serif}table{border-collapse:collapse;width:100%}td,th{border:1px solid #ccc;padding:6px;text-align:left}tr{break-inside:avoid}</style><h1></h1><table><thead></thead><tbody></tbody></table>');
    await page.evaluate(({title,columns,rows}) => {
      document.querySelector("h1").textContent = title;
      const add = (tag, row) => {
        const tr = document.createElement("tr");
        for (const value of row) {
          const element = document.createElement(tag);
          element.textContent = value;
          tr.append(element);
        }
        document.querySelector(tag === "th" ? "thead" : "tbody").append(tr);
      };
      add("th",columns);
      rows.forEach(r => add("td",r));
    },report);
    const pdf = await page.pdf({format:"A4",margin:{top:"15mm",right:"12mm",bottom:"15mm",left:"12mm"}});
    await writeFile(filename,pdf,{flag:"wx"});
  } finally { await page.close(); }
}

export function startBrowser(root) {
  const {chromium} = createRequire(resolve(root,"package.json"))("@playwright/test");
  return chromium.launch({executablePath: process.env.NEX_CHROME || undefined});
}

if (process.argv[1] && import.meta.url === (await import("node:url")).pathToFileURL(process.argv[1]).href) {
  const [, , root, input, output] = process.argv;
  const report = JSON.parse(await readFile(input,"utf8"));
  const browser = await startBrowser(root);
  try { await printReport(browser,report,output); } finally { await browser.close(); }
}
