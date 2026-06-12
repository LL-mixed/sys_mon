#include "cli/tui.hpp"
#include "sys_mon/data_types.hpp"
#include <ftxui/component/component.hpp>
#include <ftxui/component/screen_interactive.hpp>
#include <ftxui/dom/elements.hpp>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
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
    if (status.cpu_temp) {
        float temp = status.cpu_temp->current;
        auto temp_color = temp > 80 ? Color::Red :
                          temp > 60 ? Color::Yellow : Color::Green;
        lines.push_back(hbox({
            text(formatFloat(temp, 0) + "°C ") | color(temp_color),
            gauge(temp / (status.cpu_temp->max_threshold > 0
                          ? status.cpu_temp->max_threshold : 100.0f))
                | color(temp_color) | flex,
        }));
    } else if (!status.thermal_pressure.empty()) {
        auto tp_color = status.thermal_pressure == "Nominal" ? Color::Green :
                        status.thermal_pressure == "Moderate" ? Color::Yellow :
                        Color::Red;
        lines.push_back(hbox({
            text("Thermal: " + status.thermal_pressure) | color(tp_color),
        }));
    }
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
        if (g.gpu_util_pct <= 0.0f && g.vram_used_bytes == 0 && g.temperature <= 0.0f) continue;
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
        if (g.temperature > 0.0f) {
            auto temp_color = g.temperature > 80 ? Color::Red :
                              g.temperature > 60 ? Color::Yellow : Color::Green;
            lines.push_back(hbox({
                text(formatFloat(g.temperature, 0) + "°C") | color(temp_color),
            }));
        }
    }
    if (lines.empty()) return vbox(Elements{});
    return window(text(" GPU "), vbox(lines));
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

Element renderLeftColumn(const HardwareStatic& hw_static,
                         const HardwareStatus& hw_status,
                         const SystemLive& system_live) {
    Elements boxes;
    boxes.push_back(renderCPU(hw_static, hw_status, system_live));
    boxes.push_back(renderMemory(hw_static, system_live));
    if (!hw_static.gpus.empty()) {
        boxes.push_back(renderGPU(hw_static, hw_status));
    }
    if (!hw_static.disks.empty()) {
        boxes.push_back(renderDisks(hw_static));
    }
    if (hw_status.battery) {
        boxes.push_back(renderBattery(hw_status));
    }
    if (!hw_status.fans.empty()) {
        boxes.push_back(renderFans(hw_status));
    }
    return vbox(boxes);
}

// === Right Column: System ===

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

Element renderRightColumn(const SystemLive& live) {
    Elements boxes;
    boxes.push_back(renderLoad(live) | yflex_shrink);
    boxes.push_back(renderTopProcesses(live) | yflex_shrink);
    boxes.push_back(renderNetwork(live) | yflex_shrink);
    if (!live.ports.empty()) {
        boxes.push_back(renderPorts(live) | yflex_shrink);
    }
    return vbox(boxes);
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

    auto screen = ScreenInteractive::Fullscreen();

    std::atomic<bool> running{true};
    std::mutex data_mutex;
    std::thread refresh_thread([&]() {
        while (running) {
            std::this_thread::sleep_for(std::chrono::seconds(interval_sec));
            if (!running) break;
            auto new_status = collector->collectHardwareStatus();
            auto new_live = collector->collectSystemLive();
            {
                std::lock_guard<std::mutex> lock(data_mutex);
                hw_status = std::move(new_status);
                system_live = std::move(new_live);
            }
            screen.PostEvent(Event::Custom);
        }
    });

    auto renderer = Renderer([&]() {
        HardwareStatus status_snapshot;
        SystemLive live_snapshot;
        {
            std::lock_guard<std::mutex> lock(data_mutex);
            status_snapshot = hw_status;
            live_snapshot = system_live;
        }
        auto title_bar = hbox({
            text(" sys_mon ") | bold | inverted,
            text(" System Monitor ") | inverted | flex,
            text(" " + std::to_string(interval_sec) + "s | q: quit ") | dim | inverted,
        });

        auto left = renderLeftColumn(hw_static, status_snapshot, live_snapshot);
        auto right = renderRightColumn(live_snapshot);

        auto content = hbox({
            left | flex,
            right | flex,
        });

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
    if (refresh_thread.joinable()) {
        refresh_thread.join();
    }

    return 0;
}

} // namespace sys_mon::cli
