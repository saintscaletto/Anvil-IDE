#!/usr/bin/env node
// Rewrite regular expressions the oldest supported engine cannot parse.
//
// The UI must run on WebKitGTK 2.18 (Astra Linux 2.12), whose JavaScriptCore
// predates Unicode property escapes (\p{L}), named capture groups (?<tag>) and
// the dotAll flag. Monaco uses all three in its own source, and one
// unsupported construct makes the engine reject the whole bundle.
//
// This runs after Vite and rewrites only the affected expressions, using a
// real JavaScript parser (acorn) rather than text substitution: the result must
// stay valid on a modern engine, where the original expression is still tried
// first, so behaviour on Ubuntu is unchanged.
//
//   /x/u                        -> __anvilRe("x", "u")     (literal)
//   new RegExp("x", "gu")       -> __anvilRe("x", "gu")
//
// __anvilRe() tries the original pattern and only on failure falls back to a
// downlevelled one, emulating .groups for named capture groups.
import { readFileSync, writeFileSync } from "node:fs";
import { join } from "node:path";
import * as acorn from "acorn";
import { walk } from "./walk.mjs";

const DIST = new URL("../dist/", import.meta.url).pathname;
const TARGET = join(DIST, "assets", "index.js");

const UNSUPPORTED = /\\[pP]\{|\(\?<[A-Za-z_$]/;

const HELPER = String.raw`
function __anvilRe(pattern, flags) {
  try {
    return new RegExp(pattern, flags);
  } catch (error) {
    if (!(error instanceof SyntaxError)) throw error;
  }
  var names = [];
  var stripped = "";
  var inClass = false;
  var captures = 0;
  for (var i = 0; i < pattern.length; i++) {
    var ch = pattern.charAt(i);
    if (ch === "\\") {
      stripped += pattern.slice(i, i + 2);
      i++;
      continue;
    }
    if (inClass) {
      if (ch === "]") inClass = false;
      stripped += ch;
      continue;
    }
    if (ch === "[") {
      inClass = true;
      stripped += ch;
      continue;
    }
    if (ch === "(") {
      if (pattern.charAt(i + 1) !== "?") {
        captures++;
      } else if (pattern.charAt(i + 2) === "<" && pattern.charAt(i + 3) !== "=" && pattern.charAt(i + 3) !== "!") {
        var end = pattern.indexOf(">", i + 3);
        if (end > 0) {
          captures++;
          names.push([pattern.slice(i + 3, end), captures]);
          stripped += "(";
          i = end;
          continue;
        }
      }
    }
    stripped += ch;
  }
  stripped = __anvilProps(stripped);
  var re = new RegExp(stripped, flags);
  if (names.length > 0) {
    var original = re.exec;
    re.exec = function (input) {
      var match = original.call(this, input);
      if (match) {
        match.groups = {};
        for (var n = 0; n < names.length; n++) match.groups[names[n][0]] = match[names[n][1]];
      }
      return match;
    };
  }
  return re;
}
function __anvilProps(pattern) {
  // Approximate Unicode property classes with explicit ranges. This is used only
  // where the engine cannot understand the property escapes at all; it covers
  // Latin, Greek and Cyrillic, which is what the interface and C/C++ sources
  // need for word and identifier boundaries.
  var letter = "A-Za-z\\u00AA\\u00B5\\u00BA\\u00C0-\\u00D6\\u00D8-\\u00F6\\u00F8-\\u02AF\\u0370-\\u03FF\\u0400-\\u04FF\\u1E00-\\u1FFF\\u2C00-\\u2DFF";
  var lower = "a-z\\u00DF-\\u00F6\\u00F8-\\u00FF\\u0101\\u0103\\u0451\\u0430-\\u044F";
  var upper = "A-Z\\u00C0-\\u00D6\\u00D8-\\u00DE\\u0410-\\u042F";
  var digit = "0-9\\u0660-\\u0669";
  function replacement(kind, negated, inClass) {
    var body;
    if (kind === "Ll") body = lower;
    else if (kind === "Lu") body = upper;
    else if (kind === "N" || kind === "Nd" || kind === "digit") body = digit;
    else body = letter;
    if (negated) { return inClass ? null : "[^" + body + "]"; }
    return inClass ? body : "[" + body + "]";
  }
  var out = "";
  var inClass = false;
  for (var i = 0; i < pattern.length; i++) {
    var ch = pattern.charAt(i);
    if (ch === "\\" && (pattern.charAt(i + 1) === "p" || pattern.charAt(i + 1) === "P")) {
      var open = pattern.indexOf("{", i + 2);
      var close = open > 0 ? pattern.indexOf("}", open) : -1;
      if (open > 0 && close > 0) {
        var kind = pattern.slice(open + 1, close);
        var rep = replacement(kind, pattern.charAt(i + 1) === "P", inClass);
        if (rep !== null) { out += rep; i = close; continue; }
      }
    }
    if (ch === "\\") { out += pattern.slice(i, i + 2); i++; continue; }
    if (ch === "[") inClass = true;
    if (ch === "]") inClass = false;
    out += ch;
  }
  return out;
}
`;

let source;
try {
  source = readFileSync(TARGET, "utf8");
} catch (error) {
  console.error(`downlevel-regex: cannot read ${TARGET}: ${error.message}`);
  process.exit(1);
}

const ast = acorn.parse(source, {
  ecmaVersion: "latest",
  sourceType: "script",
  allowHashBang: true,
});

const edits = [];
function stringOf(node) {
  if (!node || node.type !== "Literal") return null;
  if (typeof node.value !== "string") return null;
  return node.value;
}

walk(ast, (node) => {
  // Regex literal: /pattern/flags
  if (node.type === "Literal" && node.regex && UNSUPPORTED.test(node.regex.pattern)) {
    edits.push({
      start: node.start,
      end: node.end,
      text: `__anvilRe(${JSON.stringify(node.regex.pattern)}, ${JSON.stringify(node.regex.flags)})`,
    });
    return;
  }
  // new RegExp("pattern", "flags")
  if (node.type === "NewExpression" && node.callee.type === "Identifier" &&
      node.callee.name === "RegExp" && node.arguments.length > 0) {
    const pattern = stringOf(node.arguments[0]);
    if (pattern === null || !UNSUPPORTED.test(pattern)) return;
    const flags = node.arguments.length > 1 ? stringOf(node.arguments[1]) : "";
    if (flags === null) return; // dynamic flags: leave alone
    edits.push({
      start: node.start,
      end: node.end,
      text: `__anvilRe(${JSON.stringify(pattern)}, ${JSON.stringify(flags)})`,
    });
  }
});

if (edits.length === 0) {
  console.log("downlevel-regex: nothing to rewrite");
  process.exit(0);
}

edits.sort((a, b) => a.start - b.start);
let output = "";
let cursor = 0;
for (const edit of edits) {
  if (edit.start < cursor) {
    console.error("downlevel-regex: overlapping edits; refusing to write a broken bundle");
    process.exit(1);
  }
  output += source.slice(cursor, edit.start) + edit.text;
  cursor = edit.end;
}
output += source.slice(cursor);

// The helper is a function declaration so hoisting places it before any use,
// including module-level initialisers that run during load.
writeFileSync(TARGET, HELPER + output);
console.log(`downlevel-regex: rewrote ${edits.length} expression(s) for WebKitGTK 2.18`);
