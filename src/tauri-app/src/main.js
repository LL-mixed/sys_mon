import { invoke, isTauri } from "@tauri-apps/api/core";
import { getCurrentWindow } from "@tauri-apps/api/window";

import {
  findDropColumn,
  findInsertionTarget,
  moveCardInColumns,
} from "./layout-drag.js";
import { registerLayoutMenuListener } from "./layout-menu.js";
import { remainingUsagePresentation } from "./usage-ring.js";
import {
  DASHBOARD_CARDS,
  normalizeHiddenCards,
  setCardVisible,
} from "./card-visibility.js";
import {
  temperatureReadings,
  temperatureSeverity,
} from "./temperature.js";
import {
  clampCardHeight,
  isCardResizeHandle,
  resizedCardHeight,
  updateCardHeight,
} from "./layout-resize.js";

const REFRESH_MS = 2000;
const APP_TITLE = "System Monitor";

if (isTauri() && navigator.platform.startsWith("Mac")) {
  document.documentElement.dataset.windowMaterial = "glass";
}

let dashboardLayout = null;
let layoutEditing = false;
let draggedCard = null;
let dragPlaceholder = null;
let dragPointerId = null;
let dragTargetColumn = null;
let dragTargetIndex = null;
let resizedCard = null;
let resizePointerId = null;
let resizeStartY = 0;
let resizeStartHeight = 0;
let resizeOriginalMinHeight = "";
let resizePreviewHeight = null;
let latestData = null;
let layoutSaveQueue = Promise.resolve();
let layoutRevision = 0;

function fallbackDashboardLayout() {
  return {
    version: 2,
    column_count: 2,
    layouts: {
      "2": [
        ["cpu", "memory", "gpu", "temperature", "disks", "battery", "fans", "codex", "glm", "kimi"],
        ["load", "processes", "network", "ports"],
      ],
      "3": [
        ["cpu", "memory", "gpu", "temperature", "disks", "battery", "fans"],
        ["codex", "glm", "kimi"],
        ["load", "processes", "network", "ports"],
      ],
    },
    heights: {
      "2": {},
      "3": {},
    },
    hidden_cards: [],
  };
}

function formatTime(date) {
  const parts = [date.getHours(), date.getMinutes(), date.getSeconds()];
  return parts.map((part) => String(part).padStart(2, "0")).join(":");
}

function escapeHTML(value) {
  return String(value ?? "")
    .replaceAll("&", "&amp;")
    .replaceAll("<", "&lt;")
    .replaceAll(">", "&gt;")
    .replaceAll('"', "&quot;")
    .replaceAll("'", "&#039;");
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

function renderCPU(hw, live) {
  const cpu = hw.cpu || {};
  let html = `<h3>${cpu.model || "Unknown CPU"}</h3>`;
  html += `<div class="dim">${cpu.cores || 0}C/${cpu.threads || 0}T</div>`;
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
    const hasData = gs.gpu_util_pct > 0 || gs.vram_used_bytes > 0;
    if (!hasData) return;
    html += `<h3>${gi.model || "GPU"}</h3>`;
    html += gaugeHTML("GPU", `${gs.gpu_util_pct.toFixed(0)}%`, gs.gpu_util_pct / 100, "#50c878");
    const vramPct = gi.vram_bytes > 0 ? gs.vram_used_bytes / gi.vram_bytes : 0;
    html += gaugeHTML("Mem", `${(vramPct * 100).toFixed(0)}%`, vramPct, pctColor(vramPct));
  });
  return html;
}

function renderTemperature(status) {
  const readings = temperatureReadings(status);
  if (!readings.length && !status.thermal_pressure) return "";

  let html = `<h2>Temperature</h2><div class="temperature-grid">`;
  readings.forEach(reading => {
    const severity = temperatureSeverity(reading.value);
    const percent = Math.min(Math.max((reading.value / reading.max) * 100, 2), 100);
    html += `<div class="temperature-sensor">
      <div class="temperature-dial" style="--temperature:${percent}%;--temperature-color:${severity.color}">
        <div class="temperature-core">
          <strong>${reading.value.toFixed(0)}°</strong>
          <span>${escapeHTML(reading.label)}</span>
        </div>
      </div>
      <div class="temperature-meta">
        <span style="color:${severity.color}">${severity.label}</span>
        <span>${reading.max.toFixed(0)}° limit</span>
      </div>
    </div>`;
  });
  html += `</div>`;
  if (status.thermal_pressure) {
    html += `<div class="thermal-pressure"><span>Thermal pressure</span><strong>${escapeHTML(status.thermal_pressure)}</strong></div>`;
  }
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

// Format an ISO-8601 UTC timestamp as a local "MM-DD HH:mm" + relative countdown.
function formatCodexDate(iso) {
  if (!iso) return null;
  const d = new Date(iso);
  if (isNaN(d)) return null;
  const pad = (n) => String(n).padStart(2, "0");
  const dateStr = `${pad(d.getMonth() + 1)}-${pad(d.getDate())} ${pad(d.getHours())}:${pad(d.getMinutes())}`;
  const mins = Math.round((d - Date.now()) / 60000);
  let countdown;
  if (mins <= 0) countdown = "now";
  else if (mins < 60) countdown = `${mins}m`;
  else if (mins < 1440) countdown = `${Math.floor(mins / 60)}h ${mins % 60}m`;
  else countdown = `${Math.floor(mins / 1440)}d ${Math.floor((mins % 1440) / 60)}h`;
  return { dateStr, countdown };
}

// Severity colour for remaining percentage. Three-band palette mirrored from
// codex-usage-gui (dashboard_common.cpp severity_for_remaining + dashboard_ui
// severityColor): >=50% green, >=25% amber, else red.
function codexSeverityColor(remainingPct) {
  if (remainingPct >= 50) return "#66cc66"; // (102,204,102)
  if (remainingPct >= 25) return "#e6c747"; // (230,199,71)
  return "#e65757";                         // (230,87,87)
}

// Circular progress ring (SVG). Replicates codex-usage-gui's drawRingProgress:
// track ring + arc starting at 12 o'clock sweeping clockwise, with the
// percentage drawn large in the centre and a dim "remaining" label below.
function ringHTML(
  pct,
  color,
  label = "remaining",
  size = 138,
  className = "",
  period = "",
) {
  const cx = size / 2, cy = size / 2;
  const radius = size * (57 / 138);
  const thickness = size * (13.5 / 138);
  const circ = 2 * Math.PI * radius;
  // Arc starts at 12 o'clock (-90°), sweeps clockwise. We rotate the circle
  // -90° so the SVG path (which begins at 3 o'clock) starts at 12 o'clock.
  const dash = (Math.max(0, Math.min(1, pct / 100))) * circ;
  return `
    <div class="codex-ring ${className}" style="width:${size}px;height:${size}px;position:relative">
      <svg width="${size}" height="${size}" viewBox="0 0 ${size} ${size}" style="transform:rotate(-90deg)">
        <circle cx="${cx}" cy="${cy}" r="${radius}" fill="none"
                stroke="#14171c" stroke-width="${thickness}"/>
        <circle cx="${cx}" cy="${cy}" r="${radius}" fill="none"
                stroke="${color}" stroke-width="${thickness}"
                stroke-dasharray="${dash} ${circ - dash}"/>
      </svg>
      <div class="codex-ring-center">
        ${period ? `<span class="codex-ring-period">${escapeHTML(period)}</span>` : ""}
        <span class="codex-ring-pct" style="color:${color}">${pct}%</span>
        <span class="codex-ring-label">${escapeHTML(label)}</span>
      </div>
    </div>`;
}

// Compact Codex-usage panel with a circular ring. Mirrors the codex-usage-gui
// "Remaining" card: ring shows remaining %, with reset/banked meta below.
function renderCodex(codex) {
  if (!codex) return "";
  // Friendly display name for the plan type returned by the codex backend.
  const planDisplay = { prolite: "codex-gpt", proflite: "codex-gpt" };
  const plan = planDisplay[(codex.plan_type || "").toLowerCase()] || codex.plan_type || "codex";
  const stateColor = codex.fetch_state === "success" ? "#66cc66"
    : codex.fetch_state === "refreshing" ? "#e6c747"
    : codex.fetch_state === "failed" ? "#e65757" : "#8c8c8c";
  const stateLabel = { idle: "idle", refreshing: "…", success: "ok", failed: "err" }[codex.fetch_state] || "—";

  // Header row: plan + status badge.
  let html = `<div class="codex-head"><h3>${plan}</h3><span class="codex-state" style="color:${stateColor}">${stateLabel}</span></div>`;

  if (!codex.available) {
    const reason = codex.last_error
      ? (codex.last_error.length > 44 ? codex.last_error.slice(0, 43) + "…" : codex.last_error)
      : (codex.fetch_state === "refreshing" ? "fetching…" : "unavailable");
    html += `<div class="dim codex-reason">${reason}</div>`;
    return html;
  }

  const pct = Math.max(0, Math.min(100, codex.remaining_percent || 0));
  const sevColor = codexSeverityColor(pct);

  // Ring (left half) + Banked resets (right half).
  const metaLines = [];
  if (codex.reset_date) {
    const r = formatCodexDate(codex.reset_date);
    if (r) metaLines.push(`<span class="dim">reset</span> <span class="bold">${r.countdown}</span>`);
  }

  // Banked resets — per-credit list, mirroring codex-usage-gui's card.
  const banked = (codex.banked_resets || []).filter(r => r.expires_at || r.title || r.reset_type);

  html += `<div class="codex-body">`;

  // Left: ring + meta.
  html += `<div class="codex-left">`;
  html += `<div class="codex-ring-wrap">`;
  html += ringHTML(pct, sevColor, "remaining", 138, "", "7d");
  html += `</div>`;
  if (metaLines.length) {
    html += `<div class="codex-meta-row">${metaLines.join("")}</div>`;
  }
  html += `</div>`;

  // Right: banked resets.
  html += `<div class="codex-right">`;
  if (codex.banked_count > 0 || banked.length) {
    html += `<div class="codex-banked-head"><span class="dim">Banked resets</span><span class="codex-banked-count">${codex.banked_count}</span></div>`;
    if (banked.length) {
      banked.forEach(r => {
        let label = r.title || r.reset_type || "reset";
        let right = '<span class="dim">no expiry</span>';
        if (r.expires_at) {
          const e = formatCodexDate(r.expires_at);
          if (e) {
            const mins = Math.round((new Date(r.expires_at) - Date.now()) / 60000);
            const c = mins <= 0 ? "#e65757" : mins <= 2880 ? "#e6c747" : "#66cc66";
            right = `<span class="codex-banked-cd" style="color:${c}">in ${e.countdown}</span>`;
          }
        }
        html += `<div class="codex-banked-row"><span class="codex-banked-dot">▶</span><span class="codex-banked-label">${label}</span>${right}</div>`;
      });
    } else {
      html += `<div class="codex-banked-row"><span class="dim">${codex.banked_count} available</span></div>`;
    }
  } else {
    html += `<div class="codex-banked-head"><span class="dim">Banked resets</span><span class="codex-banked-count">0</span></div>`;
    html += `<div class="codex-banked-row dim">none</div>`;
  }
  html += `</div>`;

  html += `</div>`;

  return html;
}

function formatCompactNumber(value) {
  if (value === null || value === undefined || !Number.isFinite(Number(value))) return "—";
  return new Intl.NumberFormat("en-US", {
    notation: "compact",
    maximumFractionDigits: 1,
  }).format(Number(value));
}

function renderGlm(glm) {
  if (!glm) return "";

  const stateColor = glm.fetch_state === "success" ? "#66cc66"
    : glm.fetch_state === "refreshing" ? "#e6c747"
    : glm.fetch_state === "failed" ? "#e65757" : "#8c8c8c";
  const stateLabel = { idle: "idle", refreshing: "…", success: "ok", failed: "err" }[glm.fetch_state] || "—";
  let html = `<div class="codex-head"><h3>zcode-glm</h3><span class="codex-state" style="color:${stateColor}">${stateLabel}</span></div>`;

  if (!glm.available) {
    const rawReason = glm.last_error || (glm.fetch_state === "refreshing" ? "fetching…" : "unavailable");
    const reason = rawReason.length > 64 ? rawReason.slice(0, 63) + "…" : rawReason;
    html += `<div class="dim codex-reason">${escapeHTML(reason)}</div>`;
    return html;
  }

  const usage = remainingUsagePresentation(glm.five_hour_used_percent);
  const ringColor = codexSeverityColor(usage.remainingPercent);
  const metaLines = [];
  if (glm.reset_date) {
    const reset = formatCodexDate(glm.reset_date);
    if (reset) metaLines.push(`<span class="dim">reset</span> <span class="bold">${reset.countdown}</span>`);
  }

  html += `<div class="codex-body">`;
  html += `<div class="codex-left">`;
  html += `<div class="codex-ring-wrap">${ringHTML(
    usage.remainingPercent,
    ringColor,
    "remaining",
    138,
    "",
    "5h",
  )}</div>`;
  if (metaLines.length) {
    html += `<div class="codex-meta-row">${metaLines.join("")}</div>`;
  }
  html += `</div>`;

  html += `<div class="codex-right">`;
  html += `<div class="glm-metric-head dim">24H accumulated</div>`;
  html += `<div class="glm-metric-row"><span>Tokens</span><strong>${formatCompactNumber(glm.accumulated_tokens)}</strong></div>`;
  html += `<div class="glm-metric-row"><span>Calls</span><strong>${formatCompactNumber(glm.accumulated_calls)}</strong></div>`;
  html += `</div>`;
  html += `</div>`;
  return html;
}

function formatKimiMoney(cents, currency) {
  if (cents === null || cents === undefined || !Number.isFinite(Number(cents))) return "—";
  const symbols = { CNY: "¥", USD: "$", EUR: "€" };
  const prefix = symbols[currency] || (currency ? `${escapeHTML(currency)} ` : "");
  return `${prefix}${(Number(cents) / 100).toFixed(2)}`;
}

function kimiRing(label, usedPercent, resetDate, size, className) {
  const usage = remainingUsagePresentation(usedPercent);
  const color = codexSeverityColor(usage.remainingPercent);
  let reset = "—";
  if (resetDate) {
    const formatted = formatCodexDate(resetDate);
    if (formatted) reset = formatted.countdown;
  }
  return `<div class="kimi-ring-item">
    ${ringHTML(usage.remainingPercent, color, "remaining", size, className, label)}
    <div class="codex-meta-row kimi-meta-row">
      <span class="dim">reset</span> <span class="bold">${escapeHTML(reset)}</span>
    </div>
  </div>`;
}

function renderKimi(kimi) {
  if (!kimi) return "";

  const stateColor = kimi.fetch_state === "success" ? "#66cc66"
    : kimi.fetch_state === "refreshing" ? "#e6c747"
    : kimi.fetch_state === "failed" ? "#e65757" : "#8c8c8c";
  const stateLabel = { idle: "idle", refreshing: "…", success: "ok", failed: "err" }[kimi.fetch_state] || "—";
  let html = `<div class="codex-head"><h3>kimi-k</h3><span class="codex-state" style="color:${stateColor}">${stateLabel}</span></div>`;

  if (!kimi.available) {
    const rawReason = kimi.last_error || (kimi.fetch_state === "refreshing" ? "fetching…" : "unavailable");
    const reason = rawReason.length > 64 ? rawReason.slice(0, 63) + "…" : rawReason;
    return html + `<div class="dim codex-reason">${escapeHTML(reason)}</div>`;
  }

  html += `<div class="kimi-body"><div class="kimi-rings">`;
  html += kimiRing("7d", kimi.weekly_used_percent, kimi.weekly_reset_date, 138, "kimi-ring-weekly");
  if (kimi.five_hour_used_percent !== null && kimi.five_hour_used_percent !== undefined) {
    html += kimiRing("5h", kimi.five_hour_used_percent, kimi.five_hour_reset_date, 100, "kimi-ring-five-hour");
  }
  html += `</div><div class="codex-right kimi-extra">`;
  html += `<div class="glm-metric-head dim">Extra Usage</div>`;
  html += `<div class="glm-metric-row"><span>Used in month</span><strong>${formatKimiMoney(kimi.extra_used_cents, kimi.currency)}</strong></div>`;
  html += `<div class="glm-metric-row"><span>Monthly limit</span><strong>${formatKimiMoney(kimi.monthly_limit_cents, kimi.currency)}</strong></div>`;
  html += `<div class="glm-metric-row"><span>Balance</span><strong>${formatKimiMoney(kimi.balance_cents, kimi.currency)}</strong></div>`;
  html += `</div></div>`;
  return html;
}

function layoutColumns() {
  return [...document.querySelectorAll(".dashboard > .column")];
}

function setLayoutStatus(message, state = "") {
  const status = document.getElementById("layout-status");
  status.textContent = message;
  status.dataset.state = state;
}

function updateColumnButtons() {
  // Column-count buttons now live in the app menu; nothing to update here.
}

function applyDashboardLayout() {
  const fallback = fallbackDashboardLayout();
  const count = dashboardLayout?.column_count === 3 ? 3 : 2;
  const dashboard = document.querySelector(".dashboard");
  let columns = layoutColumns();
  while (columns.length < count) {
    const column = document.createElement("div");
    column.className = "column";
    dashboard.appendChild(column);
    columns.push(column);
  }
  const cards = new Map(
    [...document.querySelectorAll(".section[data-card-id]")]
      .map(card => [card.dataset.cardId, card])
  );
  const arrangement = dashboardLayout?.layouts?.[String(count)] ||
    fallback.layouts[String(count)];
  const heights = dashboardLayout?.heights?.[String(count)] || {};
  const hiddenCards = normalizeHiddenCards(dashboardLayout?.hidden_cards);
  dashboardLayout.hidden_cards = hiddenCards;
  cards.forEach((card, cardId) => {
    const height = Number(heights[cardId]);
    card.style.minHeight = Number.isFinite(height) && height > 0
      ? `${clampCardHeight(height)}px`
      : "";
    card.hidden = hiddenCards.includes(cardId);
  });
  arrangement.forEach((cardIds, columnIndex) => {
    cardIds.forEach(cardId => {
      const card = cards.get(cardId);
      if (card) columns[columnIndex].appendChild(card);
    });
  });
  columns.slice(count).forEach(column => column.remove());
  dashboard.dataset.columns = String(count);
  updateColumnButtons();
  setCardsDraggable();
}

function captureActiveArrangement() {
  return layoutColumns().map(column =>
    [...column.querySelectorAll(":scope > .section[data-card-id]")]
      .map(card => card.dataset.cardId)
  );
}

function setCardsDraggable() {
  document.querySelectorAll(".section[data-card-id]").forEach(card => {
    card.draggable = false;
    card.setAttribute("aria-grabbed", "false");
  });
}

function renderCardVisibilityOptions() {
  const hiddenCards = new Set(normalizeHiddenCards(dashboardLayout?.hidden_cards));
  document.getElementById("card-visibility-options").innerHTML = DASHBOARD_CARDS
    .map(([cardId, label]) => `<label class="card-visibility-option">
      <input type="checkbox" data-card-id="${cardId}" ${hiddenCards.has(cardId) ? "" : "checked"}>
      <span>${escapeHTML(label)}</span>
    </label>`)
    .join("");
}

function openCardVisibilityDialog() {
  renderCardVisibilityOptions();
  const dialog = document.getElementById("card-visibility-dialog");
  if (!dialog.open) dialog.showModal();
}

function installCardVisibilityDialog() {
  const dialog = document.getElementById("card-visibility-dialog");
  const options = document.getElementById("card-visibility-options");
  options.addEventListener("change", event => {
    const checkbox = event.target.closest("input[data-card-id]");
    if (!checkbox) return;
    dashboardLayout.hidden_cards = setCardVisible(
      dashboardLayout.hidden_cards,
      checkbox.dataset.cardId,
      checkbox.checked,
    );
    applyDashboardLayout();
    if (latestData) update(latestData);
    persistDashboardLayout();
  });
  dialog.addEventListener("click", event => {
    if (event.target === dialog) dialog.close();
  });
}

function persistDashboardLayout() {
  const payload = JSON.stringify(dashboardLayout);
  const revision = ++layoutRevision;
  setLayoutStatus("Saving…", "saving");
  layoutSaveQueue = layoutSaveQueue.catch(() => {}).then(async () => {
    try {
      const normalized = await invoke("save_dashboard_layout", { layoutJson: payload });
      if (revision === layoutRevision) {
        dashboardLayout = JSON.parse(normalized);
        updateColumnButtons();
        setLayoutStatus("Saved", "saved");
      }
    } catch (error) {
      console.error("layout save error:", error);
      if (revision === layoutRevision) {
        setLayoutStatus("Save failed — changes kept for this session", "error");
      }
    }
  });
  return layoutSaveQueue;
}

function setLayoutEditing(enabled) {
  if (!enabled) {
    finishPointerResize(false);
    finishPointerDrag(false);
  }
  layoutEditing = enabled;
  document.body.classList.toggle("layout-editing", enabled);
  setCardsDraggable();
  if (latestData) update(latestData);
  if (!enabled && document.getElementById("layout-status").dataset.state !== "error") {
    setLayoutStatus("");
  }
}

function finishPointerResize(commit) {
  if (!resizedCard) return;
  const card = resizedCard;
  const pointerId = resizePointerId;
  const height = resizePreviewHeight;

  card.classList.remove("resizing");
  resizedCard = null;
  resizePointerId = null;
  resizePreviewHeight = null;
  if (pointerId !== null && card.hasPointerCapture?.(pointerId)) {
    card.releasePointerCapture(pointerId);
  }

  if (commit && height !== null) {
    dashboardLayout.heights = updateCardHeight(
      dashboardLayout.heights,
      dashboardLayout.column_count,
      card.dataset.cardId,
      height,
    );
    applyDashboardLayout();
    persistDashboardLayout();
  } else {
    card.style.minHeight = resizeOriginalMinHeight;
  }
}

function insertionPosition(column, pointerY) {
  const allCards = [...column.querySelectorAll(":scope > .section[data-card-id]")]
    .filter(card => card !== draggedCard);
  const visibleCards = allCards.filter(card => !card.hidden);
  const before = findInsertionTarget(visibleCards, pointerY);
  return {
    before,
    index: before ? allCards.indexOf(before) : allCards.length,
  };
}

function clearDragTarget() {
  dragPlaceholder?.remove();
  layoutColumns().forEach(column => column.classList.remove("drop-target"));
}

function finishPointerDrag(commit) {
  if (!draggedCard) return;
  const card = draggedCard;
  const pointerId = dragPointerId;
  const layoutKey = String(dashboardLayout.column_count);
  const moved = commit && dragTargetColumn !== null && dragTargetIndex !== null
    ? moveCardInColumns(
      dashboardLayout.layouts[layoutKey],
      card.dataset.cardId,
      dragTargetColumn,
      dragTargetIndex,
    )
    : null;

  card.classList.remove("dragging");
  card.setAttribute("aria-grabbed", "false");
  clearDragTarget();
  draggedCard = null;
  dragPlaceholder = null;
  dragPointerId = null;
  dragTargetColumn = null;
  dragTargetIndex = null;
  if (pointerId !== null && card.hasPointerCapture?.(pointerId)) {
    card.releasePointerCapture(pointerId);
  }

  if (moved) {
    dashboardLayout.layouts[layoutKey] = moved;
    applyDashboardLayout();
    persistDashboardLayout();
  } else {
    applyDashboardLayout();
  }
}

function installLayoutInteractions() {
  const dashboard = document.querySelector(".dashboard");

  // Layout commands now arrive from the app menu (Tauri "layout-menu" event)
  // instead of the removed in-window toolbar buttons.
  const onMenuCommand = async (kind) => {
    if (kind === "edit") {
      setLayoutEditing(true);
    } else if (kind === "done") {
      await layoutSaveQueue;
      setLayoutEditing(false);
    } else if (kind === "reset") {
      const revision = ++layoutRevision;
      setLayoutStatus("Resetting…", "saving");
      layoutSaveQueue = layoutSaveQueue.catch(() => {}).then(async () => {
        try {
          const reset = JSON.parse(await invoke("reset_dashboard_layout"));
          if (revision === layoutRevision) {
            dashboardLayout = reset;
            applyDashboardLayout();
            if (latestData) update(latestData);
            setLayoutStatus("Default layout restored", "saved");
          }
        } catch (error) {
          console.error("layout reset error:", error);
          if (revision === layoutRevision) {
            setLayoutStatus("Reset failed — current layout unchanged", "error");
          }
        }
      });
      await layoutSaveQueue;
    } else if (kind === "cards") {
      openCardVisibilityDialog();
    } else if (kind.startsWith("columns:")) {
      const count = Number(kind.split(":")[1]);
      if (count === dashboardLayout.column_count) return;
      dashboardLayout.layouts[String(dashboardLayout.column_count)] =
        captureActiveArrangement();
      dashboardLayout.column_count = count;
      applyDashboardLayout();
      if (latestData) update(latestData);
      persistDashboardLayout();
    }
  };
  registerLayoutMenuListener(window, onMenuCommand);

  dashboard.addEventListener("pointerdown", event => {
    if (!layoutEditing || event.button !== 0 || draggedCard || resizedCard) return;
    const card = event.target.closest(".section[data-card-id]");
    if (!card) return;
    event.preventDefault();
    const bounds = card.getBoundingClientRect();
    if (isCardResizeHandle(bounds, event.clientY)) {
      resizedCard = card;
      resizePointerId = event.pointerId;
      resizeStartY = event.clientY;
      resizeStartHeight = bounds.height;
      resizeOriginalMinHeight = card.style.minHeight;
      resizePreviewHeight = null;
      card.classList.add("resizing");
      card.setPointerCapture?.(event.pointerId);
      return;
    }
    draggedCard = card;
    dragPointerId = event.pointerId;
    dragPlaceholder = document.createElement("div");
    dragPlaceholder.className = "layout-drop-placeholder";
    dragPlaceholder.setAttribute("aria-hidden", "true");
    dragPlaceholder.style.height = `${card.getBoundingClientRect().height}px`;
    card.setAttribute("aria-grabbed", "true");
    card.classList.add("dragging");
    card.setPointerCapture?.(event.pointerId);
  });
  window.addEventListener("pointermove", event => {
    if (layoutEditing && resizedCard && event.pointerId === resizePointerId) {
      event.preventDefault();
      resizePreviewHeight = resizedCardHeight(
        resizeStartHeight,
        resizeStartY,
        event.clientY,
      );
      resizedCard.style.minHeight = `${resizePreviewHeight}px`;
      return;
    }
    if (!layoutEditing || !draggedCard || event.pointerId !== dragPointerId) return;
    event.preventDefault();
    const column = findDropColumn(document, event.clientX, event.clientY);
    if (!column || !dashboard.contains(column)) {
      clearDragTarget();
      dragTargetColumn = null;
      dragTargetIndex = null;
      return;
    }
    const columns = layoutColumns();
    columns.forEach(item => item.classList.toggle("drop-target", item === column));
    const position = insertionPosition(column, event.clientY);
    dragTargetColumn = columns.indexOf(column);
    dragTargetIndex = position.index;
    column.insertBefore(dragPlaceholder, position.before);
  });
  window.addEventListener("pointerup", event => {
    if (resizedCard && event.pointerId === resizePointerId) {
      event.preventDefault();
      finishPointerResize(true);
      return;
    }
    if (!draggedCard || event.pointerId !== dragPointerId) return;
    event.preventDefault();
    finishPointerDrag(true);
  });
  window.addEventListener("pointercancel", event => {
    if (resizedCard && event.pointerId === resizePointerId) {
      finishPointerResize(false);
      return;
    }
    if (!draggedCard || event.pointerId !== dragPointerId) return;
    finishPointerDrag(false);
  });
  window.addEventListener("blur", () => {
    finishPointerResize(false);
    finishPointerDrag(false);
  });
}

async function loadDashboardLayout() {
  try {
    dashboardLayout = JSON.parse(await invoke("get_dashboard_layout"));
  } catch (error) {
    console.error("layout load error:", error);
    dashboardLayout = fallbackDashboardLayout();
    setLayoutStatus("Using default layout — saved layout unavailable", "error");
  }
  applyDashboardLayout();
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

function updateOptionalCard(element, html, label, heading = "") {
  if (html) {
    element.classList.remove("layout-unavailable");
    element.innerHTML = `${heading}${html}`;
    element.style.display = "block";
  } else if (layoutEditing) {
    element.classList.add("layout-unavailable");
    element.innerHTML = `<h3>${escapeHTML(label)}</h3><div class="dim">Not available</div>`;
    element.style.display = "block";
  } else {
    element.classList.remove("layout-unavailable");
    element.style.display = "none";
  }
}

function update(data) {
  latestData = data;
  const hw = data.hardware_static || {};
  const status = data.hardware_status || {};
  const live = data.system_live || {};

  document.getElementById("cpu").innerHTML = renderCPU(hw, live);
  document.getElementById("memory").innerHTML = renderMemory(hw, live);

  const gpuEl = document.getElementById("gpu");
  const gpuHtml = renderGPU(hw, status);
  updateOptionalCard(gpuEl, gpuHtml, "GPU");

  const temperatureEl = document.getElementById("temperature");
  const temperatureHtml = renderTemperature(status);
  updateOptionalCard(temperatureEl, temperatureHtml, "Temperature");

  const diskEl = document.getElementById("disks");
  const diskHtml = renderDisks(hw);
  updateOptionalCard(diskEl, diskHtml, "Disks");

  const batEl = document.getElementById("battery");
  const batHtml = renderBattery(status);
  updateOptionalCard(batEl, batHtml, "Battery");

  const fanEl = document.getElementById("fans");
  const fanHtml = renderFans(status);
  updateOptionalCard(fanEl, fanHtml, "Fans");

  document.getElementById("codex").innerHTML = renderCodex(data.codex);
  document.getElementById("glm").innerHTML = renderGlm(data.glm_coding_plan);
  document.getElementById("kimi").innerHTML = renderKimi(data.kimi_coding);

  document.getElementById("load").innerHTML = renderLoad(live);
  document.getElementById("processes").innerHTML = renderProcesses(live);
  document.getElementById("network").innerHTML = renderNetwork(live);

  const portsEl = document.getElementById("ports");
  const portsHtml = renderPorts(live);
  updateOptionalCard(portsEl, portsHtml, "Ports", "<h2>Ports</h2>");
}

async function initialize() {
  await loadDashboardLayout();
  installCardVisibilityDialog();
  installLayoutInteractions();
  await refresh();
  setInterval(refresh, REFRESH_MS);
}

initialize();
