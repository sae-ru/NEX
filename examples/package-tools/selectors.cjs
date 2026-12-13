"use strict";
const postcss = require("postcss");

if (postcss().version !== "8.5.30") throw new Error("expected PostCSS 8.5.30");
const source = JSON.parse(process.argv[2]);
if (typeof source !== "string") throw new TypeError("expected CSS text");
const selectors = [];
postcss.parse(source).walkRules(rule => selectors.push(...rule.selectors));
process.stdout.write(JSON.stringify(selectors));
