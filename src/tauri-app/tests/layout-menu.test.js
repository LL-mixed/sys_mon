import test from "node:test";
import assert from "node:assert/strict";

import { registerLayoutMenuListener } from "../src/layout-menu.js";

test("registerLayoutMenuListener forwards native menu commands", () => {
  const commands = [];
  const listeners = new Map();
  const eventTarget = {
    addEventListener(name, handler) {
      listeners.set(name, handler);
    },
    removeEventListener(name, handler) {
      if (listeners.get(name) === handler) listeners.delete(name);
    },
  };

  const unlisten = registerLayoutMenuListener(
    eventTarget,
    command => commands.push(command),
  );
  const handler = listeners.get("sys-mon-layout-menu");
  handler({ detail: "edit" });
  handler({ detail: "cards" });
  handler({ detail: "columns:3" });

  assert.deepEqual(commands, ["edit", "cards", "columns:3"]);
  unlisten();
  assert.equal(listeners.has("sys-mon-layout-menu"), false);
});
