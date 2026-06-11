#include <sys_mon/json_serialize.hpp>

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

} // namespace sys_mon
