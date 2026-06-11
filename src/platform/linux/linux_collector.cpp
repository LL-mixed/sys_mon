#include "platform/linux/linux_collector.hpp"
#include "platform/platform_collector.hpp"

#include <fstream>
#include <sstream>
#include <filesystem>
#include <algorithm>
#include <regex>
#include <dlfcn.h>
#include <cstdlib>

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
        // Skip loop devices
        if (dev_name.find("loop") == 0) {
            continue;
        }

        DiskInfo disk;
        disk.device = dev_name;

        // Detect SSD vs HDD from rotational flag
        std::string rotational_path = block_path + dev_name + "/queue/rotational";
        std::string rotational_content = readFile(rotational_path);
        if (!rotational_content.empty()) {
            auto end = rotational_content.find_last_not_of(" \t\r\n");
            if (end != std::string::npos) {
                rotational_content = rotational_content.substr(0, end + 1);
            }
            disk.type = (rotational_content == "0") ? "SSD" : "HDD";
        }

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

    // GPU info
    collectGPUStatic(hw.gpus);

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

    // Disk health left empty for now

    // GPU status
    status.gpus = collectGPUStatus();

    return status;
}

std::vector<ProcessInfo> LinuxCollector::collectTopProcesses(int top_n) {
    std::vector<ProcessInfo> all_procs;

    // Load cached previous sample from disk (for cross-invocation delta)
    if (prev_samples_.empty()) {
        loadPrevSamples();
    }

    // Read total system ticks from /proc/stat
    uint64_t cur_system_ticks = 0;
    auto stat_lines = readLines(sys_path_ + "proc/stat");
    if (!stat_lines.empty()) {
        std::istringstream iss(stat_lines[0]);
        std::string cpu_label;
        iss >> cpu_label; // skip "cpu"
        uint64_t tick;
        while (iss >> tick) {
            cur_system_ticks += tick;
        }
    }

    uint64_t delta_system = cur_system_ticks - prev_system_ticks_;
    if (delta_system == 0) delta_system = 1;

    // Read MemTotal for memory percentage
    uint64_t mem_total_kb = 0;
    auto mem_lines = readLines(sys_path_ + "proc/meminfo");
    for (const auto& line : mem_lines) {
        if (line.find("MemTotal:") == 0) {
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
            try { mem_total_kb = std::stoull(val); } catch (...) {}
            break;
        }
    }

    // Enumerate /proc for PID directories
    std::string proc_path = sys_path_ + "proc";
    auto proc_entries = listDirectory(proc_path);
    std::regex pid_regex("^[0-9]+$");

    std::unordered_map<pid_t, ProcSample> cur_samples;

    for (const auto& entry : proc_entries) {
        if (!std::regex_match(entry, pid_regex)) {
            continue;
        }

        ProcessInfo proc;
        proc.pid = static_cast<pid_t>(std::stoi(entry));

        // Read /proc/{pid}/stat
        std::string stat_path = proc_path + "/" + entry + "/stat";
        std::string stat_content = readFile(stat_path);
        if (stat_content.empty()) continue;

        auto close_paren = stat_content.rfind(')');
        if (close_paren == std::string::npos) continue;

        auto open_paren = stat_content.find('(');
        if (open_paren == std::string::npos) continue;
        proc.name = stat_content.substr(open_paren + 1, close_paren - open_paren - 1);

        std::string after_comm = stat_content.substr(close_paren + 1);
        std::istringstream fields(after_comm);
        std::vector<std::string> tokens;
        std::string tok;
        while (fields >> tok) {
            tokens.push_back(tok);
        }

        uint64_t utime = 0, stime = 0;
        try {
            if (tokens.size() > 11) utime = std::stoull(tokens[11]);
            if (tokens.size() > 12) stime = std::stoull(tokens[12]);
        } catch (...) {
            continue;
        }

        uint64_t total_ticks = utime + stime;

        // Store current sample for next delta calculation
        cur_samples[proc.pid] = {total_ticks, cur_system_ticks};

        // Delta-based CPU%: compare with previous sample
        auto it = prev_samples_.find(proc.pid);
        if (it != prev_samples_.end()) {
            uint64_t delta_proc = total_ticks - it->second.total_ticks;
            proc.cpu_pct = static_cast<float>(delta_proc * 100) / static_cast<float>(delta_system);
        } else {
            // First sample for this process — show 0 (no delta yet)
            proc.cpu_pct = 0.0f;
        }

        // Read /proc/{pid}/status for VmRSS
        std::string status_path = proc_path + "/" + entry + "/status";
        auto status_lines = readLines(status_path);
        uint64_t vm_rss_kb = 0;
        for (const auto& sl : status_lines) {
            if (sl.find("VmRSS:") == 0) {
                auto val = extractValue(sl);
                auto kb_pos = val.find(" kB");
                if (kb_pos != std::string::npos) {
                    val = val.substr(0, kb_pos);
                }
                auto start = val.find_first_not_of(" \t");
                auto end = val.find_last_not_of(" \t");
                if (start != std::string::npos && end != std::string::npos) {
                    val = val.substr(start, end - start + 1);
                }
                try { vm_rss_kb = std::stoull(val); } catch (...) {}
                break;
            }
        }

        if (mem_total_kb > 0) {
            proc.mem_pct = static_cast<float>(vm_rss_kb * 100) / static_cast<float>(mem_total_kb);
        }

        all_procs.push_back(proc);
    }

    // Update state for next sample
    prev_samples_ = std::move(cur_samples);
    prev_system_ticks_ = cur_system_ticks;
    savePrevSamples();

    // Sort by cpu_pct descending
    std::sort(all_procs.begin(), all_procs.end(),
        [](const ProcessInfo& a, const ProcessInfo& b) {
            return a.cpu_pct > b.cpu_pct;
        });

    // Take top N
    if (static_cast<int>(all_procs.size()) > top_n) {
        all_procs.resize(top_n);
    }

    return all_procs;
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
            pi.process_name = "";
            live.ports.push_back(pi);
        }
    };

    parseTcpFile(sys_path_ + "proc/net_tcp", "tcp");
    parseTcpFile(sys_path_ + "proc/net_tcp6", "tcp6");

    // --- CPU utilization from /proc/stat ---
    auto stat_lines = readLines(sys_path_ + "proc/stat");
    uint64_t cur_cpu_total = 0, cur_cpu_idle = 0;
    for (const auto& line : stat_lines) {
        if (line.find("cpu ") == 0) {
            std::istringstream iss(line.substr(4));
            uint64_t user, nice, system, idle, iowait, irq, softirq, steal;
            if (iss >> user >> nice >> system >> idle >> iowait >> irq >> softirq >> steal) {
                cur_cpu_total = user + nice + system + idle + iowait + irq + softirq + steal;
                cur_cpu_idle  = idle + iowait;
            }
            break;
        }
    }
    if (prev_cpu_total_ > 0 && cur_cpu_total > prev_cpu_total_) {
        uint64_t total_delta = cur_cpu_total - prev_cpu_total_;
        uint64_t idle_delta  = cur_cpu_idle - prev_cpu_idle_;
        if (total_delta > 0) {
            live.cpu_util_pct = static_cast<float>(total_delta - idle_delta) /
                                static_cast<float>(total_delta) * 100.0f;
        }
    }
    prev_cpu_total_ = cur_cpu_total;
    prev_cpu_idle_  = cur_cpu_idle;

    // Top processes
    live.top_processes = collectTopProcesses(10);

    return live;
}

void LinuxCollector::collectGPUStatic(std::vector<GPUInfo>& gpus) {
    void* handle = dlopen("libnvidia-ml.so.1", RTLD_LAZY);
    if (!handle) return;

    // Function typedefs
    using nvmlInit_t = int(*)();
    using nvmlShutdown_t = int(*)();
    using nvmlDeviceGetCount_t = int(*)(unsigned int*);
    using nvmlDeviceGetHandleByIndex_t = int(*)(unsigned int, void**);
    using nvmlDeviceGetName_t = int(*)(void*, char*, unsigned int);
    struct NvmlMemory { uint64_t total; uint64_t free; uint64_t used; };
    using nvmlDeviceGetMemoryInfo_t = int(*)(void*, NvmlMemory*);

    auto fnInit = reinterpret_cast<nvmlInit_t>(dlsym(handle, "nvmlInit_v2"));
    auto fnShutdown = reinterpret_cast<nvmlShutdown_t>(dlsym(handle, "nvmlShutdown"));
    auto fnGetCount = reinterpret_cast<nvmlDeviceGetCount_t>(dlsym(handle, "nvmlDeviceGetCount_v2"));
    auto fnGetHandle = reinterpret_cast<nvmlDeviceGetHandleByIndex_t>(dlsym(handle, "nvmlDeviceGetHandleByIndex_v2"));
    auto fnGetName = reinterpret_cast<nvmlDeviceGetName_t>(dlsym(handle, "nvmlDeviceGetName"));
    auto fnGetMemInfo = reinterpret_cast<nvmlDeviceGetMemoryInfo_t>(dlsym(handle, "nvmlDeviceGetMemoryInfo"));

    if (!fnInit || !fnShutdown || !fnGetCount || !fnGetHandle || !fnGetName || !fnGetMemInfo) {
        dlclose(handle);
        return;
    }

    if (fnInit() != 0) {
        dlclose(handle);
        return;
    }

    unsigned int count = 0;
    if (fnGetCount(&count) != 0) {
        fnShutdown();
        dlclose(handle);
        return;
    }

    for (unsigned int i = 0; i < count; ++i) {
        void* dev_handle = nullptr;
        if (fnGetHandle(i, &dev_handle) != 0) continue;

        GPUInfo gpu;
        gpu.vendor = "NVIDIA";

        char name[256] = {};
        fnGetName(dev_handle, name, sizeof(name));
        gpu.model = name;

        NvmlMemory mem = {};
        fnGetMemInfo(dev_handle, &mem);
        gpu.vram_bytes = mem.total;

        gpus.push_back(gpu);
    }

    fnShutdown();
    dlclose(handle);
}

std::vector<GPUStatus> LinuxCollector::collectGPUStatus() {
    std::vector<GPUStatus> result;

    void* handle = dlopen("libnvidia-ml.so.1", RTLD_LAZY);
    if (!handle) {
        // Try sysfs fallback: check /sys/class/drm/card*/device/uevent for DRIVER=nvidia
        std::string drm_path = sys_path_ + "sys/class/drm";
        auto drm_entries = listDirectory(drm_path);
        for (const auto& entry : drm_entries) {
            if (entry.find("card") != 0) continue;
            std::string uevent_path = drm_path + "/" + entry + "/device/uevent";
            auto uevent_content = readFile(uevent_path);
            if (uevent_content.find("DRIVER=nvidia") == std::string::npos) continue;

            // Basic info from sysfs — limited data available
            GPUStatus gs;
            gs.device = entry;
            gs.gpu_util_pct = 0.0f;
            gs.mem_util_pct = 0.0f;
            gs.vram_used_bytes = 0;
            gs.temperature = 0.0f;
            result.push_back(gs);
        }
        return result;
    }

    // Function typedefs
    using nvmlInit_t = int(*)();
    using nvmlShutdown_t = int(*)();
    using nvmlDeviceGetCount_t = int(*)(unsigned int*);
    using nvmlDeviceGetHandleByIndex_t = int(*)(unsigned int, void**);
    using nvmlDeviceGetName_t = int(*)(void*, char*, unsigned int);

    struct NvmlUtilization { unsigned int gpu; unsigned int memory; };
    using nvmlDeviceGetUtilization_t = int(*)(void*, NvmlUtilization*);

    struct NvmlMemory { uint64_t total; uint64_t free; uint64_t used; };
    using nvmlDeviceGetMemoryInfo_t = int(*)(void*, NvmlMemory*);

    // NVML_TEMPERATURE_GPU = 0
    using nvmlDeviceGetTemperature_t = int(*)(void*, unsigned int, unsigned int*);

    auto fnInit = reinterpret_cast<nvmlInit_t>(dlsym(handle, "nvmlInit_v2"));
    auto fnShutdown = reinterpret_cast<nvmlShutdown_t>(dlsym(handle, "nvmlShutdown"));
    auto fnGetCount = reinterpret_cast<nvmlDeviceGetCount_t>(dlsym(handle, "nvmlDeviceGetCount_v2"));
    auto fnGetHandle = reinterpret_cast<nvmlDeviceGetHandleByIndex_t>(dlsym(handle, "nvmlDeviceGetHandleByIndex_v2"));
    auto fnGetName = reinterpret_cast<nvmlDeviceGetName_t>(dlsym(handle, "nvmlDeviceGetName"));
    auto fnGetUtil = reinterpret_cast<nvmlDeviceGetUtilization_t>(dlsym(handle, "nvmlDeviceGetUtilizationRates"));
    auto fnGetMemInfo = reinterpret_cast<nvmlDeviceGetMemoryInfo_t>(dlsym(handle, "nvmlDeviceGetMemoryInfo"));
    auto fnGetTemp = reinterpret_cast<nvmlDeviceGetTemperature_t>(dlsym(handle, "nvmlDeviceGetTemperature"));

    if (!fnInit || !fnShutdown || !fnGetCount || !fnGetHandle) {
        dlclose(handle);
        return result;
    }

    if (fnInit() != 0) {
        dlclose(handle);
        return result;
    }

    unsigned int count = 0;
    if (fnGetCount(&count) != 0) {
        fnShutdown();
        dlclose(handle);
        return result;
    }

    for (unsigned int i = 0; i < count; ++i) {
        void* dev_handle = nullptr;
        if (fnGetHandle(i, &dev_handle) != 0) continue;

        GPUStatus gs;
        gs.device = "nvidia" + std::to_string(i);
        gs.gpu_util_pct = 0.0f;
        gs.mem_util_pct = 0.0f;
        gs.vram_used_bytes = 0;
        gs.temperature = 0.0f;

        if (fnGetUtil) {
            NvmlUtilization util = {};
            if (fnGetUtil(dev_handle, &util) == 0) {
                gs.gpu_util_pct = static_cast<float>(util.gpu);
                gs.mem_util_pct = static_cast<float>(util.memory);
            }
        }

        if (fnGetMemInfo) {
            NvmlMemory mem = {};
            if (fnGetMemInfo(dev_handle, &mem) == 0) {
                gs.vram_used_bytes = mem.used;
            }
        }

        if (fnGetTemp) {
            unsigned int temp = 0;
            if (fnGetTemp(dev_handle, 0 /* NVML_TEMPERATURE_GPU */, &temp) == 0) {
                gs.temperature = static_cast<float>(temp);
            }
        }

        result.push_back(gs);
    }

    fnShutdown();
    dlclose(handle);
    return result;
}

std::unique_ptr<PlatformCollector> createPlatformCollector() {
    return std::make_unique<LinuxCollector>();
}

std::unique_ptr<PlatformCollector> createPlatformCollector(const std::string& fake_sys_path) {
    return std::make_unique<LinuxCollector>(fake_sys_path);
}

static std::string getCachePath() {
    const char* tmpdir = std::getenv("XDG_CACHE_HOME");
    if (!tmpdir || tmpdir[0] == '\0') tmpdir = std::getenv("HOME");
    if (!tmpdir || tmpdir[0] == '\0') tmpdir = "/tmp";
    return std::string(tmpdir) + "/.sys_mon_proc_cache";
}

void LinuxCollector::loadPrevSamples() {
    auto path = getCachePath();
    std::ifstream f(path, std::ios::binary);
    if (!f.is_open()) return;

    uint64_t sys_ticks;
    f.read(reinterpret_cast<char*>(&sys_ticks), sizeof(sys_ticks));
    if (!f) return;
    prev_system_ticks_ = sys_ticks;

    uint32_t count;
    f.read(reinterpret_cast<char*>(&count), sizeof(count));
    if (!f) return;

    for (uint32_t i = 0; i < count; ++i) {
        int32_t pid;
        uint64_t ticks, st;
        f.read(reinterpret_cast<char*>(&pid), sizeof(pid));
        f.read(reinterpret_cast<char*>(&ticks), sizeof(ticks));
        f.read(reinterpret_cast<char*>(&st), sizeof(st));
        if (!f) return;
        prev_samples_[pid] = {ticks, st};
    }
}

void LinuxCollector::savePrevSamples() const {
    auto path = getCachePath();
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    if (!f.is_open()) return;

    f.write(reinterpret_cast<const char*>(&prev_system_ticks_), sizeof(prev_system_ticks_));
    uint32_t count = static_cast<uint32_t>(prev_samples_.size());
    f.write(reinterpret_cast<const char*>(&count), sizeof(count));

    for (const auto& [pid, sample] : prev_samples_) {
        f.write(reinterpret_cast<const char*>(&pid), sizeof(pid));
        f.write(reinterpret_cast<const char*>(&sample.total_ticks), sizeof(sample.total_ticks));
        f.write(reinterpret_cast<const char*>(&sample.system_ticks), sizeof(sample.system_ticks));
    }
}

} // namespace sys_mon
