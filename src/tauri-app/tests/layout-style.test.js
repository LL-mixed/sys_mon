import test from "node:test";
import assert from "node:assert/strict";
import { readFile } from "node:fs/promises";

const stylesheet = await readFile(
  new URL("../src/style.css", import.meta.url),
  "utf8",
);
const mainSource = await readFile(
  new URL("../src/main.js", import.meta.url),
  "utf8",
);

test("three-column Kimi rings use parent grid sizing", () => {
  assert.match(
    stylesheet,
    /\.kimi-rings\s*\{[^}]*display:\s*grid;[^}]*grid-template-columns:\s*minmax\(0, 1\.38fr\) minmax\(0, 1fr\);[^}]*max-width:\s*248px;/s,
  );
  assert.doesNotMatch(stylesheet, /\.kimi-ring-weekly\s*\{[^}]*calc\(58%/s);
  assert.doesNotMatch(stylesheet, /\.kimi-ring-five-hour\s*\{[^}]*calc\(42%/s);
});

test("layout editing exposes a bottom-edge resize handle", () => {
  assert.match(
    stylesheet,
    /\.layout-editing \.section\[data-card-id\]::before\s*\{[^}]*bottom:\s*0;[^}]*height:\s*12px;[^}]*cursor:\s*ns-resize;/s,
  );
});

test("cards keep content inside their border and columns scroll", () => {
  assert.match(
    stylesheet,
    /\.column\s*\{[^}]*min-height:\s*0;[^}]*overflow-y:\s*auto;/s,
  );
  assert.match(
    stylesheet,
    /\.section\s*\{[^}]*flex-shrink:\s*0;[^}]*overflow:\s*hidden;/s,
  );
});

test("columns scroll without rendering scrollbar chrome", () => {
  assert.match(
    stylesheet,
    /\.column\s*\{[^}]*overflow-y:\s*auto;[^}]*scrollbar-width:\s*none;/s,
  );
  assert.match(
    stylesheet,
    /\.column::-webkit-scrollbar\s*\{[^}]*display:\s*none;/s,
  );
  assert.doesNotMatch(stylesheet, /scroll-idle|scrollbar-thumb/);
  assert.doesNotMatch(mainSource, /setupColumnScroll|scroll-idle/);
});
