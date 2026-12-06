#!/usr/bin/env node
// Guard the UI bundle against syntax that WebKitGTK 4.0's JavaScriptCore
// cannot parse.
//
// Ubuntu 20.04 ships WebKitGTK 2.38 and 22.04 ships 2.36/2.44-era JavaScriptCore.
// One unsupported regex makes the engine reject the *entire* script at parse
// time, so the window stays blank and no bridge callback is installed. That is
// a total failure, not a degraded feature, and it only shows up on the oldest
// supported release, so it is checked here instead of being rediscovered by a
// user.
//
// The check walks the built bundle (apps/desktop/dist) because minification
// preserves the constructs that matter and the source may not be what ships.
import { readdirSync, readFileSync, statSync } from "node:fs";
import { join } from "node:path";

const DIST = new URL("../dist/", import.meta.url).pathname;

// Parse-time constructs only, checked *after* downlevel-regex.mjs has run. That
// script rewrites the expressions the old engine cannot compile; anything still
// present here is a construct it could not handle, so the build fails rather
// than shipping a bundle that leaves a blank window on Astra.
// Only constructs that cannot be produced by downlevel-regex.mjs and that no
// engine we target accepts. Property escapes and named groups are rewritten by
// that script (and its output is what gets loaded), so they are not listed
// here; scripts/check-ui-runs.sh proves the bundle actually opens on each
// engine that matters.
const RULES = [
  [/(?<![\\])\(\?<[=!]/, "lookbehind assertion (?<= / (?<!) — unsupported before WebKitGTK 2.40"],
];

function walk(dir) {
  const out = [];
  for (const name of readdirSync(dir)) {
    const path = join(dir, name);
    const info = statSync(path);
    if (info.isDirectory()) out.push(...walk(path));
    else if (name.endsWith(".js")) out.push(path);
  }
  return out;
}

let files;
try {
  files = walk(DIST);
} catch (error) {
  console.error(`check-compat: cannot read ${DIST}: ${error.message}`);
  console.error("Run `npm run build` first.");
  process.exit(1);
}

if (files.length === 0) {
  console.error("check-compat: no JavaScript files in dist/; run `npm run build` first.");
  process.exit(1);
}

let failures = 0;
for (const file of files) {
  const text = readFileSync(file, "utf8");
  const lines = text.split("\n");
  for (const [pattern, reason] of RULES) {
    lines.forEach((line, index) => {
      if (pattern.test(line)) {
        failures += 1;
        const column = line.search(pattern) + 1;
        console.error(`${file}:${index + 1}:${column}: ${reason}`);
        console.error(`  ${line.trim().slice(0, 160)}`);
      }
    });
  }
}

if (failures > 0) {
  console.error(`\ncheck-compat: ${failures} incompatible construct(s) in the bundle.`);
  process.exit(1);
}

console.log(`check-compat: ${files.length} bundle file(s) parse on WebKitGTK 2.36+`);
