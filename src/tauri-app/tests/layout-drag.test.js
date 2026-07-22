import test from "node:test";
import assert from "node:assert/strict";

import {
  findDropColumn,
  findInsertionTarget,
  moveCardInColumns,
} from "../src/layout-drag.js";

function card(top, height = 40) {
  return {
    getBoundingClientRect() {
      return { top, height };
    },
  };
}

test("findInsertionTarget chooses the card after the pointer", () => {
  const first = card(0);
  const second = card(48);
  const third = card(96);
  const cards = [first, second, third];

  assert.equal(findInsertionTarget(cards, 10), first);
  assert.equal(findInsertionTarget(cards, 70), third);
  assert.equal(findInsertionTarget(cards, 140), null);
});

test("findDropColumn resolves the column under a pointer", () => {
  const targetColumn = { id: "right" };
  const cardChild = {
    closest(selector) {
      assert.equal(selector, ".column");
      return targetColumn;
    },
  };
  const documentRoot = {
    elementFromPoint(x, y) {
      assert.deepEqual([x, y], [320, 180]);
      return cardChild;
    },
  };

  assert.equal(findDropColumn(documentRoot, 320, 180), targetColumn);
});

test("findDropColumn rejects a pointer outside dashboard columns", () => {
  const documentRoot = { elementFromPoint: () => null };
  assert.equal(findDropColumn(documentRoot, -1, -1), null);
});

test("moveCardInColumns commits a cross-column drop to the model", () => {
  const columns = [["cpu", "kimi"], ["load", "network"]];

  assert.deepEqual(moveCardInColumns(columns, "kimi", 1, 1), [
    ["cpu"],
    ["load", "kimi", "network"],
  ]);
  assert.deepEqual(columns, [["cpu", "kimi"], ["load", "network"]]);
});

test("moveCardInColumns commits an in-column reorder to the model", () => {
  const columns = [["cpu", "memory", "kimi"], ["load"]];
  assert.deepEqual(moveCardInColumns(columns, "cpu", 0, 2), [
    ["memory", "kimi", "cpu"],
    ["load"],
  ]);
});

test("moveCardInColumns rejects an invalid card or column", () => {
  const columns = [["cpu"], ["load"]];
  assert.equal(moveCardInColumns(columns, "unknown", 1, 0), null);
  assert.equal(moveCardInColumns(columns, "cpu", 2, 0), null);
});
