import test from "node:test";
import assert from "node:assert/strict";

import {
  MAX_CARD_HEIGHT,
  MIN_CARD_HEIGHT,
  isCardResizeHandle,
  resizedCardHeight,
  updateCardHeight,
} from "../src/layout-resize.js";

test("pointer movement resizes within safe card bounds", () => {
  assert.equal(resizedCardHeight(240, 100, 160), 300);
  assert.equal(resizedCardHeight(80, 100, 0), MIN_CARD_HEIGHT);
  assert.equal(resizedCardHeight(1500, 100, 400), MAX_CARD_HEIGHT);
});

test("only the card bottom edge starts resizing", () => {
  const bounds = { top: 100, bottom: 300 };
  assert.equal(isCardResizeHandle(bounds, 288), true);
  assert.equal(isCardResizeHandle(bounds, 300), true);
  assert.equal(isCardResizeHandle(bounds, 287), false);
  assert.equal(isCardResizeHandle(bounds, 301), false);
});

test("card heights remain independent between column modes", () => {
  const original = { "2": { kimi: 280 }, "3": { kimi: 360 } };
  const updated = updateCardHeight(original, 3, "codex", 420);

  assert.deepEqual(updated["2"], { kimi: 280 });
  assert.deepEqual(updated["3"], { kimi: 360, codex: 420 });
  assert.deepEqual(original, { "2": { kimi: 280 }, "3": { kimi: 360 } });
});

test("automatic card height clears only the active mode override", () => {
  const original = { "2": { kimi: 280 }, "3": { kimi: 360 } };
  const updated = updateCardHeight(original, 3, "kimi", null);

  assert.deepEqual(updated, { "2": { kimi: 280 }, "3": {} });
});
