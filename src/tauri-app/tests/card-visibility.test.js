import test from "node:test";
import assert from "node:assert/strict";
import { readFile } from "node:fs/promises";

import {
  normalizeHiddenCards,
  setCardVisible,
} from "../src/card-visibility.js";

const htmlSource = await readFile(
  new URL("../index.html", import.meta.url),
  "utf8",
);

test("hidden cards normalize known unique card IDs", () => {
  assert.deepEqual(
    normalizeHiddenCards(["gpu", "unknown", "gpu", "temperature"]),
    ["gpu", "temperature"],
  );
});

test("card visibility updates hidden state without mutating input", () => {
  const original = ["gpu"];
  assert.deepEqual(setCardVisible(original, "gpu", true), []);
  assert.deepEqual(setCardVisible(original, "temperature", false), [
    "gpu",
    "temperature",
  ]);
  assert.deepEqual(original, ["gpu"]);
});

test("dashboard provides a checkbox dialog and temperature card", () => {
  assert.match(htmlSource, /id="temperature" data-card-id="temperature"/);
  assert.match(htmlSource, /id="card-visibility-dialog"/);
  assert.match(htmlSource, /id="card-visibility-options"/);
});
