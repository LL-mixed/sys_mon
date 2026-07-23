function validTemperature(value) {
  return Number.isFinite(Number(value)) && Number(value) > 0;
}

export function temperatureReadings(status = {}) {
  const readings = [];
  if (validTemperature(status.cpu_temp?.current)) {
    readings.push({
      id: "cpu",
      label: "CPU",
      value: Number(status.cpu_temp.current),
      max: validTemperature(status.cpu_temp.max_threshold)
        ? Number(status.cpu_temp.max_threshold)
        : 100,
    });
  }
  (status.gpus || []).forEach((gpu, index) => {
    if (!validTemperature(gpu.temperature)) return;
    readings.push({
      id: `gpu-${index}`,
      label: status.gpus.length > 1 ? `GPU ${index + 1}` : "GPU",
      value: Number(gpu.temperature),
      max: 100,
    });
  });
  (status.temperatures || []).forEach((sensor, index) => {
    if (!validTemperature(sensor.current)) return;
    readings.push({
      id: sensor.id || `sensor-${index}`,
      label: sensor.label || `Sensor ${index + 1}`,
      value: Number(sensor.current),
      max: validTemperature(sensor.max_threshold)
        ? Number(sensor.max_threshold)
        : 100,
    });
  });
  return readings;
}

export function temperatureSeverity(value) {
  if (value > 80) return { color: "#f05050", label: "Hot" };
  if (value > 60) return { color: "#f0c83c", label: "Warm" };
  return { color: "#50c878", label: "Cool" };
}
