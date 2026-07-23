#include "cli/tui.hpp"
#include "sys_mon/dashboard_layout.hpp"
#include "sys_mon/data_types.hpp"
#include "codex_options.hpp"
#include "composite_snapshot_source.hpp"
#include "dashboard_common.hpp"
#include "refresh_scheduler.hpp"
#include "snapshot_source.hpp"
#include "snapshot_store.hpp"
#include "glm_usage.hpp"
#include "kimi_usage.hpp"
#include <ftxui/component/component.hpp>
#include <ftxui/component/screen_interactive.hpp>
#include <ftxui/dom/elements.hpp>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <iomanip>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>

using namespace ftxui;
using namespace sys_mon;

namespace {

std::string formatBytes(uint64_t bytes) {
    const char* units[] = {"B", "KB", "MB", "GB", "TB"};
    int unit = 0;
    double size = static_cast<double>(bytes);
    while (size >= 1024.0 && unit < 4) {
        size /= 1024.0;
        unit++;
    }
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(1) << size << units[unit];
    return oss.str();
}

std::string formatFloat(double val, int precision = 1) {
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(precision) << val;
    return oss.str();
}

std::string formatCompactCount(uint64_t value) {
    const char* units[] = {"", "K", "M", "B", "T"};
    int unit = 0;
    double amount = static_cast<double>(value);
    while (amount >= 1000.0 && unit < 4) {
        amount /= 1000.0;
        ++unit;
    }
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(unit == 0 ? 0 : 1) << amount << units[unit];
    return oss.str();
}

// Trim model name to fit compact display
std::string truncate(const std::string& s, size_t max_len) {
    if (s.size() <= max_len) return s;
    return s.substr(0, max_len - 2) + "..";
}

// === Left Column: Hardware ===

Element renderCPU(const HardwareStatic& hw, const HardwareStatus& status, const SystemLive& live) {
    Elements lines;
    lines.push_back(hbox({
        text(truncate(hw.cpu.model, 36)) | bold,
    }));
    std::string cores = std::to_string(hw.cpu.cores) + "C/" +
                         std::to_string(hw.cpu.threads) + "T";
    lines.push_back(hbox({text(cores) | dim}));
    float util_pct = live.cpu_util_pct / 100.0f;
    auto util_color = util_pct > 0.9f ? Color::Red :
                      util_pct > 0.7f ? Color::Yellow : Color::Green;
    lines.push_back(hbox({
        text("Util ") | dim,
        gauge(util_pct) | color(util_color) | flex,
        text(" " + formatFloat(live.cpu_util_pct, 0) + "%") | color(util_color),
    }));
    if (!status.fans.empty()) {
        Elements fan_parts;
        for (size_t i = 0; i < status.fans.size(); ++i) {
            if (i > 0) fan_parts.push_back(text(" | ") | dim);
            fan_parts.push_back(text(status.fans[i].label + " ") | dim);
            fan_parts.push_back(text(std::to_string(status.fans[i].rpm) + " RPM"));
        }
        lines.push_back(hbox(fan_parts));
    }
    return window(text(" CPU "), vbox(lines));
}

Element renderMemory(const HardwareStatic& hw, const SystemLive& live) {
    float used_pct = 0;
    if (hw.memory.total_bytes > 0) {
        used_pct = static_cast<float>(live.memory.used_bytes) /
                   static_cast<float>(hw.memory.total_bytes);
    }
    auto mem_color = used_pct > 0.9f ? Color::Red :
                     used_pct > 0.7f ? Color::Yellow : Color::Cyan;
    return window(text(" Memory "), vbox({
        hbox({
            text(formatBytes(live.memory.used_bytes)) | bold,
            text(" / " + formatBytes(hw.memory.total_bytes)) | dim,
        }),
        hbox({
            text(formatFloat(used_pct * 100, 0) + "% ") | color(mem_color),
            gauge(used_pct) | color(mem_color) | flex,
        }),
    }));
}

Element renderGPU(const HardwareStatic& hw, const HardwareStatus& status) {
    if (hw.gpus.empty()) return vbox(Elements{});
    Elements lines;
    for (size_t i = 0; i < hw.gpus.size(); ++i) {
        if (i >= status.gpus.size()) continue;
        const auto& g = status.gpus[i];
        if (g.gpu_util_pct <= 0.0f && g.vram_used_bytes == 0) continue;
        if (!lines.empty()) lines.push_back(separator());
        lines.push_back(text(truncate(hw.gpus[i].model, 34)) | bold);
        lines.push_back(hbox({
            text("GPU "),
            gauge(g.gpu_util_pct / 100.0f) | color(Color::Green) | flex,
            text(" " + formatFloat(g.gpu_util_pct, 0) + "%"),
        }));
        lines.push_back(hbox({
            text("Mem "),
            gauge(g.mem_util_pct / 100.0f) | color(Color::Cyan) | flex,
            text(" " + formatBytes(g.vram_used_bytes) + "/" +
                 formatBytes(hw.gpus[i].vram_bytes)),
        }));
    }
    if (lines.empty()) return vbox(Elements{});
    return window(text(" GPU "), vbox(lines));
}

Element renderTemperature(const HardwareStatus& status) {
    Elements lines;
    const auto append_sensor = [&lines](const std::string& label,
                                        float temperature,
                                        float limit) {
        if (temperature <= 0.0f) return;
        const auto temp_color = temperature > 80 ? Color::Red :
                                temperature > 60 ? Color::Yellow : Color::Green;
        const float maximum = limit > 0.0f ? limit : 100.0f;
        lines.push_back(hbox({
            text(label + " ") | dim,
            gauge(std::min(temperature / maximum, 1.0f)) |
                color(temp_color) | flex,
            text(" " + formatFloat(temperature, 0) + "°C") |
                color(temp_color) | bold,
        }));
    };
    if (status.cpu_temp) {
        append_sensor("CPU", status.cpu_temp->current,
                      status.cpu_temp->max_threshold);
    }
    for (std::size_t index = 0; index < status.gpus.size(); ++index) {
        const std::string label = status.gpus.size() > 1
            ? "GPU " + std::to_string(index + 1) : "GPU";
        append_sensor(label, status.gpus[index].temperature, 100.0f);
    }
    if (!status.thermal_pressure.empty()) {
        const auto pressure_color = status.thermal_pressure == "Nominal"
            ? Color::Green
            : status.thermal_pressure == "Moderate" ? Color::Yellow
                                                       : Color::Red;
        lines.push_back(hbox({
            text("Thermal pressure ") | dim,
            text(status.thermal_pressure) | color(pressure_color),
        }));
    }
    return window(text(" Temperature "), vbox(lines));
}

Element renderDisks(const HardwareStatic& hw) {
    if (hw.disks.empty()) return vbox(Elements{});
    Elements lines;
    for (const auto& d : hw.disks) {
        uint64_t used = d.capacity_bytes > d.free_bytes ? d.capacity_bytes - d.free_bytes : 0;
        float used_pct = d.capacity_bytes > 0 ? static_cast<float>(used) / d.capacity_bytes : 0;
        auto disk_color = used_pct > 0.9f ? Color::Red :
                          used_pct > 0.7f ? Color::Yellow : Color::Cyan;
        lines.push_back(hbox({
            text(d.device + " ") | bold,
            text(d.type.empty() ? "" : "[" + d.type + "]") | dim,
        }));
        lines.push_back(hbox({
            text(formatBytes(used)) | bold,
            text(" / " + formatBytes(d.capacity_bytes)) | dim,
        }));
        lines.push_back(hbox({
            text(formatFloat(used_pct * 100, 0) + "% ") | color(disk_color),
            gauge(used_pct) | color(disk_color) | flex,
        }));
    }
    return window(text(" Disks "), vbox(lines));
}

Element renderBattery(const HardwareStatus& status) {
    if (!status.battery) return vbox(Elements{});
    float pct = status.battery->percent;
    auto bat_col = pct < 20 ? Color::Red :
                   pct < 50 ? Color::Yellow : Color::Green;
    return window(text(" Battery "), hbox({
        gauge(pct / 100.0f) | ftxui::color(bat_col) | flex,
        text(" " + std::to_string(static_cast<int>(pct)) + "% " +
             status.battery->state),
    }));
}

// Pad/align a string to exact width, right-aligned
static std::string padLeft(const std::string& s, size_t width) {
    if (s.size() >= width) return s.substr(0, width);
    return std::string(width - s.size(), ' ') + s;
}

// Pad/align a string to exact width, left-aligned
static std::string padRight(const std::string& s, size_t width) {
    if (s.size() >= width) return s.substr(0, width);
    return s + std::string(width - s.size(), ' ');
}

Element renderFans(const HardwareStatus& status) {
    if (status.fans.empty()) return vbox(Elements{});
    Elements lines;
    for (const auto& f : status.fans) {
        auto fan_color = f.rpm > 3000 ? Color::Red :
                         f.rpm > 1500 ? Color::Yellow : Color::Green;
        std::string label = f.label.empty()
                            ? "Fan" : f.label;
        // suppress duplicate whitespace in label
        std::string display_label;
        char prev = 0;
        for (char c : label) {
            if (c == ' ' && prev == ' ') continue;
            display_label += c;
            prev = c;
        }
        lines.push_back(hbox({
            text(padRight(display_label, 14)),
            text(padLeft(std::to_string(f.rpm), 5) + " RPM") | color(fan_color),
        }));
    }
    return window(text(" Fans "), vbox(lines));
}

// Compact Codex-usage panel. Mirrors the codex-usage-tui severity bands
// (>=50% green, >=25% yellow, else red) via dashboard_common, but renders in
// the sys_mon window style so it sits naturally under CPU/Memory.

// Flattens the codex_usage store state into the render-facing CodexUsage.
// Local copy of the api.cpp mapping — both stay in sync with the same
// codex_usage types.
CodexUsage toCodexUsage(const codex_usage::StoreSnapshot& store_state) {
    namespace dc = codex_usage::dashboard_common;
    CodexUsage out;
    switch (store_state.state) {
        case codex_usage::FetchState::kIdle:       out.fetch_state = CodexFetchState::Idle; break;
        case codex_usage::FetchState::kRefreshing: out.fetch_state = CodexFetchState::Refreshing; break;
        case codex_usage::FetchState::kSuccess:    out.fetch_state = CodexFetchState::Success; break;
        case codex_usage::FetchState::kFailed:     out.fetch_state = CodexFetchState::Failed; break;
    }
    out.last_error = store_state.last_error.value_or("");
    if (!store_state.last_snapshot.has_value()) return out;
    const auto& snap = *store_state.last_snapshot;
    out.available = true;
    out.remaining_percent = snap.remaining_percent;
    out.window_minutes = snap.window_minutes;
    out.reset_date = snap.reset_date;
    out.plan_type = snap.plan_type;
    if (snap.reset_credits.has_value()) {
        out.banked_count = snap.reset_credits->available_count;
        std::optional<std::time_t> earliest;
        for (const auto& credit : snap.reset_credits->credits) {
            if (!credit.is_available) continue;
            CodexBankedReset br;
            br.reset_type = credit.reset_type.value_or("");
            br.title = credit.title.value_or("");
            if (credit.expires_at.has_value()) {
                if (auto parsed = dc::parse_iso8601(*credit.expires_at)) {
                    std::time_t t = std::chrono::system_clock::to_time_t(*parsed);
                    br.expires_at = t;
                    if (!earliest.has_value() || t < *earliest) earliest = t;
                }
            }
            out.banked_resets.push_back(std::move(br));
        }
        out.banked_next_expiry = earliest;
    }
    return out;
}

Element renderCodex(const CodexUsage& codex) {
    namespace dc = codex_usage::dashboard_common;
    using TP = std::chrono::system_clock::time_point;

    auto colorFor = [](dc::Severity s) -> Color {
        switch (s) {
            case dc::Severity::kOk:       return Color::Green;
            case dc::Severity::kWarn:     return Color::Yellow;
            case dc::Severity::kCritical: return Color::Red;
        }
        return Color::Default;
    };

    Elements lines;

    // Title row: plan + a one-word fetch status badge.
    std::string plan = codex.plan_type.value_or("codex");
    std::string state_label;
    Color state_color = Color::GrayLight;
    switch (codex.fetch_state) {
        case CodexFetchState::Idle:      state_label = "idle";      break;
        case CodexFetchState::Refreshing:state_label = "…";         state_color = Color::Yellow; break;
        case CodexFetchState::Success:   state_label = "ok";        state_color = Color::Green;  break;
        case CodexFetchState::Failed:    state_label = "err";       state_color = Color::Red;    break;
    }
    lines.push_back(hbox({
        text(truncate(plan, 18)) | bold,
        filler(),
        text(state_label) | color(state_color) | dim,
    }));

    if (!codex.available) {
        // Graceful degradation: show why, dimmed.
        std::string reason = codex.last_error.empty()
            ? (codex.fetch_state == CodexFetchState::Refreshing ? "fetching…" : "unavailable")
            : truncate(codex.last_error, 34);
        lines.push_back(text(reason) | dim);
        return window(text(" Codex "), vbox(lines));
    }

    // Remaining% gauge (green/yellow/red by severity).
    int pct = std::max(0, std::min(100, codex.remaining_percent));
    dc::Severity sev = dc::severity_for_remaining(pct);
    Color pct_color = colorFor(sev);
    lines.push_back(hbox({
        text("Rem ") | dim,
        gauge(static_cast<float>(pct) / 100.0f) | color(pct_color) | flex,
        text(" " + std::to_string(pct) + "%") | color(pct_color),
    }));

    // Reset window + countdown.
    lines.push_back(hbox({
        text(dc::format_window_minutes(codex.window_minutes)) | dim,
        filler(),
        text("used " + std::to_string(100 - pct) + "%") | dim,
    }));
    if (codex.reset_date.has_value()) {
        TP reset_tp = std::chrono::system_clock::from_time_t(*codex.reset_date);
        lines.push_back(hbox({
            text("Reset in ") | dim,
            text(dc::format_in_duration(reset_tp)) | bold,
            filler(),
            text(dc::format_short_date(reset_tp)) | dim,
        }));
    }

    // Banked resets + earliest-expiry countdown.
    if (codex.banked_count > 0) {
        Elements banked_row = {
            text("Banked ") | dim,
            text(std::to_string(codex.banked_count)) | bold | color(Color::CyanLight),
        };
        if (codex.banked_next_expiry.has_value()) {
            TP exp = std::chrono::system_clock::from_time_t(*codex.banked_next_expiry);
            dc::Severity exp_sev = dc::severity_for_banked_reset(exp);
            banked_row.push_back(filler());
            banked_row.push_back(text("next in " + dc::format_in_duration(exp))
                                     | color(colorFor(exp_sev)));
        }
        lines.push_back(hbox(banked_row));
    }

    return window(text(" Codex "), vbox(lines));
}

GlmUsage toGlmUsage(const glm_usage::StoreSnapshot& store_state) {
    GlmUsage out;
    switch (store_state.state) {
        case glm_usage::FetchState::kIdle:       out.fetch_state = GlmFetchState::Idle; break;
        case glm_usage::FetchState::kRefreshing: out.fetch_state = GlmFetchState::Refreshing; break;
        case glm_usage::FetchState::kSuccess:    out.fetch_state = GlmFetchState::Success; break;
        case glm_usage::FetchState::kFailed:     out.fetch_state = GlmFetchState::Failed; break;
    }
    out.last_error = store_state.last_error;
    if (!store_state.usage.has_value()) return out;

    const auto& usage = *store_state.usage;
    out.available = true;
    out.five_hour_used_percent = usage.five_hour_used_percent;
    out.reset_date = usage.reset_at;
    out.weekly_used_percent = usage.weekly_used_percent;
    out.accumulated_tokens = usage.accumulated_tokens;
    out.accumulated_calls = usage.accumulated_calls;
    if (!usage.plan_level.empty()) out.plan_level = usage.plan_level;
    if (!usage.platform.empty()) out.platform = usage.platform;
    return out;
}

Element renderGlm(const GlmUsage& glm) {
    using TP = std::chrono::system_clock::time_point;
    Elements lines;

    std::string state_label;
    Color state_color = Color::GrayLight;
    switch (glm.fetch_state) {
        case GlmFetchState::Idle:       state_label = "idle"; break;
        case GlmFetchState::Refreshing: state_label = "…"; state_color = Color::Yellow; break;
        case GlmFetchState::Success:    state_label = "ok"; state_color = Color::Green; break;
        case GlmFetchState::Failed:     state_label = "err"; state_color = Color::Red; break;
    }
    std::string identity = glm.platform.value_or("GLM");
    if (glm.plan_level.has_value()) identity += " · " + *glm.plan_level;
    lines.push_back(hbox({
        text(truncate(identity, 22)) | bold,
        filler(),
        text(state_label) | color(state_color) | dim,
    }));

    if (!glm.available) {
        const std::string reason = glm.last_error.empty()
            ? (glm.fetch_state == GlmFetchState::Refreshing ? "fetching…" : "unavailable")
            : truncate(glm.last_error, 38);
        lines.push_back(text(reason) | dim);
        return window(text(" GLM-Coding-Plan "), vbox(lines));
    }

    const double pct = std::clamp(glm.five_hour_used_percent, 0.0, 100.0);
    const Color usage_color = pct >= 75.0 ? Color::Red
        : pct >= 50.0 ? Color::Yellow : Color::Green;
    lines.push_back(hbox({
        text("5H used ") | dim,
        gauge(static_cast<float>(pct / 100.0)) | color(usage_color) | flex,
        text(" " + formatFloat(pct) + "%") | color(usage_color),
    }));

    if (glm.reset_date.has_value()) {
        const TP reset = std::chrono::system_clock::from_time_t(*glm.reset_date);
        lines.push_back(hbox({
            text("Reset in ") | dim,
            text(codex_usage::dashboard_common::format_in_duration(reset)) | bold,
            filler(),
            text(codex_usage::dashboard_common::format_short_date(reset)) | dim,
        }));
    }
    if (glm.weekly_used_percent.has_value()) {
        lines.push_back(hbox({
            text("Weekly ") | dim,
            text(formatFloat(*glm.weekly_used_percent) + "%") | bold,
        }));
    }
    if (glm.accumulated_tokens.has_value() || glm.accumulated_calls.has_value()) {
        Elements accumulated = {text("24H ") | dim};
        if (glm.accumulated_tokens.has_value()) {
            accumulated.push_back(text(formatCompactCount(*glm.accumulated_tokens) + " tokens") | bold);
        }
        if (glm.accumulated_calls.has_value()) {
            accumulated.push_back(filler());
            accumulated.push_back(text(formatCompactCount(*glm.accumulated_calls) + " calls") | dim);
        }
        lines.push_back(hbox(accumulated));
    }

    return window(text(" GLM-Coding-Plan "), vbox(lines));
}

KimiUsage toKimiUsage(const kimi_usage::StoreSnapshot& store_state) {
    KimiUsage out;
    switch (store_state.state) {
        case kimi_usage::FetchState::kIdle:       out.fetch_state = KimiFetchState::Idle; break;
        case kimi_usage::FetchState::kRefreshing: out.fetch_state = KimiFetchState::Refreshing; break;
        case kimi_usage::FetchState::kSuccess:    out.fetch_state = KimiFetchState::Success; break;
        case kimi_usage::FetchState::kFailed:     out.fetch_state = KimiFetchState::Failed; break;
    }
    out.last_error = store_state.last_error;
    if (!store_state.usage.has_value()) return out;

    const auto& usage = *store_state.usage;
    out.available = true;
    out.weekly_used_percent = usage.weekly_used_percent;
    out.weekly_reset_date = usage.weekly_reset_at;
    out.five_hour_used_percent = usage.five_hour_used_percent;
    out.five_hour_reset_date = usage.five_hour_reset_at;
    out.extra_used_cents = usage.extra_used_cents;
    out.monthly_limit_cents = usage.monthly_limit_cents;
    out.balance_cents = usage.balance_cents;
    if (!usage.currency.empty()) out.currency = usage.currency;
    return out;
}

std::string formatKimiMoney(std::int64_t cents,
                            const std::optional<std::string>& currency) {
    std::string symbol = currency.value_or("");
    if (symbol == "CNY") symbol = "¥";
    else if (symbol == "USD") symbol = "$";
    else if (symbol == "EUR") symbol = "€";
    else if (!symbol.empty()) symbol += " ";
    return symbol + formatFloat(static_cast<double>(cents) / 100.0, 2);
}

Element renderKimi(const KimiUsage& kimi) {
    using TP = std::chrono::system_clock::time_point;
    Elements lines;

    std::string state_label;
    Color state_color = Color::GrayLight;
    switch (kimi.fetch_state) {
        case KimiFetchState::Idle:       state_label = "idle"; break;
        case KimiFetchState::Refreshing: state_label = "…"; state_color = Color::Yellow; break;
        case KimiFetchState::Success:    state_label = "ok"; state_color = Color::Green; break;
        case KimiFetchState::Failed:     state_label = "err"; state_color = Color::Red; break;
    }
    lines.push_back(hbox({
        text("Kimi Coding") | bold,
        filler(),
        text(state_label) | color(state_color) | dim,
    }));

    if (!kimi.available) {
        const std::string reason = kimi.last_error.empty()
            ? (kimi.fetch_state == KimiFetchState::Refreshing ? "fetching…" : "unavailable")
            : truncate(kimi.last_error, 38);
        lines.push_back(text(reason) | dim);
        return window(text(" Kimi-Coding "), vbox(lines));
    }

    const auto usageRow = [&](const std::string& label, double percent) {
        const double pct = std::clamp(percent, 0.0, 100.0);
        const Color usage_color = pct >= 75.0 ? Color::Red
            : pct >= 50.0 ? Color::Yellow : Color::Green;
        return hbox({
            text(label) | dim,
            gauge(static_cast<float>(pct / 100.0)) | color(usage_color) | flex,
            text(" " + formatFloat(pct) + "%") | color(usage_color),
        });
    };
    lines.push_back(usageRow("Weekly ", kimi.weekly_used_percent));
    if (kimi.five_hour_used_percent.has_value()) {
        lines.push_back(usageRow("5H     ", *kimi.five_hour_used_percent));
    }

    Elements resets;
    if (kimi.weekly_reset_date.has_value()) {
        const TP reset = std::chrono::system_clock::from_time_t(*kimi.weekly_reset_date);
        resets.push_back(text("W " + codex_usage::dashboard_common::format_in_duration(reset)) | dim);
    }
    if (kimi.five_hour_reset_date.has_value()) {
        const TP reset = std::chrono::system_clock::from_time_t(*kimi.five_hour_reset_date);
        if (!resets.empty()) resets.push_back(filler());
        resets.push_back(text("5H " + codex_usage::dashboard_common::format_in_duration(reset)) | dim);
    }
    if (!resets.empty()) lines.push_back(hbox(resets));

    Elements money;
    if (kimi.extra_used_cents.has_value()) {
        money.push_back(text("Month " + formatKimiMoney(*kimi.extra_used_cents, kimi.currency)) | bold);
    }
    if (kimi.monthly_limit_cents.has_value()) {
        money.push_back(text(" / " + formatKimiMoney(*kimi.monthly_limit_cents, kimi.currency)) | dim);
    }
    if (kimi.balance_cents.has_value()) {
        money.push_back(filler());
        money.push_back(text("Bal " + formatKimiMoney(*kimi.balance_cents, kimi.currency))
                            | color(Color::CyanLight));
    }
    if (!money.empty()) lines.push_back(hbox(money));

    return window(text(" Kimi-Coding "), vbox(lines));
}

Element renderLoad(const SystemLive& live) {
    return window(text(" Load "), hbox({
        text(formatFloat(live.load.avg_1m, 2)) | xflex,
        text("  "),
        text(formatFloat(live.load.avg_5m, 2)) | xflex,
        text("  "),
        text(formatFloat(live.load.avg_15m, 2)) | xflex,
    }));
}

Element renderTopProcesses(const SystemLive& live) {
    if (live.top_processes.empty()) return vbox(Elements{});
    int count = std::min(static_cast<int>(live.top_processes.size()), 5);
    const int W_PID = 8, W_CPU = 8, W_MEM = 8;
    Elements lines;
    lines.push_back(hbox({
        text(padLeft("PID", W_PID)) | bold,
        text(padLeft("CPU%", W_CPU)) | bold,
        text(padLeft("MEM%", W_MEM)) | bold,
        text("    Name") | bold,
    }));
    for (int i = 0; i < count; ++i) {
        const auto& p = live.top_processes[i];
        std::string cpu_str = formatFloat(p.cpu_pct, 1) + "%";
        auto cpu_decorator = p.cpu_pct > 50 ? ftxui::color(Color::Red) :
                             p.cpu_pct > 10 ? ftxui::color(Color::Yellow) :
                             nothing;
        lines.push_back(hbox({
            text(padLeft(std::to_string(p.pid), W_PID)),
            text(padLeft(cpu_str, W_CPU)) | cpu_decorator,
            text(padLeft(formatFloat(p.mem_pct, 1) + "%", W_MEM)) | dim,
            text("    " + truncate(p.name, 12)),
        }));
    }
    return window(text(" Top Processes "), vbox(lines));
}

Element renderNetwork(const SystemLive& live) {
    if (live.net_interfaces.empty()) return vbox(Elements{});
    // Filter: only show interfaces with traffic
    std::vector<const NetInterface*> active;
    for (const auto& n : live.net_interfaces) {
        if (n.rx_bytes > 0 || n.tx_bytes > 0) {
            active.push_back(&n);
        }
    }
    if (active.empty()) return vbox(Elements{});
    int max_ifaces = std::min(static_cast<int>(active.size()), 6);
    Elements lines;
    lines.push_back(hbox({
        text(padRight("Iface", 12)) | bold,
        text(padLeft("RX", 10)) | bold,
        text(" "),
        text(padLeft("TX", 10)) | bold,
    }));
    for (int i = 0; i < max_ifaces; ++i) {
        const auto* n = active[i];
        lines.push_back(hbox({
            text(padRight(n->name, 12)) | bold,
            text(padLeft(formatBytes(n->rx_bytes), 10)) | dim,
            text(" "),
            text(padLeft(formatBytes(n->tx_bytes), 10)) | dim,
        }));
    }
    return window(text(" Network "), vbox(lines));
}

Element renderPorts(const SystemLive& live) {
    if (live.ports.empty()) return vbox(Elements{});
    // Show only LISTEN ports, limit to 6
    const int W_PORT = 7, W_PROTO = 6;
    Elements lines;
    lines.push_back(hbox({
        text(padLeft("Port", W_PORT)) | bold,
        text("    "),
        text(padLeft("Proto", W_PROTO)) | bold,
        text("    Process") | bold,
    }));
    int count = 0;
    for (const auto& p : live.ports) {
        if (p.state != "LISTEN") continue;
        if (count >= 6) break;
        lines.push_back(hbox({
            text(padLeft(std::to_string(p.port), W_PORT)) | bold,
            text("    "),
            text(padLeft(p.protocol, W_PROTO)) | dim,
            text("    " + truncate(p.process_name, 16)),
        }));
        count++;
    }
    if (lines.size() <= 1) return vbox(Elements{}); // only header, no data
    return window(text(" Ports "), vbox(lines));
}

std::optional<Element> renderDashboardCard(
    const std::string& card_id,
    const HardwareStatic& hw_static,
    const HardwareStatus& hw_status,
    const SystemLive& system_live,
    const CodexUsage& codex,
    const GlmUsage& glm,
    const KimiUsage& kimi) {
    if (card_id == "cpu") return renderCPU(hw_static, hw_status, system_live);
    if (card_id == "memory") return renderMemory(hw_static, system_live);
    if (card_id == "gpu") {
        if (hw_static.gpus.empty()) return std::nullopt;
        return renderGPU(hw_static, hw_status);
    }
    if (card_id == "temperature") {
        const bool has_temperature = hw_status.cpu_temp.has_value() ||
            std::any_of(hw_status.gpus.begin(), hw_status.gpus.end(),
                        [](const GPUStatus& gpu) {
                            return gpu.temperature > 0.0f;
                        });
        if (!has_temperature && hw_status.thermal_pressure.empty()) {
            return std::nullopt;
        }
        return renderTemperature(hw_status);
    }
    if (card_id == "disks") {
        if (hw_static.disks.empty()) return std::nullopt;
        return renderDisks(hw_static);
    }
    if (card_id == "battery") {
        if (!hw_status.battery) return std::nullopt;
        return renderBattery(hw_status);
    }
    if (card_id == "fans") {
        if (hw_status.fans.empty()) return std::nullopt;
        return renderFans(hw_status);
    }
    if (card_id == "codex") return renderCodex(codex);
    if (card_id == "glm") return renderGlm(glm);
    if (card_id == "kimi") return renderKimi(kimi);
    if (card_id == "load") return renderLoad(system_live);
    if (card_id == "processes") return renderTopProcesses(system_live);
    if (card_id == "network") return renderNetwork(system_live);
    if (card_id == "ports") {
        if (system_live.ports.empty()) return std::nullopt;
        return renderPorts(system_live);
    }
    return std::nullopt;
}

Element renderDashboard(
    const DashboardLayoutConfig& layout,
    const HardwareStatic& hw_static,
    const HardwareStatus& hw_status,
    const SystemLive& system_live,
    const CodexUsage& codex,
    const GlmUsage& glm,
    const KimiUsage& kimi) {
    Elements rendered_columns;
    const auto& columns = layout.layouts.at(layout.column_count);
    for (const auto& cards : columns) {
        Elements rendered_cards;
        for (const auto& card_id : cards) {
            if (layout.hidden_cards.count(card_id) != 0) continue;
            auto card = renderDashboardCard(
                card_id, hw_static, hw_status, system_live, codex, glm, kimi);
            if (card.has_value()) {
                const bool shrink = card_id == "load" || card_id == "processes" ||
                                    card_id == "network" || card_id == "ports";
                rendered_cards.push_back(shrink ? *card | yflex_shrink : *card);
            }
        }
        rendered_columns.push_back(vbox(rendered_cards) | flex);
    }
    return hbox(rendered_columns);
}

} // anonymous namespace

namespace sys_mon::cli {

int runTUI(std::unique_ptr<PlatformCollector> collector, int interval_sec) {
    HardwareStatic hw_static;
    HardwareStatus hw_status;
    SystemLive system_live;

    hw_static = collector->collectHardwareStatic();
    hw_status = collector->collectHardwareStatus();
    system_live = collector->collectSystemLive();
    DashboardLayoutConfig dashboard_layout = loadDashboardLayout();

    auto screen = ScreenInteractive::Fullscreen();

    // Codex-usage background pipeline: CompositeSnapshotSource → SnapshotStore,
    // polled by RefreshScheduler on a 5-minute cadence. Proxy/codex-path are
    // resolved from config + env (see resolve_default_options). Constructed
    // after `screen` so the store callback can safely reference it.
    codex_usage::CompositeSnapshotSource codex_source{
        codex_usage::resolve_default_options()};
    codex_usage::SnapshotStore codex_store;
    codex_usage::RefreshScheduler codex_scheduler(
        codex_source, codex_store, std::chrono::minutes(5));
    codex_store.set_change_callback([&]() { screen.PostEvent(Event::Custom); });
    codex_scheduler.start();

    glm_usage::Monitor glm_monitor;
    glm_monitor.set_change_callback([&]() { screen.PostEvent(Event::Custom); });
    glm_monitor.start();

    kimi_usage::Monitor kimi_monitor;
    kimi_monitor.set_change_callback([&]() { screen.PostEvent(Event::Custom); });
    kimi_monitor.start();

    std::atomic<bool> running{true};
    std::mutex data_mutex;
    std::thread refresh_thread([&]() {
        while (running) {
            std::this_thread::sleep_for(std::chrono::seconds(interval_sec));
            if (!running) break;
            auto new_status = collector->collectHardwareStatus();
            auto new_live = collector->collectSystemLive();
            auto new_layout = loadDashboardLayout();
            {
                std::lock_guard<std::mutex> lock(data_mutex);
                hw_status = std::move(new_status);
                system_live = std::move(new_live);
                dashboard_layout = std::move(new_layout);
            }
            screen.PostEvent(Event::Custom);
        }
    });

    auto renderer = Renderer([&]() {
        HardwareStatus status_snapshot;
        SystemLive live_snapshot;
        CodexUsage codex_snapshot;
        GlmUsage glm_snapshot;
        KimiUsage kimi_snapshot;
        DashboardLayoutConfig layout_snapshot;
        {
            std::lock_guard<std::mutex> lock(data_mutex);
            status_snapshot = hw_status;
            live_snapshot = system_live;
            layout_snapshot = dashboard_layout;
        }
        // codex_store.snapshot() is a short mutex-locked copy — safe off the
        // render thread and cheap enough for a redraw.
        codex_snapshot = toCodexUsage(codex_store.snapshot());
        glm_snapshot = toGlmUsage(glm_monitor.snapshot());
        kimi_snapshot = toKimiUsage(kimi_monitor.snapshot());
        auto title_bar = hbox({
            text(" sys_mon ") | bold | inverted,
            text(" System Monitor ") | inverted | flex,
            text(" " + std::to_string(layout_snapshot.column_count) + "col | " +
                 std::to_string(interval_sec) + "s | q: quit ") | dim | inverted,
        });

        auto content = renderDashboard(
            layout_snapshot, hw_static, status_snapshot, live_snapshot,
            codex_snapshot, glm_snapshot, kimi_snapshot);

        return vbox({
            title_bar,
            content | flex,
        });
    });

    auto component = CatchEvent(renderer, [&](Event event) {
        if (event == Event::Character('q') || event == Event::Escape) {
            running = false;
            screen.Exit();
            return true;
        }
        return false;
    });

    screen.Loop(component);

    running = false;
    kimi_monitor.stop();
    glm_monitor.stop();
    codex_scheduler.stop();
    if (refresh_thread.joinable()) {
        refresh_thread.join();
    }

    return 0;
}

} // namespace sys_mon::cli
