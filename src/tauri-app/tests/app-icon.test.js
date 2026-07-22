import test from "node:test";
import assert from "node:assert/strict";
import { readFile } from "node:fs/promises";

const iconSource = await readFile(
  new URL("../src-tauri/icons/app-icon.svg", import.meta.url),
  "utf8",
);

test("application icon uses a full-bleed square source", () => {
  assert.match(iconSource, /viewBox="0 0 1024 1024"/);
  assert.match(
    iconSource,
    /<rect width="1024" height="1024" fill="url\(#background\)"\/?>/,
  );
  assert.doesNotMatch(iconSource, /<text\b/);
});

test("application icon keeps a simple gauge and bar-chart silhouette", () => {
  assert.match(iconSource, /<circle[^>]*stroke="url\(#gauge\)"/s);
  assert.equal((iconSource.match(/<rect x="\d+" y="\d+"/g) || []).length, 4);
});
