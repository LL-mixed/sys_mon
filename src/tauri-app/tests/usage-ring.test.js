import test from "node:test";
import assert from "node:assert/strict";
import { readFile } from "node:fs/promises";

import { remainingUsagePresentation } from "../src/usage-ring.js";

const mainSource = await readFile(
  new URL("../src/main.js", import.meta.url),
  "utf8",
);

test("GLM 5H usage is presented as the Codex-style remaining quota", () => {
  assert.deepEqual(remainingUsagePresentation(15), {
    usedPercent: 15,
    remainingPercent: 85,
  });
  assert.deepEqual(remainingUsagePresentation(1.234), {
    usedPercent: 1.2,
    remainingPercent: 98.8,
  });
  assert.deepEqual(remainingUsagePresentation(120), {
    usedPercent: 100,
    remainingPercent: 0,
  });
});

test("GLM card omits provider identity and reuses Codex ring markup", () => {
  assert.doesNotMatch(mainSource, /glm\.(platform|plan_level)/);
  assert.match(
    mainSource,
    /ringHTML\(\s*usage\.remainingPercent,\s*ringColor,\s*"remaining",\s*138,\s*"",\s*"5h",?\s*\)/,
  );
  assert.doesNotMatch(mainSource, /used \$\{usage\.usedPercent\}%/);
});

test("all provider ring metadata omits duplicate used percentages", () => {
  assert.doesNotMatch(mainSource, /<span class="dim">used /);
});

test("Codex and GLM rings include their quota periods above percentage", () => {
  assert.match(
    mainSource,
    /ringHTML\(pct, sevColor, "remaining", 138, "", "7d"\)/,
  );
  assert.match(
    mainSource,
    /ringHTML\(\s*usage\.remainingPercent,\s*ringColor,\s*"remaining",\s*138,\s*"",\s*"5h",?\s*\)/,
  );
});

test("Kimi rings use remaining quota with reset-only metadata", () => {
  const kimiRingSource = mainSource.match(
    /function kimiRing[\s\S]*?(?=\nfunction renderKimi)/,
  )?.[0] || "";
  assert.match(
    kimiRingSource,
    /ringHTML\(usage\.remainingPercent, color, "remaining", size, className, label\)/,
  );
  assert.match(mainSource, /class="codex-ring-period"/);
  assert.match(kimiRingSource, /class="codex-meta-row kimi-meta-row"/);
  assert.match(kimiRingSource, /<span class="dim">reset<\/span>/);
  assert.doesNotMatch(kimiRingSource, /usage\.usedPercent/);
  assert.match(mainSource, /kimiRing\("7d", kimi\.weekly_used_percent/);
  assert.match(mainSource, /weekly_reset_date, 138, "kimi-ring-weekly"/);
  assert.match(mainSource, /five_hour_reset_date, 100, "kimi-ring-five-hour"/);
});
