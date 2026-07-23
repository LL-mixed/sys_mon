import test from "node:test";
import assert from "node:assert/strict";
import { readFile } from "node:fs/promises";

import {
  temperatureReadings,
  temperatureSeverity,
} from "../src/temperature.js";

const mainSource = await readFile(
  new URL("../src/main.js", import.meta.url),
  "utf8",
);

test("temperature readings combine CPU, GPU, and future sensors", () => {
  const readings = temperatureReadings({
    cpu_temp: { current: 48, max_threshold: 95 },
    gpus: [{ temperature: 52 }, { temperature: 0 }],
    temperatures: [{ id: "ssd", label: "SSD", current: 41 }],
  });

  assert.deepEqual(readings, [
    { id: "cpu", label: "CPU", value: 48, max: 95 },
    { id: "gpu-0", label: "GPU 1", value: 52, max: 100 },
    { id: "ssd", label: "SSD", value: 41, max: 100 },
  ]);
});

test("temperature severity uses stable thermal thresholds", () => {
  assert.equal(temperatureSeverity(40).label, "Cool");
  assert.equal(temperatureSeverity(70).label, "Warm");
  assert.equal(temperatureSeverity(90).label, "Hot");
});

test("CPU and GPU cards do not duplicate temperature values", () => {
  const cpuSource = mainSource.match(
    /function renderCPU[\s\S]*?(?=\nfunction renderMemory)/,
  )?.[0] || "";
  const gpuSource = mainSource.match(
    /function renderGPU[\s\S]*?(?=\nfunction renderTemperature)/,
  )?.[0] || "";

  assert.doesNotMatch(cpuSource, /cpu_temp|thermal_pressure|°C/);
  assert.doesNotMatch(gpuSource, /temperature\.toFixed|°C/);
  assert.match(mainSource, /function renderTemperature/);
});
