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
    oss << std::fixed << std::setprecision(1) << size << " " << units[unit];
    return oss.str();
}

std::string formatFloat(double val, int precision = 1) {
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(precision) << val;
    return oss.str();
}

Element renderHardware(const HardwareStatic& hw_static,
                       const HardwareStatus& hw_status) {
    Elements sections;

    // CPU section
    Elements cpu_elements;
    cpu_elements.push_back(text("CPU") | bold | underlined);
    cpu_elements.push_back(
        hbox({text("  Model:   "), text(hw_static.cpu.model)}));
    cpu_elements.push_back(
        hbox({text("  Vendor:  "), text(hw_static.cpu.vendor)}));
    cpu_elements.push_back(hbox(
        {text("  Cores:   "),
         text(std::to_string(hw_static.cpu.cores) + "C/" +
              std::to_string(hw_static.cpu.threads) + "T")}));

    if (hw_status.cpu_temp) {
        cpu_elements.push_back(hbox(
            {text("  Temp:    "),
             text(formatFloat(hw_status.cpu_temp->current, 1) + " C"
                  " (max: " +
                  formatFloat(hw_status.cpu_temp->max_threshold, 0) + " C)")}));
    }
    sections.push_back(vbox(cpu_elements));
    sections.push_back(separator());

    // Memory section
    Elements mem_elements;
    mem_elements.push_back(text("Memory") | bold | underlined);
    mem_elements.push_back(
        hbox({text("  Total: "), text(formatBytes(hw_static.memory.total_bytes))}));
    if (!hw_static.memory.type.empty()) {
        mem_elements.push_back(
            hbox({text("  Type:  "), text(hw_static.memory.type)}));
    }
    if (!hw_static.memory.speed.empty()) {
        mem_elements.push_back(
            hbox({text("  Speed: "), text(hw_static.memory.speed)}));
    }
    sections.push_back(vbox(mem_elements));
    sections.push_back(separator());

    // Disks section
    if (!hw_static.disks.empty()) {
        Elements disk_elements;
        disk_elements.push_back(text("Disks") | bold | underlined);
        for (const auto& d : hw_static.disks) {
            std::string label = d.device + ": " + d.model +
                                " (" + formatBytes(d.capacity_bytes) + ")";
            if (!d.type.empty()) {
                label += " [" + d.type + "]";
            }
            disk_elements.push_back(text("  " + label));
        }
        sections.push_back(vbox(disk_elements));
        sections.push_back(separator());
    }

    // GPUs section
    if (!hw_static.gpus.empty()) {
        Elements gpu_elements;
        gpu_elements.push_back(text("GPUs") | bold | underlined);
        for (const auto& g : hw_static.gpus) {
            std::string label = g.vendor + " " + g.model;
            if (g.vram_bytes > 0) {
                label += " (" + formatBytes(g.vram_bytes) + " VRAM)";
            }
            gpu_elements.push_back(text("  " + label));
        }
        sections.push_back(vbox(gpu_elements));
        sections.push_back(separator());
    }

    // Battery section
    if (hw_status.battery) {
        sections.push_back(vbox({
            text("Battery") | bold | underlined,
            hbox({text("  "),
                  text(std::to_string(static_cast<int>(hw_status.battery->percent)) +
                       "% (" + hw_status.battery->state + ")")}),
        }));
        sections.push_back(separator());
    }

    // GPU Status section
    if (!hw_status.gpus.empty()) {
        Elements gpu_status_elements;
        gpu_status_elements.push_back(text("GPU Status") | bold | underlined);
        for (const auto& g : hw_status.gpus) {
            gpu_status_elements.push_back(text(
                "  " + g.device + ": " + formatFloat(g.gpu_util_pct, 0) +
                "% util, " + formatFloat(g.mem_util_pct, 0) + "% mem, " +
                formatFloat(g.temperature, 0) + " C"));
        }
        sections.push_back(vbox(gpu_status_elements));
    }

    return vbox(sections);
}

Element renderSystem(const SystemLive& live) {
    Elements sections;

    // Load
    sections.push_back(vbox({
        text("Load Average") | bold | underlined,
        text("  " + formatFloat(live.load.avg_1m, 2) + "  " +
             formatFloat(live.load.avg_5m, 2) + "  " +
             formatFloat(live.load.avg_15m, 2)),
    }));
    sections.push_back(separator());

    // Memory
    sections.push_back(vbox({
        text("Memory Usage") | bold | underlined,
        hbox({text("  Used:      "), text(formatBytes(live.memory.used_bytes))}),
        hbox({text("  Cached:    "), text(formatBytes(live.memory.cached_bytes))}),
        hbox({text("  Available: "), text(formatBytes(live.memory.available_bytes))}),
    }));
    sections.push_back(separator());

    // Top Processes
    if (!live.top_processes.empty()) {
        Elements proc_elements;
        proc_elements.push_back(text("Top Processes") | bold | underlined);
        proc_elements.push_back(hbox({
            text("  "),
            text(std::string(8, ' ')) | flex,
            text("PID"),
            text("  "),
            text("CPU%   "),
            text("MEM%   "),
            text("Name"),
        }));
        for (const auto& p : live.top_processes) {
            proc_elements.push_back(hbox({
                text("  "),
                text(std::to_string(p.pid)) | flex,
                text("  "),
                text(formatFloat(p.cpu_pct, 1) + "%"),
                text("  "),
                text(formatFloat(p.mem_pct, 1) + "%"),
                text("  " + p.name),
            }));
        }
        sections.push_back(vbox(proc_elements));
        sections.push_back(separator());
    }

    // Network
    if (!live.net_interfaces.empty()) {
        Elements net_elements;
        net_elements.push_back(text("Network Interfaces") | bold | underlined);
        for (const auto& n : live.net_interfaces) {
            net_elements.push_back(hbox({
                text("  " + n.name + ": "),
                text("RX " + formatBytes(n.rx_bytes) + "  TX " +
                     formatBytes(n.tx_bytes)),
            }));
        }
        sections.push_back(vbox(net_elements));
        sections.push_back(separator());
    }

    // Ports
    if (!live.ports.empty()) {
        Elements port_elements;
        port_elements.push_back(text("Listening Ports") | bold | underlined);
        for (const auto& p : live.ports) {
            port_elements.push_back(hbox({
                text("  " + std::to_string(p.port) + "/" + p.protocol + " "),
                text(p.state),
                text(" pid=" + std::to_string(p.pid)) | dim,
            }));
        }
        sections.push_back(vbox(port_elements));
    }

    return vbox(sections);
}

} // anonymous namespace

namespace sys_mon::cli {

int runTUI(std::unique_ptr<PlatformCollector> collector, int interval_sec) {
    // Shared state (updated by refresh thread)
    HardwareStatic hw_static;
    HardwareStatus hw_status;
    SystemLive system_live;
    int current_tab = 0; // 0 = hardware, 1 = system

    // Initial collection
    hw_static = collector->collectHardwareStatic();
    hw_status = collector->collectHardwareStatus();
    system_live = collector->collectSystemLive();

    auto screen = ScreenInteractive::Fullscreen();

    // Timer-based refresh using a separate thread
    std::atomic<bool> running{true};
    std::thread refresh_thread([&]() {
        while (running) {
            std::this_thread::sleep_for(std::chrono::seconds(interval_sec));
            if (!running) break;
            hw_status = collector->collectHardwareStatus();
            system_live = collector->collectSystemLive();
            screen.PostEvent(Event::Custom);
        }
    });

    // Main renderer
    auto renderer = Renderer([&]() {
        auto title_bar = hbox({
            text(" sys_mon - System Monitor ") | bold | inverted | flex,
            text(" " + std::to_string(interval_sec) + "s refresh ") | dim,
        });

        auto content = (current_tab == 0)
            ? renderHardware(hw_static, hw_status)
            : renderSystem(system_live);

        auto status_bar = hbox({
            text(" h: hardware | s: system | q: quit "),
        }) | inverted;

        return vbox({
            title_bar,
            separator(),
            content | flex,
            separator(),
            status_bar,
        });
    });

    // Handle keyboard input
    auto component = CatchEvent(renderer, [&](Event event) {
        if (event == Event::Character('q') || event == Event::Escape) {
            running = false;
            screen.Exit();
            return true;
        }
        if (event == Event::Character('h')) {
            current_tab = 0;
            return true;
        }
        if (event == Event::Character('s')) {
            current_tab = 1;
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
