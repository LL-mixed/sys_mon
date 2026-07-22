import test from "node:test";
import assert from "node:assert/strict";
import { readFile } from "node:fs/promises";

const stylesheet = await readFile(
  new URL("../src/style.css", import.meta.url),
  "utf8",
);

test("three-column Kimi rings use parent grid sizing", () => {
  assert.match(
    stylesheet,
    /\.dashboard\[data-columns="3"\] \.kimi-rings\s*\{[^}]*display:\s*grid;[^}]*grid-template-columns:\s*minmax\(0, 1\.45fr\) minmax\(0, 1fr\);[^}]*max-width:\s*226px;/s,
  );
  assert.doesNotMatch(stylesheet, /\.kimi-ring-weekly\s*\{[^}]*calc\(58%/s);
  assert.doesNotMatch(stylesheet, /\.kimi-ring-five-hour\s*\{[^}]*calc\(42%/s);
});
