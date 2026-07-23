#include "cli/args.hpp"
#include "cli/tui.hpp"
#include "sys_mon/dashboard_layout.hpp"
#include "sys_mon/monitor.hpp"
#include "sys_mon/json_serialize.hpp"
#include "platform/platform_collector.hpp"
#include "glm_usage.hpp"
#include "kimi_usage.hpp"
#include <nlohmann/json.hpp>
#include <iostream>
#include <iomanip>
#include <sstream>
#include <cstdlib>
#include <cmath>
#include <ctime>
#include <unistd.h>

using namespace sys_mon;
using namespace sys_mon::cli;

// Format helpers
static std::string formatBytes(uint64_t bytes) {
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

static void printHardwareStatic(const HardwareStatic& hw) {
    std::cout << "=== Hardware Information ===" << "\n" << "\n";

    std::cout << "CPU:" << "\n";
    std::cout << "  Model:    " << hw.cpu.model << "\n";
    std::cout << "  Vendor:   " << hw.cpu.vendor << "\n";
    std::cout << "  Cores:    " << hw.cpu.cores << "\n";
    std::cout << "  Threads:  " << hw.cpu.threads << "\n" << "\n";

    std::cout << "Memory:" << "\n";
    std::cout << "  Total:    " << formatBytes(hw.memory.total_bytes) << "\n";
    if (!hw.memory.type.empty()) std::cout << "  Type:     " << hw.memory.type << "\n";
    if (!hw.memory.speed.empty()) std::cout << "  Speed:    " << hw.memory.speed << "\n";
    std::cout << "\n";

    if (!hw.disks.empty()) {
        std::cout << "Disks:" << "\n";
        for (const auto& d : hw.disks) {
            std::cout << "  " << d.device << ": " << d.model
                      << " (" << formatBytes(d.capacity_bytes) << ")";
            if (!d.type.empty()) std::cout << " [" << d.type << "]";
            std::cout << "\n";
        }
        std::cout << "\n";
    }

    if (!hw.gpus.empty()) {
        std::cout << "GPUs:" << "\n";
        for (const auto& g : hw.gpus) {
            std::cout << "  " << g.vendor << " " << g.model;
            if (g.vram_bytes > 0) std::cout << " (" << formatBytes(g.vram_bytes) << " VRAM)";
            std::cout << "\n";
        }
        std::cout << "\n";
    }
}

static void printHardwareStatus(const HardwareStatus& status) {
    std::cout << "=== Hardware Status ===" << "\n" << "\n";

    if (status.cpu_temp) {
        std::cout << "CPU Temperature: " << std::fixed << std::setprecision(1)
                  << status.cpu_temp->current << " C"
                  << " (max: " << status.cpu_temp->max_threshold << " C)" << "\n";
    } else if (!status.thermal_pressure.empty()) {
        std::cout << "Thermal Pressure: " << status.thermal_pressure << "\n";
    }

    if (!status.fans.empty()) {
        std::cout << "Fans:" << "\n";
        for (const auto& f : status.fans) {
            std::cout << "  " << f.label << ": " << f.rpm << " RPM" << "\n";
        }
    }

    if (!status.disks.empty()) {
        std::cout << "Disk Health:" << "\n";
        for (const auto& d : status.disks) {
            std::cout << "  " << d.device << ": " << d.temperature << " C [" << d.smart_status << "]" << "\n";
        }
    }

    if (status.battery) {
        std::cout << "Battery: " << status.battery->percent << "% (" << status.battery->state << ")" << "\n";
    }

    if (!status.gpus.empty()) {
        std::cout << "GPU Status:" << "\n";
        for (const auto& g : status.gpus) {
            std::cout << "  " << g.device << ": " << g.gpu_util_pct << "% util, "
                      << g.mem_util_pct << "% mem";
            if (g.temperature > 0.0f) {
                std::cout << ", " << std::fixed << std::setprecision(0) << g.temperature << " C";
            }
            std::cout << "\n";
        }
    }
    std::cout << "\n";
}

static void printSystemLive(const SystemLive& live) {
    std::cout << "=== System Status ===" << "\n" << "\n";

    std::cout << "Load Average: " << std::fixed << std::setprecision(2)
              << live.load.avg_1m << "  " << live.load.avg_5m << "  " << live.load.avg_15m << "\n" << "\n";

    std::cout << "Memory Usage:" << "\n";
    std::cout << "  Used:      " << formatBytes(live.memory.used_bytes) << "\n";
    std::cout << "  Cached:    " << formatBytes(live.memory.cached_bytes) << "\n";
    std::cout << "  Available: " << formatBytes(live.memory.available_bytes) << "\n" << "\n";

    if (!live.top_processes.empty()) {
        std::cout << "Top Processes:" << "\n";
        std::cout << "  " << std::left << std::setw(8) << "PID"
                  << std::setw(10) << "CPU%" << std::setw(10) << "MEM%"
                  << "Name" << "\n";
        for (const auto& p : live.top_processes) {
            std::cout << "  " << std::left << std::setw(8) << p.pid
                      << std::setw(10) << std::fixed << std::setprecision(1) << p.cpu_pct
                      << std::setw(10) << p.mem_pct
                      << p.name << "\n";
        }
        std::cout << "\n";
    }

    if (!live.net_interfaces.empty()) {
        std::cout << "Network Interfaces:" << "\n";
        std::cout << "  " << std::left << std::setw(10) << "Interface"
                  << std::setw(16) << "RX" << "TX" << "\n";
        for (const auto& n : live.net_interfaces) {
            std::cout << "  " << std::left << std::setw(10) << n.name
                      << std::setw(16) << formatBytes(n.rx_bytes)
                      << formatBytes(n.tx_bytes) << "\n";
        }
        std::cout << "\n";
    }

    if (!live.ports.empty()) {
        std::cout << "Open Ports:" << "\n";
        std::cout << "  " << std::left << std::setw(8) << "Port"
                  << std::setw(10) << "Protocol" << std::setw(16) << "State"
                  << std::setw(10) << "PID"
                  << "Process" << "\n";
        for (const auto& p : live.ports) {
            std::cout << "  " << std::left << std::setw(8) << p.port
                      << std::setw(10) << p.protocol
                      << std::setw(16) << p.state
                      << std::setw(10) << p.pid
                      << p.process_name << "\n";
        }
        std::cout << "\n";
    }
}

static GlmUsage toGlmUsage(const glm_usage::UsageSnapshot& usage) {
    GlmUsage out;
    out.available = true;
    out.five_hour_used_percent = usage.five_hour_used_percent;
    out.reset_date = usage.reset_at;
    out.weekly_used_percent = usage.weekly_used_percent;
    out.accumulated_tokens = usage.accumulated_tokens;
    out.accumulated_calls = usage.accumulated_calls;
    if (!usage.plan_level.empty()) out.plan_level = usage.plan_level;
    if (!usage.platform.empty()) out.platform = usage.platform;
    out.fetch_state = GlmFetchState::Success;
    return out;
}

static std::string formatLocalTime(std::time_t value) {
    std::tm tm_value{};
    localtime_r(&value, &tm_value);
    std::ostringstream output;
    output << std::put_time(&tm_value, "%Y-%m-%d %H:%M:%S");
    return output.str();
}

static int printGlmUsage(bool json_output) {
    try {
        auto credentials = glm_usage::load_credentials();
        if (!credentials.has_value()) {
            std::cerr << "Error: GLM credentials not found in OpenCode config "
                      << "or auth; configure zai-coding-plan or set "
                      << "ZAI_API_KEY\n";
            return 1;
        }

        glm_usage::Client client;
        const GlmUsage glm = toGlmUsage(client.fetch(*credentials));
        if (json_output) {
            nlohmann::json output;
            output["glm_coding_plan"] = toJson(glm);
            std::cout << output.dump(2) << "\n";
            return 0;
        }

        std::cout << "=== GLM-Coding-Plan ===\n\n";
        if (glm.platform.has_value()) std::cout << "Platform:   " << *glm.platform << "\n";
        if (glm.plan_level.has_value()) std::cout << "Plan:       " << *glm.plan_level << "\n";
        std::cout << "5H Used:    " << std::fixed << std::setprecision(1)
                  << glm.five_hour_used_percent << "%\n";
        if (glm.reset_date.has_value()) {
            std::cout << "Reset At:   " << formatLocalTime(*glm.reset_date) << "\n";
        }
        if (glm.weekly_used_percent.has_value()) {
            std::cout << "Weekly:     " << std::fixed << std::setprecision(1)
                      << *glm.weekly_used_percent << "%\n";
        }
        if (glm.accumulated_tokens.has_value()) {
            std::cout << "24H Tokens: " << *glm.accumulated_tokens << "\n";
        }
        if (glm.accumulated_calls.has_value()) {
            std::cout << "24H Calls:  " << *glm.accumulated_calls << "\n";
        }
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Error: " << error.what() << "\n";
        return 1;
    }
}

static KimiUsage toKimiUsage(const kimi_usage::UsageSnapshot& usage) {
    KimiUsage out;
    out.available = true;
    out.weekly_used_percent = usage.weekly_used_percent;
    out.weekly_reset_date = usage.weekly_reset_at;
    out.five_hour_used_percent = usage.five_hour_used_percent;
    out.five_hour_reset_date = usage.five_hour_reset_at;
    out.extra_used_cents = usage.extra_used_cents;
    out.monthly_limit_cents = usage.monthly_limit_cents;
    out.balance_cents = usage.balance_cents;
    if (!usage.currency.empty()) out.currency = usage.currency;
    out.fetch_state = KimiFetchState::Success;
    return out;
}

static std::string formatMoney(std::int64_t cents,
                               const std::optional<std::string>& currency) {
    std::string symbol = currency.value_or("");
    if (symbol == "CNY") symbol = "¥";
    else if (symbol == "USD") symbol = "$";
    else if (symbol == "EUR") symbol = "€";
    else if (!symbol.empty()) symbol += " ";
    std::ostringstream output;
    output << symbol << std::fixed << std::setprecision(2)
           << static_cast<double>(cents) / 100.0;
    return output.str();
}

static int printKimiUsage(bool json_output) {
    try {
        kimi_usage::Client client;
        const KimiUsage kimi = toKimiUsage(client.fetch());
        if (json_output) {
            nlohmann::json output;
            output["kimi_coding"] = toJson(kimi);
            std::cout << output.dump(2) << "\n";
            return 0;
        }

        std::cout << "=== Kimi-Coding ===\n\n";
        std::cout << "Weekly Used: " << std::fixed << std::setprecision(1)
                  << kimi.weekly_used_percent << "%\n";
        if (kimi.weekly_reset_date.has_value()) {
            std::cout << "Weekly Reset: " << formatLocalTime(*kimi.weekly_reset_date) << "\n";
        }
        if (kimi.five_hour_used_percent.has_value()) {
            std::cout << "5H Used:     " << std::fixed << std::setprecision(1)
                      << *kimi.five_hour_used_percent << "%\n";
        }
        if (kimi.five_hour_reset_date.has_value()) {
            std::cout << "5H Reset:    " << formatLocalTime(*kimi.five_hour_reset_date) << "\n";
        }
        if (kimi.extra_used_cents.has_value()) {
            std::cout << "Month Used:  "
                      << formatMoney(*kimi.extra_used_cents, kimi.currency) << "\n";
        }
        if (kimi.monthly_limit_cents.has_value()) {
            std::cout << "Month Limit: "
                      << formatMoney(*kimi.monthly_limit_cents, kimi.currency) << "\n";
        }
        if (kimi.balance_cents.has_value()) {
            std::cout << "Balance:     "
                      << formatMoney(*kimi.balance_cents, kimi.currency) << "\n";
        }
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Error: " << error.what() << "\n";
        return 1;
    }
}

static void printDashboardLayout(const DashboardLayoutConfig& config) {
    std::cout << "Columns: " << config.column_count << "\n";
    const auto& columns = config.layouts.at(config.column_count);
    for (std::size_t column = 0; column < columns.size(); ++column) {
        std::cout << "  " << column + 1 << ": ";
        for (std::size_t index = 0; index < columns[column].size(); ++index) {
            if (index > 0) std::cout << ", ";
            std::cout << columns[column][index];
        }
        std::cout << "\n";
    }
    const auto& heights = config.heights.at(config.column_count);
    std::cout << "Heights: ";
    if (heights.empty()) {
        std::cout << "auto";
    } else {
        bool first = true;
        for (const auto& [card_id, height] : heights) {
            if (!first) std::cout << ", ";
            std::cout << card_id << "=" << height << "px";
            first = false;
        }
    }
    std::cout << "\n";
    std::cout << "Hidden: ";
    if (config.hidden_cards.empty()) {
        std::cout << "none";
    } else {
        bool first = true;
        for (const auto& card_id : config.hidden_cards) {
            if (!first) std::cout << ", ";
            std::cout << card_id;
            first = false;
        }
    }
    std::cout << "\n";
}

static int handleDashboardLayout(const Args& args) {
    try {
        auto config = loadDashboardLayout();
        std::string result;
        switch (args.layout_action) {
            case LayoutAction::Show:
                break;
            case LayoutAction::Columns:
                setDashboardColumnCount(config, args.layout_columns);
                saveDashboardLayout(config);
                result = "Layout set to " + std::to_string(args.layout_columns) +
                         " columns.";
                break;
            case LayoutAction::Move:
                moveDashboardCard(
                    config, args.layout_card,
                    static_cast<std::size_t>(args.layout_column - 1),
                    static_cast<std::size_t>(args.layout_index - 1));
                saveDashboardLayout(config);
                result = "Moved " + args.layout_card + " to column " +
                         std::to_string(args.layout_column) + ", position " +
                         std::to_string(args.layout_index) + ".";
                break;
            case LayoutAction::Height:
                if (args.layout_height == 0) {
                    clearDashboardCardHeight(config, args.layout_card);
                    result = "Restored " + args.layout_card +
                             " to automatic height.";
                } else {
                    setDashboardCardHeight(
                        config, args.layout_card, args.layout_height);
                    result = "Set " + args.layout_card + " height to " +
                             std::to_string(args.layout_height) + "px.";
                }
                saveDashboardLayout(config);
                break;
            case LayoutAction::Card:
                setDashboardCardVisible(
                    config, args.layout_card, args.layout_visible);
                saveDashboardLayout(config);
                result = args.layout_card +
                         (args.layout_visible ? " is now visible."
                                              : " is now hidden.");
                break;
            case LayoutAction::Reset:
                config = defaultDashboardLayout();
                saveDashboardLayout(config);
                result = "Dashboard layout reset to defaults.";
                break;
        }

        if (args.mode == Mode::Json) {
            std::cout << dashboardLayoutToJson(config) << "\n";
        } else {
            if (!result.empty()) std::cout << result << "\n";
            printDashboardLayout(config);
        }
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Error: " << error.what() << "\n";
        return 1;
    }
}

static void printUsage(const char* prog) {
    std::cout << "Usage: " << prog << " [OPTIONS] [CATEGORY]" << "\n"
              << "\n"
              << "System monitoring tool — hardware and system status at a glance." << "\n"
              << "\n"
              << "Categories:" << "\n"
              << "  hardware        Show hardware info and status only" << "\n"
              << "  system          Show system live status only" << "\n"
              << "  glm             Query GLM Coding Plan usage synchronously" << "\n"
              << "  kimi            Query Kimi Coding usage synchronously" << "\n"
              << "  layout          Show or edit the shared GUI/TUI layout" << "\n"
              << "\n"
              << "Options:" << "\n"
              << "  --json          Output in JSON format" << "\n"
              << "  --watch         Interactive TUI mode (continuous refresh)" << "\n"
              << "  --gui           Launch desktop GUI with system tray" << "\n"
              << "  --interval N    Refresh interval in seconds (default: 1, TUI only)" << "\n"
              << "  --top N         Show top N processes (default: 10)" << "\n"
              << "  --list-ports    List open ports only" << "\n"
              << "  -h, --help      Show this help message" << "\n"
              << "\n"
              << "Examples:" << "\n"
              << "  sys_mon                 Snapshot of all status" << "\n"
              << "  sys_mon --json          Full status as JSON" << "\n"
              << "  sys_mon --watch         Live TUI dashboard" << "\n"
              << "  sys_mon --gui           Desktop GUI with system tray" << "\n"
              << "  sys_mon hardware        Hardware info only" << "\n"
              << "  sys_mon system --json   System status as JSON" << "\n"
              << "  sys_mon glm --json      GLM Coding Plan usage as JSON" << "\n"
              << "  sys_mon kimi --json     Kimi Coding usage as JSON" << "\n"
              << "  sys_mon layout show     Show the active card layout" << "\n"
              << "  sys_mon layout columns 3" << "\n"
              << "  sys_mon layout move kimi --column 2 --index 1" << "\n"
              << "  sys_mon layout height kimi 320" << "\n"
              << "  sys_mon layout height kimi auto" << "\n"
              << "  sys_mon layout card temperature show" << "\n"
              << "  sys_mon layout card gpu hide" << "\n"
              << "  sys_mon layout reset    Restore the default layout" << "\n"
              << "  sys_mon --list-ports    Quick port listing" << "\n";
}

int main(int argc, char* argv[]) {
    Args args;
    try {
        args = parseArgs(argc, argv);
    } catch (const ParseError& e) {
        std::cerr << "Error: " << e.what() << "\n";
        std::cerr << "Try '" << (argc > 0 ? argv[0] : "sys_mon") << " --help' for usage." << "\n";
        return 2;
    }

    if (args.help) {
        printUsage(argc > 0 ? argv[0] : "sys_mon");
        return 0;
    }

    if (args.category == Category::Layout) {
        return handleDashboardLayout(args);
    }

    if (args.mode == Mode::Watch) {
        auto collector = createPlatformCollector();
        return runTUI(std::move(collector), args.interval);
    }

    if (args.mode == Mode::Gui) {
        // Find Tauri GUI binary relative to the executable
        std::string exe_path = argc > 0 ? argv[0] : "sys_mon";
        char* resolved = realpath(exe_path.c_str(), nullptr);
        std::string abs_exe = resolved ? resolved : exe_path;
        free(resolved);
        // Walk up to project root: build/src/cli/sys_mon -> project root
        auto pos = abs_exe.rfind('/');
        if (pos != std::string::npos) pos = abs_exe.rfind('/', pos - 1);
        if (pos != std::string::npos) pos = abs_exe.rfind('/', pos - 1);
        if (pos != std::string::npos) pos = abs_exe.rfind('/', pos - 1);
        // Try release binary first, then debug
        std::string gui_bin;
        if (pos != std::string::npos) {
            std::string root = abs_exe.substr(0, pos + 1);
            gui_bin = root + "src/tauri-app/src-tauri/target/release/sys-mon-gui";
            if (access(gui_bin.c_str(), X_OK) != 0) {
                gui_bin = root + "src/tauri-app/src-tauri/target/x86_64-unknown-linux-gnu/release/sys-mon-gui";
            }
            if (access(gui_bin.c_str(), X_OK) != 0) {
                gui_bin = root + "src/tauri-app/src-tauri/target/debug/sys-mon-gui";
            }
            if (access(gui_bin.c_str(), X_OK) != 0) {
                gui_bin = root + "src/tauri-app/src-tauri/target/x86_64-unknown-linux-gnu/debug/sys-mon-gui";
            }
        }
        if (access(gui_bin.c_str(), X_OK) != 0) {
            std::cerr << "Error: GUI binary not found. Build it first:\n"
                      << "  cd src/tauri-app && cargo tauri build\n";
            return 1;
        }
        execl(gui_bin.c_str(), "sys-mon-gui", nullptr);
        perror("exec failed");
        return 1;
    }

    if (args.category == Category::Glm) {
        return printGlmUsage(args.mode == Mode::Json);
    }
    if (args.category == Category::Kimi) {
        return printKimiUsage(args.mode == Mode::Json);
    }

    Monitor monitor;
    bool ok = true;

    // --list-ports shortcut
    if (args.list_ports) {
        monitor.collectSystemLive();
        auto live = monitor.systemLive();
        for (const auto& p : live.ports) {
            std::cout << p.port << "/" << p.protocol << " " << p.state;
            if (p.pid > 0) std::cout << " pid=" << p.pid;
            if (!p.process_name.empty()) std::cout << " proc=" << p.process_name;
            std::cout << "\n";
        }
        return 0;
    }

    // Collect based on category
    switch (args.category) {
        case Category::All:
            ok = monitor.collectAll();
            break;
        case Category::Hardware:
            ok = monitor.collectStatic();
            ok = monitor.collectHardwareStatus() && ok;
            break;
        case Category::System:
            ok = monitor.collectSystemLive();
            break;
        case Category::Glm:
        case Category::Kimi:
        case Category::Layout:
            break;
    }

    // Output based on mode
    if (args.mode == Mode::Json) {
        std::string json;
        switch (args.category) {
            case Category::All:
                json = monitor.toJson();
                break;
            case Category::Hardware: {
                nlohmann::json j;
                j["hardware_static"] = toJson(monitor.staticInfo());
                j["hardware_status"] = toJson(monitor.hwStatus());
                json = j.dump(2);
                break;
            }
            case Category::System:
                json = toJson(monitor.systemLive()).dump(2);
                break;
            case Category::Glm:
            case Category::Kimi:
            case Category::Layout:
                break;
        }
        std::cout << json << "\n";
    } else {
        // Snapshot text mode
        if (args.category == Category::All || args.category == Category::Hardware) {
            printHardwareStatic(monitor.staticInfo());
            printHardwareStatus(monitor.hwStatus());
        }
        if (args.category == Category::All || args.category == Category::System) {
            printSystemLive(monitor.systemLive());
        }
    }

    return ok ? 0 : 1;
}
