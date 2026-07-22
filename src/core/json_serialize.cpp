#include <sys_mon/json_serialize.hpp>

#include <chrono>
#include <ctime>
#include <iomanip>
#include <sstream>

namespace sys_mon {

nlohmann::json toJson(const CPUInfo& cpu) {
    return {
        {"vendor", cpu.vendor},
        {"model", cpu.model},
        {"cores", cpu.cores},
        {"threads", cpu.threads},
    };
}

nlohmann::json toJson(const MemoryInfo& memory) {
    return {
        {"total_bytes", memory.total_bytes},
        {"type", memory.type},
        {"speed", memory.speed},
    };
}

nlohmann::json toJson(const DiskInfo& disk) {
    return {
        {"device", disk.device},
        {"model", disk.model},
        {"serial", disk.serial},
        {"capacity_bytes", disk.capacity_bytes},
        {"free_bytes", disk.free_bytes},
        {"type", disk.type},
    };
}

nlohmann::json toJson(const GPUInfo& gpu) {
    return {
        {"vendor", gpu.vendor},
        {"model", gpu.model},
        {"vram_bytes", gpu.vram_bytes},
    };
}

nlohmann::json toJson(const HardwareStatic& hw) {
    nlohmann::json j;
    j["cpu"] = toJson(hw.cpu);
    j["memory"] = toJson(hw.memory);
    j["disks"] = nlohmann::json::array();
    for (const auto& d : hw.disks) {
        j["disks"].push_back(toJson(d));
    }
    j["gpus"] = nlohmann::json::array();
    for (const auto& g : hw.gpus) {
        j["gpus"].push_back(toJson(g));
    }
    return j;
}

nlohmann::json toJson(const CPUTemp& t) {
    return {
        {"current", t.current},
        {"max_threshold", t.max_threshold},
    };
}

nlohmann::json toJson(const FanSpeed& fan) {
    return {
        {"label", fan.label},
        {"rpm", fan.rpm},
    };
}

nlohmann::json toJson(const DiskHealth& disk) {
    return {
        {"device", disk.device},
        {"temperature", disk.temperature},
        {"smart_status", disk.smart_status},
    };
}

nlohmann::json toJson(const BatteryStatus& battery) {
    return {
        {"percent", battery.percent},
        {"state", battery.state},
    };
}

nlohmann::json toJson(const GPUStatus& gpu) {
    return {
        {"device", gpu.device},
        {"gpu_util_pct", gpu.gpu_util_pct},
        {"mem_util_pct", gpu.mem_util_pct},
        {"vram_used_bytes", gpu.vram_used_bytes},
        {"temperature", gpu.temperature},
    };
}

nlohmann::json toJson(const HardwareStatus& status) {
    nlohmann::json j;
    if (status.cpu_temp.has_value()) {
        j["cpu_temp"] = toJson(*status.cpu_temp);
    }
    if (!status.thermal_pressure.empty()) {
        j["thermal_pressure"] = status.thermal_pressure;
    }
    j["fans"] = nlohmann::json::array();
    for (const auto& f : status.fans) {
        j["fans"].push_back(toJson(f));
    }
    j["disks"] = nlohmann::json::array();
    for (const auto& d : status.disks) {
        j["disks"].push_back(toJson(d));
    }
    if (status.battery.has_value()) {
        j["battery"] = toJson(*status.battery);
    }
    j["gpus"] = nlohmann::json::array();
    for (const auto& g : status.gpus) {
        j["gpus"].push_back(toJson(g));
    }
    return j;
}

nlohmann::json toJson(const LoadAvg& load) {
    return {
        {"avg_1m", load.avg_1m},
        {"avg_5m", load.avg_5m},
        {"avg_15m", load.avg_15m},
    };
}

nlohmann::json toJson(const MemoryUsage& memory) {
    return {
        {"used_bytes", memory.used_bytes},
        {"cached_bytes", memory.cached_bytes},
        {"available_bytes", memory.available_bytes},
    };
}

nlohmann::json toJson(const ProcessInfo& proc) {
    return {
        {"pid", static_cast<int>(proc.pid)},
        {"name", proc.name},
        {"cpu_pct", proc.cpu_pct},
        {"mem_pct", proc.mem_pct},
    };
}

nlohmann::json toJson(const NetInterface& net) {
    return {
        {"name", net.name},
        {"rx_bytes", net.rx_bytes},
        {"tx_bytes", net.tx_bytes},
    };
}

nlohmann::json toJson(const PortInfo& port) {
    return {
        {"port", port.port},
        {"protocol", port.protocol},
        {"state", port.state},
        {"pid", static_cast<int>(port.pid)},
        {"process_name", port.process_name},
    };
}

nlohmann::json toJson(const SystemLive& live) {
    nlohmann::json j;
    j["load"] = toJson(live.load);
    j["memory"] = toJson(live.memory);
    j["cpu_util_pct"] = live.cpu_util_pct;
    j["top_processes"] = nlohmann::json::array();
    for (const auto& p : live.top_processes) {
        j["top_processes"].push_back(toJson(p));
    }
    j["net_interfaces"] = nlohmann::json::array();
    for (const auto& n : live.net_interfaces) {
        j["net_interfaces"].push_back(toJson(n));
    }
    j["ports"] = nlohmann::json::array();
    for (const auto& p : live.ports) {
        j["ports"].push_back(toJson(p));
    }
    return j;
}

// Renders a time_t as an ISO-8601 UTC string ("2026-07-29T08:00:00Z"), matching
// the format the codex-usage backend uses. Returns null when absent.
static nlohmann::json timeToIso8601(const std::optional<std::time_t>& t) {
    if (!t.has_value()) return nullptr;
    std::tm tm_value{};
    ::gmtime_r(&*t, &tm_value);
    char buf[24];
    std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &tm_value);
    return std::string(buf);
}

static const char* codexStateLabel(CodexFetchState s) {
    switch (s) {
        case CodexFetchState::Idle:      return "idle";
        case CodexFetchState::Refreshing:return "refreshing";
        case CodexFetchState::Success:   return "success";
        case CodexFetchState::Failed:    return "failed";
    }
    return "idle";
}

nlohmann::json toJson(const CodexUsage& codex) {
    nlohmann::json j;
    j["available"] = codex.available;
    j["remaining_percent"] = codex.remaining_percent;
    j["window_minutes"] = codex.window_minutes.has_value()
                             ? nlohmann::json(*codex.window_minutes) : nullptr;
    j["reset_date"] = timeToIso8601(codex.reset_date);
    j["plan_type"] = codex.plan_type.has_value()
                        ? nlohmann::json(*codex.plan_type) : nullptr;
    j["banked_count"] = codex.banked_count;
    j["banked_next_expiry"] = timeToIso8601(codex.banked_next_expiry);
    j["banked_resets"] = nlohmann::json::array();
    for (const auto& r : codex.banked_resets) {
        nlohmann::json rj;
        rj["reset_type"] = r.reset_type;
        rj["title"] = r.title;
        rj["expires_at"] = timeToIso8601(r.expires_at);
        j["banked_resets"].push_back(rj);
    }
    j["fetch_state"] = codexStateLabel(codex.fetch_state);
    j["last_error"] = codex.last_error;
    return j;
}

static const char* glmStateLabel(GlmFetchState state) {
    switch (state) {
        case GlmFetchState::Idle:       return "idle";
        case GlmFetchState::Refreshing: return "refreshing";
        case GlmFetchState::Success:    return "success";
        case GlmFetchState::Failed:     return "failed";
    }
    return "idle";
}

nlohmann::json toJson(const GlmUsage& glm) {
    nlohmann::json j;
    j["available"] = glm.available;
    j["five_hour_used_percent"] = glm.five_hour_used_percent;
    j["reset_date"] = timeToIso8601(glm.reset_date);
    j["weekly_used_percent"] = glm.weekly_used_percent.has_value()
                                    ? nlohmann::json(*glm.weekly_used_percent) : nullptr;
    j["accumulated_tokens"] = glm.accumulated_tokens.has_value()
                                  ? nlohmann::json(*glm.accumulated_tokens) : nullptr;
    j["accumulated_calls"] = glm.accumulated_calls.has_value()
                                 ? nlohmann::json(*glm.accumulated_calls) : nullptr;
    j["plan_level"] = glm.plan_level.has_value()
                          ? nlohmann::json(*glm.plan_level) : nullptr;
    j["platform"] = glm.platform.has_value()
                        ? nlohmann::json(*glm.platform) : nullptr;
    j["fetch_state"] = glmStateLabel(glm.fetch_state);
    j["last_error"] = glm.last_error;
    return j;
}

static const char* kimiStateLabel(KimiFetchState state) {
    switch (state) {
        case KimiFetchState::Idle:       return "idle";
        case KimiFetchState::Refreshing: return "refreshing";
        case KimiFetchState::Success:    return "success";
        case KimiFetchState::Failed:     return "failed";
    }
    return "idle";
}

nlohmann::json toJson(const KimiUsage& kimi) {
    nlohmann::json j;
    j["available"] = kimi.available;
    j["weekly_used_percent"] = kimi.weekly_used_percent;
    j["weekly_reset_date"] = timeToIso8601(kimi.weekly_reset_date);
    j["five_hour_used_percent"] = kimi.five_hour_used_percent.has_value()
                                        ? nlohmann::json(*kimi.five_hour_used_percent) : nullptr;
    j["five_hour_reset_date"] = timeToIso8601(kimi.five_hour_reset_date);
    j["extra_used_cents"] = kimi.extra_used_cents.has_value()
                                ? nlohmann::json(*kimi.extra_used_cents) : nullptr;
    j["monthly_limit_cents"] = kimi.monthly_limit_cents.has_value()
                                   ? nlohmann::json(*kimi.monthly_limit_cents) : nullptr;
    j["balance_cents"] = kimi.balance_cents.has_value()
                             ? nlohmann::json(*kimi.balance_cents) : nullptr;
    j["currency"] = kimi.currency.has_value()
                        ? nlohmann::json(*kimi.currency) : nullptr;
    j["fetch_state"] = kimiStateLabel(kimi.fetch_state);
    j["last_error"] = kimi.last_error;
    return j;
}

} // namespace sys_mon
