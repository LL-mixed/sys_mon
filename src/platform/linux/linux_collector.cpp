#include "platform/linux/linux_collector.hpp"
#include "platform/platform_collector.hpp"

#include <fstream>
#include <sstream>
#include <filesystem>
#include <algorithm>

namespace fs = std::filesystem;

namespace sys_mon {

namespace {

std::string readFile(const std::string& path) {
    std::ifstream ifs(path);
    if (!ifs.is_open()) {
        return {};
    }
    std::ostringstream ss;
    ss << ifs.rdbuf();
    return ss.str();
}

std::vector<std::string> readLines(const std::string& path) {
    std::ifstream ifs(path);
    if (!ifs.is_open()) {
        return {};
    }
    std::vector<std::string> lines;
    std::string line;
    while (std::getline(ifs, line)) {
        lines.push_back(line);
    }
    return lines;
}

std::vector<std::string> listDirectory(const std::string& path) {
    std::vector<std::string> entries;
    std::error_code ec;
    if (!fs::is_directory(path, ec)) {
        return entries;
    }
    for (const auto& entry : fs::directory_iterator(path, ec)) {
        entries.push_back(entry.path().filename().string());
    }
    return entries;
}

std::string extractValue(const std::string& line) {
    auto pos = line.find(':');
    if (pos == std::string::npos) {
        return {};
    }
    std::string val = line.substr(pos + 1);
    // Trim leading whitespace
    auto start = val.find_first_not_of(" \t");
    if (start == std::string::npos) {
        return {};
    }
    // Trim trailing whitespace/newline
    auto end = val.find_last_not_of(" \t\r\n");
    return val.substr(start, end - start + 1);
}

} // anonymous namespace

LinuxCollector::LinuxCollector() : sys_path_("/") {}
LinuxCollector::LinuxCollector(const std::string& fake_sys_path) : sys_path_(fake_sys_path) {}

HardwareStatic LinuxCollector::collectHardwareStatic() {
    HardwareStatic hw;

    // --- CPU ---
    std::string cpuinfo_path = sys_path_ + "proc/cpuinfo";
    auto cpu_lines = readLines(cpuinfo_path);

    bool found_vendor = false;
    bool found_model = false;
    bool found_cores = false;
    uint32_t thread_count = 0;

    for (const auto& line : cpu_lines) {
        if (!found_vendor && line.find("vendor_id") == 0) {
            hw.cpu.vendor = extractValue(line);
            found_vendor = true;
        } else if (!found_model && line.find("model name") == 0) {
            hw.cpu.model = extractValue(line);
            found_model = true;
        } else if (!found_cores && line.find("cpu cores") == 0) {
            hw.cpu.cores = static_cast<uint32_t>(std::stoul(extractValue(line)));
            found_cores = true;
        } else if (line.find("processor") == 0 && line.find(':') != std::string::npos) {
            ++thread_count;
        }
    }
    hw.cpu.threads = thread_count;

    // --- Memory ---
    std::string meminfo_path = sys_path_ + "proc/meminfo";
    auto mem_lines = readLines(meminfo_path);

    for (const auto& line : mem_lines) {
        if (line.find("MemTotal:") == 0) {
            auto val = extractValue(line);
            // Value is "NNNN kB" — extract the number before " kB"
            auto kb_pos = val.find(" kB");
            if (kb_pos != std::string::npos) {
                val = val.substr(0, kb_pos);
            }
            // Trim any remaining whitespace
            auto start = val.find_first_not_of(" \t");
            auto end = val.find_last_not_of(" \t");
            if (start != std::string::npos && end != std::string::npos) {
                val = val.substr(start, end - start + 1);
            }
            uint64_t kb = std::stoull(val);
            hw.memory.total_bytes = kb * 1024;
            break;
        }
    }

    // --- Disk enumeration ---
    std::string block_path = sys_path_ + "sys/block/";
    auto block_entries = listDirectory(block_path);

    for (const auto& dev_name : block_entries) {
        DiskInfo disk;
        disk.device = dev_name;

        // Read device model
        std::string model_path = block_path + dev_name + "/device/model";
        std::string model_content = readFile(model_path);
        if (!model_content.empty()) {
            // Trim trailing whitespace
            auto end = model_content.find_last_not_of(" \t\r\n");
            if (end != std::string::npos) {
                model_content = model_content.substr(0, end + 1);
            }
            disk.model = model_content;
        } else {
            // Try device/vendor
            std::string vendor_path = block_path + dev_name + "/device/vendor";
            std::string vendor_content = readFile(vendor_path);
            if (!vendor_content.empty()) {
                auto end = vendor_content.find_last_not_of(" \t\r\n");
                if (end != std::string::npos) {
                    vendor_content = vendor_content.substr(0, end + 1);
                }
                disk.model = vendor_content;
            }
        }

        // Read size (in 512-byte sectors)
        std::string size_path = block_path + dev_name + "/size";
        std::string size_content = readFile(size_path);
        if (!size_content.empty()) {
            // Trim trailing whitespace
            auto end = size_content.find_last_not_of(" \t\r\n");
            if (end != std::string::npos) {
                size_content = size_content.substr(0, end + 1);
            }
            try {
                uint64_t sectors = std::stoull(size_content);
                disk.capacity_bytes = sectors * 512;
            } catch (...) {
                disk.capacity_bytes = 0;
            }
        }

        // Type left empty for now
        hw.disks.push_back(disk);
    }

    // GPU left empty for now

    return hw;
}

HardwareStatus LinuxCollector::collectHardwareStatus() {
    HardwareStatus status;

    // --- CPU Temperature from hwmon ---
    std::string hwmon_path = sys_path_ + "sys/class/hwmon";
    auto hwmon_entries = listDirectory(hwmon_path);

    for (const auto& entry : hwmon_entries) {
        std::string hwmon_dir = hwmon_path + "/" + entry + "/";

        // Read temperature
        std::string temp_input_path = hwmon_dir + "temp1_input";
        std::string temp_content = readFile(temp_input_path);
        if (!temp_content.empty()) {
            try {
                auto end = temp_content.find_last_not_of(" \t\r\n");
                if (end != std::string::npos) {
                    temp_content = temp_content.substr(0, end + 1);
                }
                int millideg = std::stoi(temp_content);
                CPUTemp cpu_temp;
                cpu_temp.current = static_cast<float>(millideg) / 1000.0f;

                // Try to read max threshold
                std::string temp_max_path = hwmon_dir + "temp1_max";
                std::string max_content = readFile(temp_max_path);
                if (!max_content.empty()) {
                    end = max_content.find_last_not_of(" \t\r\n");
                    if (end != std::string::npos) {
                        max_content = max_content.substr(0, end + 1);
                    }
                    int max_millideg = std::stoi(max_content);
                    cpu_temp.max_threshold = static_cast<float>(max_millideg) / 1000.0f;
                } else {
                    cpu_temp.max_threshold = 0.0f;
                }

                status.cpu_temp = cpu_temp;
            } catch (...) {
                // Ignore parse errors
            }
        }

        // Look for fan*_input files
        auto hwmon_files = listDirectory(hwmon_dir);
        for (const auto& file : hwmon_files) {
            if (file.find("fan") == 0 && file.find("_input") != std::string::npos) {
                std::string fan_path = hwmon_dir + file;
                std::string fan_content = readFile(fan_path);
                if (!fan_content.empty()) {
                    try {
                        auto end = fan_content.find_last_not_of(" \t\r\n");
                        if (end != std::string::npos) {
                            fan_content = fan_content.substr(0, end + 1);
                        }
                        FanSpeed fan;
                        fan.rpm = static_cast<uint32_t>(std::stoul(fan_content));

                        // Try to read label
                        std::string label_file = file;
                        auto pos = label_file.find("_input");
                        if (pos != std::string::npos) {
                            label_file = label_file.substr(0, pos) + "_label";
                        }
                        std::string label_content = readFile(hwmon_dir + label_file);
                        if (!label_content.empty()) {
                            end = label_content.find_last_not_of(" \t\r\n");
                            if (end != std::string::npos) {
                                label_content = label_content.substr(0, end + 1);
                            }
                            fan.label = label_content;
                        }

                        status.fans.push_back(fan);
                    } catch (...) {
                        // Ignore parse errors
                    }
                }
            }
        }
    }

    // --- Battery from power_supply ---
    std::string ps_path = sys_path_ + "sys/class/power_supply";
    auto ps_entries = listDirectory(ps_path);

    for (const auto& entry : ps_entries) {
        std::string ps_dir = ps_path + "/" + entry + "/";

        // Check if type is "Battery" (or assume BAT* entries are batteries)
        std::string type_path = ps_dir + "type";
        std::string type_content = readFile(type_path);
        bool is_battery = false;
        if (!type_content.empty()) {
            auto end = type_content.find_last_not_of(" \t\r\n");
            if (end != std::string::npos) {
                type_content = type_content.substr(0, end + 1);
            }
            is_battery = (type_content == "Battery");
        } else {
            is_battery = (entry.find("BAT") == 0);
        }

        if (!is_battery) continue;

        std::string cap_path = ps_dir + "capacity";
        std::string cap_content = readFile(cap_path);
        if (!cap_content.empty()) {
            try {
                auto end = cap_content.find_last_not_of(" \t\r\n");
                if (end != std::string::npos) {
                    cap_content = cap_content.substr(0, end + 1);
                }
                BatteryStatus battery;
                battery.percent = static_cast<float>(std::stoul(cap_content));

                std::string state_path = ps_dir + "status";
                std::string state_content = readFile(state_path);
                if (!state_content.empty()) {
                    auto end2 = state_content.find_last_not_of(" \t\r\n");
                    if (end2 != std::string::npos) {
                        state_content = state_content.substr(0, end2 + 1);
                    }
                    battery.state = state_content;
                }

                status.battery = battery;
                break; // Use first battery found
            } catch (...) {
                // Ignore parse errors
            }
        }
    }

    // Disk health and GPU status left empty for now
    return status;
}

SystemLive LinuxCollector::collectSystemLive() {
    SystemLive live;

    // --- Load average ---
    auto loadavg_lines = readLines(sys_path_ + "proc/loadavg");
    if (!loadavg_lines.empty()) {
        std::istringstream iss(loadavg_lines[0]);
        float a1, a5, a15;
        if (iss >> a1 >> a5 >> a15) {
            live.load.avg_1m = a1;
            live.load.avg_5m = a5;
            live.load.avg_15m = a15;
        }
    }

    // --- Memory usage from meminfo ---
    auto mem_lines = readLines(sys_path_ + "proc/meminfo");
    uint64_t mem_total_kb = 0, mem_free_kb = 0, mem_available_kb = 0, cached_kb = 0;
    for (const auto& line : mem_lines) {
        auto val = extractValue(line);
        auto kb_pos = val.find(" kB");
        if (kb_pos != std::string::npos) {
            val = val.substr(0, kb_pos);
        }
        auto start = val.find_first_not_of(" \t");
        auto end = val.find_last_not_of(" \t");
        if (start != std::string::npos && end != std::string::npos) {
            val = val.substr(start, end - start + 1);
        }
        if (line.find("MemTotal:") == 0) {
            try { mem_total_kb = std::stoull(val); } catch (...) {}
        } else if (line.find("MemFree:") == 0) {
            try { mem_free_kb = std::stoull(val); } catch (...) {}
        } else if (line.find("MemAvailable:") == 0) {
            try { mem_available_kb = std::stoull(val); } catch (...) {}
        } else if (line.find("Cached:") == 0) {
            try { cached_kb = std::stoull(val); } catch (...) {}
        }
    }
    live.memory.used_bytes = (mem_total_kb - mem_free_kb - cached_kb) * 1024;
    live.memory.cached_bytes = cached_kb * 1024;
    live.memory.available_bytes = mem_available_kb * 1024;

    // --- Network interfaces from proc/net/dev ---
    auto net_lines = readLines(sys_path_ + "proc/net/dev");
    // Skip first 2 header lines
    for (size_t i = 2; i < net_lines.size(); ++i) {
        const auto& line = net_lines[i];
        auto colon_pos = line.find(':');
        if (colon_pos == std::string::npos) continue;

        // Interface name: everything before ':', trimmed
        std::string iface = line.substr(0, colon_pos);
        auto name_start = iface.find_first_not_of(" \t");
        if (name_start == std::string::npos) continue;
        iface = iface.substr(name_start);

        // Data after ':': space-separated columns
        std::istringstream data(line.substr(colon_pos + 1));
        uint64_t rx_bytes, rx_packets, rx_errs, rx_drop, rx_fifo, rx_frame, rx_compressed, rx_multicast;
        uint64_t tx_bytes, tx_packets, tx_errs, tx_drop, tx_fifo, tx_colls, tx_carrier, tx_compressed;

        if (data >> rx_bytes >> rx_packets >> rx_errs >> rx_drop >> rx_fifo
                 >> rx_frame >> rx_compressed >> rx_multicast
                 >> tx_bytes >> tx_packets >> tx_errs >> tx_drop >> tx_fifo
                 >> tx_colls >> tx_carrier >> tx_compressed) {
            NetInterface ni;
            ni.name = iface;
            ni.rx_bytes = rx_bytes;
            ni.tx_bytes = tx_bytes;
            live.net_interfaces.push_back(ni);
        }
    }

    // --- Ports from proc/net/tcp (and tcp6 if exists) ---
    auto parseTcpFile = [&](const std::string& path, const std::string& protocol) {
        auto tcp_lines = readLines(path);
        for (size_t i = 1; i < tcp_lines.size(); ++i) {
            const auto& ln = tcp_lines[i];
            std::istringstream iss(ln);
            std::string sl, local_addr, rem_addr, st;
            if (!(iss >> sl >> local_addr >> rem_addr >> st)) continue;

            // Extract port from local_address: HHHHHHHH:HHHH
            auto port_sep = local_addr.rfind(':');
            if (port_sep == std::string::npos) continue;
            uint16_t port = 0;
            try {
                port = static_cast<uint16_t>(std::stoul(local_addr.substr(port_sep + 1), nullptr, 16));
            } catch (...) {
                continue;
            }

            // Map state hex code to string
            std::string state_str;
            if (st == "0A") state_str = "LISTEN";
            else if (st == "01") state_str = "ESTABLISHED";
            else if (st == "06") state_str = "TIME_WAIT";
            else if (st == "02") state_str = "SYN_SENT";
            else if (st == "03") state_str = "SYN_RECV";
            else if (st == "04") state_str = "FIN_WAIT1";
            else if (st == "05") state_str = "FIN_WAIT2";
            else if (st == "07") state_str = "CLOSE";
            else if (st == "08") state_str = "CLOSE_WAIT";
            else if (st == "09") state_str = "LAST_ACK";
            else if (st == "0B") state_str = "CLOSING";
            else continue; // skip unknown states

            PortInfo pi;
            pi.port = port;
            pi.protocol = protocol;
            pi.state = state_str;
            pi.pid = 0; // pid not available from /proc/net/tcp
            live.ports.push_back(pi);
        }
    };

    parseTcpFile(sys_path_ + "proc/net_tcp", "tcp");
    parseTcpFile(sys_path_ + "proc/net_tcp6", "tcp6");

    // Top processes: skip for now
    return live;
}

std::unique_ptr<PlatformCollector> createPlatformCollector() {
    return std::make_unique<LinuxCollector>();
}

std::unique_ptr<PlatformCollector> createPlatformCollector(const std::string& fake_sys_path) {
    return std::make_unique<LinuxCollector>(fake_sys_path);
}

} // namespace sys_mon
