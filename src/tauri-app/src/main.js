import { invoke } from "@tauri-apps/api/core";
import { getCurrentWindow } from "@tauri-apps/api/window";

const REFRESH_MS = 2000;
const APP_TITLE = "System Monitor";

function formatTime(date) {
  const parts = [date.getHours(), date.getMinutes(), date.getSeconds()];
  return parts.map((part) => String(part).padStart(2, "0")).join(":");
}

async function updateWindowTitle() {
  const title = `${APP_TITLE} - ${formatTime(new Date())}`;
  document.title = title;
  try {
    await getCurrentWindow().setTitle(title);
  } catch (_) {
    // Native window APIs are unavailable in browser-only previews.
  }
}

function formatBytes(b) {
  const units = ["B", "KB", "MB", "GB", "TB"];
  let i = 0;
  let size = b;
  while (size >= 1024 && i < 4) { size /= 1024; i++; }
  return `${size.toFixed(1)} ${units[i]}`;
}

function tempColor(t) {
  if (t > 80) return "#f05050";
  if (t > 60) return "#f0c83c";
  return "#50c878";
}

function pctColor(pct) {
  if (pct > 0.9) return "#f05050";
  if (pct > 0.7) return "#f0c83c";
  return "#50c878";
}

function gaugeHTML(label, valueText, pct, color) {
  const c = color || "#50a0fa";
  return `
    <div class="gauge-row">
      <span class="gauge-label">${label}</span>
      <div class="gauge-bar"><div class="gauge-fill" style="width:${Math.min(pct * 100, 100)}%;background:${c}"></div></div>
      <span class="gauge-value" style="color:${c}">${valueText}</span>
    </div>`;
}

function renderCPU(hw, status, live) {
  const cpu = hw.cpu || {};
  const temp = status.cpu_temp;
  let html = `<h3>${cpu.model || "Unknown CPU"}</h3>`;
  html += `<div class="dim">${cpu.cores || 0}C/${cpu.threads || 0}T</div>`;
  if (temp) {
    html += gaugeHTML("Temp", `${temp.current.toFixed(0)}°C`,
      temp.max_threshold > 0 ? temp.current / temp.max_threshold : temp.current / 100,
      tempColor(temp.current));
  } else if (status.thermal_pressure) {
    const tpColor = status.thermal_pressure === "Nominal" ? "#50c878" :
                    status.thermal_pressure === "Moderate" ? "#f0c83c" :
                    status.thermal_pressure === "Heavy" ? "#f05050" :
                    status.thermal_pressure === "Trapping" ? "#f05050" : "#8c8c8c";
    html += `<div style="color:${tpColor};font-size:11px;margin-top:2px">Thermal: ${status.thermal_pressure}</div>`;
  }
  const util = live?.cpu_util_pct || 0;
  html += gaugeHTML("Util", `${util.toFixed(0)}%`, util / 100, pctColor(util / 100));
  return html;
}

function renderMemory(hw, live) {
  const total = hw.memory?.total_bytes || 0;
  const used = live.memory?.used_bytes || 0;
  const pct = total > 0 ? used / total : 0;
  let html = `<div class="stat-value">${formatBytes(used)} / ${formatBytes(total)}</div>`;
  html += gaugeHTML("Used", `${(pct * 100).toFixed(0)}%`, pct, pctColor(pct));
  return html;
}

function renderGPU(hw, status) {
  if (!hw.gpus?.length) return "";
  let html = "";
  hw.gpus.forEach((gi, i) => {
    if (i >= (status.gpus?.length || 0)) return;
    const gs = status.gpus[i];
    const hasData = gs.gpu_util_pct > 0 || gs.vram_used_bytes > 0 || gs.temperature > 0;
    if (!hasData) return;
    html += `<h3>${gi.model || "GPU"}</h3>`;
    html += gaugeHTML("GPU", `${gs.gpu_util_pct.toFixed(0)}%`, gs.gpu_util_pct / 100, "#50c878");
    const vramPct = gi.vram_bytes > 0 ? gs.vram_used_bytes / gi.vram_bytes : 0;
    html += gaugeHTML("Mem", `${(vramPct * 100).toFixed(0)}%`, vramPct, pctColor(vramPct));
    html += `<div class="dim" style="color:${tempColor(gs.temperature)}">${gs.temperature.toFixed(0)}°C</div>`;
  });
  return html;
}

function renderFans(status) {
  if (!status.fans?.length) return "";
  let html = "";
  status.fans.forEach(f => {
    const c = f.rpm > 3000 ? "#f05050" : f.rpm > 1500 ? "#f0c83c" : "#50c878";
    html += `<div class="fan-row"><span class="fan-label">${f.label || "Fan"}</span><span class="fan-rpm" style="color:${c}">${f.rpm} RPM</span></div>`;
  });
  return html;
}

function renderBattery(status) {
  if (!status.battery) return "";
  const b = status.battery;
  const c = b.percent < 20 ? "#f05050" : b.percent < 50 ? "#f0c83c" : "#50c878";
  return gaugeHTML("Battery", `${b.percent.toFixed(0)}% ${b.state}`, b.percent / 100, c);
}

function renderLoad(live) {
  const l = live.load || {};
  return `<div class="load-values">
    <div class="load-item"><span class="load-label">1m</span><span class="load-val">${(l.avg_1m || 0).toFixed(2)}</span></div>
    <div class="load-item"><span class="load-label">5m</span><span class="load-val">${(l.avg_5m || 0).toFixed(2)}</span></div>
    <div class="load-item"><span class="load-label">15m</span><span class="load-val">${(l.avg_15m || 0).toFixed(2)}</span></div>
  </div>`;
}

function renderProcesses(live) {
  const procs = live.top_processes || [];
  let html = `<table><tr><th>PID</th><th>CPU%</th><th>MEM%</th><th>Name</th></tr>`;
  procs.slice(0, 10).forEach(p => {
    const cpuC = p.cpu_pct > 50 ? "#f05050" : p.cpu_pct > 10 ? "#f0c83c" : "inherit";
    html += `<tr><td>${p.pid}</td><td style="color:${cpuC}">${p.cpu_pct.toFixed(1)}%</td><td class="dim">${p.mem_pct.toFixed(1)}%</td><td>${(p.name || "").slice(0, 16)}</td></tr>`;
  });
  html += `</table>`;
  return html;
}

function renderNetwork(live) {
  const nets = (live.net_interfaces || []).filter(n => n.rx_bytes > 0 || n.tx_bytes > 0);
  if (!nets.length) return "";
  let html = `<table><tr><th>Interface</th><th>RX</th><th>TX</th></tr>`;
  nets.forEach(n => {
    html += `<tr><td>${n.name}</td><td>${formatBytes(n.rx_bytes)}</td><td>${formatBytes(n.tx_bytes)}</td></tr>`;
  });
  html += `</table>`;
  return html;
}

function renderDisks(hw) {
  if (!hw.disks?.length) return "";
  let html = "";
  hw.disks.forEach((d, i) => {
    const cap = d.capacity_bytes || 0;
    const free = d.free_bytes || 0;
    const used = cap > free ? cap - free : 0;
    const pct = cap > 0 ? used / cap : 0;
    if (i > 0) html += `<div style="height:8px"></div>`;
    html += `<div class="disk-row"><span class="bold">${d.device}</span> <span class="dim">${d.type ? '[' + d.type + ']' : ''}</span></div>`;
    html += `<div class="stat-value">${formatBytes(used)} / ${formatBytes(cap)}</div>`;
    html += gaugeHTML("Used", `${(pct * 100).toFixed(0)}%`, pct, pctColor(pct));
  });
  return html;
}

function renderPorts(live) {
  const ports = (live.ports || []).filter(p => p.state === "LISTEN");
  if (!ports.length) return "";
  let html = `<table><tr><th>Port</th><th>Proto</th><th>Process</th></tr>`;
  ports.forEach(p => {
    html += `<tr><td>${p.port}</td><td>${p.protocol}</td><td>${p.process_name || ''}</td></tr>`;
  });
  html += `</table>`;
  return html;
}

async function refresh() {
  await updateWindowTitle();
  try {
    const json = await invoke("collect_all");
    const data = JSON.parse(json);
    update(data);
  } catch (e) {
    console.error("collect error:", e);
  }
}

function update(data) {
  const hw = data.hardware_static || {};
  const status = data.hardware_status || {};
  const live = data.system_live || {};

  document.getElementById("cpu").innerHTML = renderCPU(hw, status, live);
  document.getElementById("memory").innerHTML = renderMemory(hw, live);

  const gpuEl = document.getElementById("gpu");
  const gpuHtml = renderGPU(hw, status);
  gpuEl.innerHTML = gpuHtml;
  gpuEl.style.display = gpuHtml ? "block" : "none";

  const diskEl = document.getElementById("disks");
  const diskHtml = renderDisks(hw);
  diskEl.innerHTML = diskHtml;
  diskEl.style.display = diskHtml ? "block" : "none";

  const batEl = document.getElementById("battery");
  const batHtml = renderBattery(status);
  batEl.innerHTML = batHtml;
  batEl.style.display = batHtml ? "block" : "none";

  const fanEl = document.getElementById("fans");
  const fanHtml = renderFans(status);
  fanEl.innerHTML = fanHtml;
  fanEl.style.display = fanHtml ? "block" : "none";

  document.getElementById("load").innerHTML = renderLoad(live);
  document.getElementById("processes").innerHTML = renderProcesses(live);
  document.getElementById("network").innerHTML = renderNetwork(live);

  const portsEl = document.getElementById("ports");
  const portsHtml = renderPorts(live);
  portsEl.innerHTML = portsHtml;
  portsEl.style.display = portsHtml ? "block" : "none";
}

refresh();
setInterval(refresh, REFRESH_MS);
