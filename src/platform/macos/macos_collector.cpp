#include "platform/macos/macos_collector.hpp"
#include "platform/platform_collector.hpp"

#include <fstream>
#include <sstream>
#include <algorithm>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <map>
#include <sys/sysctl.h>
#include <sys/types.h>
#include <mach/mach.h>
#include <mach/mach_host.h>
#include <mach/mach_time.h>
#include <libproc.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <notify.h>

#ifdef __APPLE__
#include <IOKit/IOKitLib.h>
#include <CoreFoundation/CoreFoundation.h>
#endif

namespace sys_mon {

namespace {

std::string runCommand(const std::string& cmd) {
    FILE* pipe = popen(cmd.c_str(), "r");
    if (!pipe) return {};
    char buffer[256];
    std::string result;
    while (fgets(buffer, sizeof(buffer), pipe)) {
        result += buffer;
    }
    pclose(pipe);
    return result;
}

std::vector<std::string> splitLines(const std::string& text) {
    std::vector<std::string> lines;
    std::istringstream ss(text);
    std::string line;
    while (std::getline(ss, line)) {
        lines.push_back(line);
    }
    return lines;
}

std::string trim(const std::string& s) {
    auto start = s.find_first_not_of(" \t\r\n");
    if (start == std::string::npos) return {};
    auto end = s.find_last_not_of(" \t\r\n");
    return s.substr(start, end - start + 1);
}

uint64_t getWallTimeNs() {
    static mach_timebase_info_data_t tb = {0, 0};
    if (tb.denom == 0) {
        mach_timebase_info(&tb);
    }
    uint64_t abs = mach_absolute_time();
    return abs * tb.numer / tb.denom;
}

} // anonymous namespace

// === HardwareStatic ===

HardwareStatic MacOSCollector::collectHardwareStatic() {
    HardwareStatic hw;

    // --- CPU ---
    char brand[256] = {};
    size_t brand_len = sizeof(brand);
    sysctlbyname("machdep.cpu.brand_string", brand, &brand_len, nullptr, 0);
    hw.cpu.model = brand;

    // Detect Apple Silicon vs Intel
    bool is_apple_silicon = (hw.cpu.model.find("Apple") == 0);
    hw.cpu.vendor = is_apple_silicon ? "Apple" : "Intel";

    uint32_t physcpu = 0, logcpu = 0;
    size_t len = sizeof(physcpu);
    sysctlbyname("hw.physicalcpu", &physcpu, &len, nullptr, 0);
    len = sizeof(logcpu);
    sysctlbyname("hw.logicalcpu", &logcpu, &len, nullptr, 0);
    hw.cpu.cores = physcpu;
    hw.cpu.threads = logcpu;

    // --- Memory ---
    uint64_t memsize = 0;
    len = sizeof(memsize);
    sysctlbyname("hw.memsize", &memsize, &len, nullptr, 0);
    hw.memory.total_bytes = memsize;

    // Memory type from system_profiler
    auto mem_output = runCommand("system_profiler SPMemoryDataType 2>/dev/null");
    auto mem_lines = splitLines(mem_output);
    for (const auto& line : mem_lines) {
        auto trimmed = trim(line);
        if (trimmed.find("Type:") == 0) {
            hw.memory.type = trim(trimmed.substr(5));
        } else if (trimmed.find("Speed:") == 0) {
            hw.memory.speed = trim(trimmed.substr(6));
        }
    }

    // --- Disk ---
    auto disk_output = runCommand("system_profiler SPStorageDataType 2>/dev/null");
    auto disk_lines = splitLines(disk_output);

    struct DriveEntry {
        std::string device_name;
        std::string medium_type;
        std::string protocol;
        bool internal = false;
        uint64_t capacity = 0;
    };
    std::map<std::string, DriveEntry> drive_map;

    DriveEntry current_drive;
    std::string current_bsd;
    uint64_t current_capacity = 0;
    bool in_physical_drive = false;
    bool in_volume = false;

    for (const auto& line : disk_lines) {
        auto trimmed = trim(line);

        // New volume section: starts with an indented name ending in ':'
        if (trimmed.size() > 1 && trimmed.back() == ':'
            && trimmed.find(' ') != std::string::npos
            && line.find("    ") == 0 && line.find("     ") != 0
            && trimmed != "Physical Drive:") {
            // Save previous drive if it's internal and significant
            if (in_physical_drive && !current_drive.device_name.empty()
                && current_drive.internal && current_capacity > 1024ULL * 1024 * 1024) {
                auto& entry = drive_map[current_drive.device_name];
                if (current_capacity > entry.capacity) {
                    entry = current_drive;
                    entry.capacity = current_capacity;
                }
            }
            in_volume = true;
            in_physical_drive = false;
            current_capacity = 0;
            current_drive = {};
        }

        if (trimmed.find("Capacity:") == 0) {
            auto paren = trimmed.find('(');
            if (paren != std::string::npos) {
                auto close = trimmed.find(" bytes)", paren);
                if (close != std::string::npos) {
                    std::string num = trimmed.substr(paren + 1, close - paren - 1);
                    num.erase(std::remove(num.begin(), num.end(), ','), num.end());
                    try { current_capacity = std::stoull(num); } catch (...) {}
                }
            }
        } else if (trimmed == "Physical Drive:") {
            in_physical_drive = true;
        } else if (in_physical_drive) {
            if (trimmed.find("Device Name:") == 0) {
                current_drive.device_name = trim(trimmed.substr(12));
            } else if (trimmed.find("Medium Type:") == 0) {
                current_drive.medium_type = trim(trimmed.substr(12));
            } else if (trimmed.find("Protocol:") == 0) {
                current_drive.protocol = trim(trimmed.substr(9));
            } else if (trimmed.find("Internal:") == 0) {
                current_drive.internal = (trimmed.find("Yes") != std::string::npos);
            }
        }
    }

    // Save last drive
    if (in_physical_drive && !current_drive.device_name.empty()
        && current_drive.internal && current_capacity > 1024ULL * 1024 * 1024) {
        auto& entry = drive_map[current_drive.device_name];
        if (current_capacity > entry.capacity) {
            entry = current_drive;
            entry.capacity = current_capacity;
        }
    }

    for (auto& [name, entry] : drive_map) {
        DiskInfo disk;
        disk.device = "apple-ssd";
        disk.model = entry.device_name;
        disk.type = entry.medium_type.empty() ? "SSD" : entry.medium_type;
        disk.capacity_bytes = entry.capacity;
        hw.disks.push_back(disk);
    }

    // --- GPU ---
    auto gpu_output = runCommand("system_profiler SPDisplaysDataType 2>/dev/null");
    auto gpu_lines = splitLines(gpu_output);

    std::string gpu_model;
    std::string gpu_vendor;

    for (const auto& line : gpu_lines) {
        auto trimmed = trim(line);

        if (trimmed.find("Chipset Model:") == 0) {
            gpu_model = trim(trimmed.substr(14));
        } else if (trimmed.find("Vendor:") == 0) {
            auto paren = trimmed.find('(');
            if (paren != std::string::npos) {
                gpu_vendor = trim(trimmed.substr(7, paren - 7));
            } else {
                gpu_vendor = trim(trimmed.substr(7));
            }
        }
    }

    if (!gpu_model.empty()) {
        GPUInfo gpu;
        gpu.vendor = gpu_vendor.empty() ? (is_apple_silicon ? "Apple" : "Unknown") : gpu_vendor;
        gpu.model = gpu_model;
        // Apple Silicon: unified memory, GPU shares system RAM
        gpu.vram_bytes = is_apple_silicon ? memsize : 0;
        hw.gpus.push_back(gpu);
    }

    return hw;
}

// === HardwareStatus ===

HardwareStatus MacOSCollector::collectHardwareStatus() {
    HardwareStatus status;

    // --- CPU/GPU Temperature ---
    // Apple Silicon: temperature sensors are locked by EventSystem.
    // Fall back to thermal pressure level via Darwin notification system.

    // --- Thermal Pressure ---
    {
        int token = 0;
        uint32_t reg = notify_register_check("com.apple.system.thermalpressurelevel", &token);
        if (reg == NOTIFY_STATUS_OK) {
            uint64_t state = 0;
            notify_get_state(token, &state);
            notify_cancel(token);
            static const char* levels[] = {"Nominal", "Moderate", "Heavy", "Trapping", "Sleeping"};
            if (state < 5) status.thermal_pressure = levels[state];
        }
    }

    // --- Battery via IOKit AppleSmartBattery ---
    CFMutableDictionaryRef bat_matching = IOServiceMatching("AppleSmartBattery");
    if (bat_matching) {
        io_iterator_t iter = 0;
        if (IOServiceGetMatchingServices(kIOMainPortDefault, bat_matching, &iter) == kIOReturnSuccess) {
            io_object_t bat_service;
            while ((bat_service = IOIteratorNext(iter)) != 0) {
                CFMutableDictionaryRef props = nullptr;
                if (IORegistryEntryCreateCFProperties(bat_service, &props, kCFAllocatorDefault, 0) == kIOReturnSuccess) {
                    BatteryStatus battery;

                    auto readInt = [&](const char* key) -> int64_t {
                        CFStringRef cfkey = CFStringCreateWithCString(kCFAllocatorDefault, key, kCFStringEncodingUTF8);
                        CFNumberRef val = (CFNumberRef)CFDictionaryGetValue(props, cfkey);
                        CFRelease(cfkey);
                        int64_t result = 0;
                        if (val && CFGetTypeID(val) == CFNumberGetTypeID()) {
                            CFNumberGetValue(val, kCFNumberSInt64Type, &result);
                        }
                        return result;
                    };

                    auto readBool = [&](const char* key) -> bool {
                        CFStringRef cfkey = CFStringCreateWithCString(kCFAllocatorDefault, key, kCFStringEncodingUTF8);
                        CFBooleanRef val = (CFBooleanRef)CFDictionaryGetValue(props, cfkey);
                        CFRelease(cfkey);
                        if (val && CFGetTypeID(val) == CFBooleanGetTypeID()) {
                            return CFBooleanGetValue(val);
                        }
                        return false;
                    };

                    int64_t current_cap = readInt("CurrentCapacity");
                    int64_t max_cap = readInt("MaxCapacity");
                    bool is_charging = readBool("IsCharging");
                    bool external = readBool("ExternalConnected");

                    if (max_cap > 0) {
                        battery.percent = static_cast<float>(current_cap * 100) / static_cast<float>(max_cap);
                    } else {
                        battery.percent = static_cast<float>(current_cap);
                    }

                    if (is_charging) {
                        battery.state = "charging";
                    } else if (external) {
                        battery.state = "full";
                    } else {
                        battery.state = "discharging";
                    }

                    status.battery = battery;
                    CFRelease(props);
                }
                IOObjectRelease(bat_service);
                break; // Use first battery found
            }
            IOObjectRelease(iter);
        }
    }

    // --- GPU Status ---
    // Apple Silicon GPU metrics require root (powermetrics).
    // Report static info with zero utilization.
    auto gpu_output = runCommand("system_profiler SPDisplaysDataType 2>/dev/null");
    auto gpu_lines = splitLines(gpu_output);
    std::string gpu_model;
    for (const auto& line : gpu_lines) {
        auto trimmed = trim(line);
        if (trimmed.find("Chipset Model:") == 0) {
            gpu_model = trim(trimmed.substr(14));
        }
    }
    if (!gpu_model.empty()) {
        GPUStatus gs;
        gs.device = gpu_model;
        gs.gpu_util_pct = 0.0f;
        gs.mem_util_pct = 0.0f;
        gs.vram_used_bytes = 0;
        gs.temperature = 0.0f;
        status.gpus.push_back(gs);
    }

    return status;
}

// === SystemLive ===

std::vector<ProcessInfo> MacOSCollector::collectTopProcesses(int top_n) {
    std::vector<ProcessInfo> all_procs;

    if (prev_samples_.empty()) {
        loadPrevSamples();
    }

    // Get number of CPUs for normalization
    if (num_cpus_ == 0) {
        uint32_t logcpu = 0;
        size_t len = sizeof(logcpu);
        sysctlbyname("hw.logicalcpu", &logcpu, &len, nullptr, 0);
        num_cpus_ = logcpu > 0 ? logcpu : 1;
    }

    uint64_t cur_wall_ns = getWallTimeNs();
    uint64_t delta_wall_ns = cur_wall_ns - prev_wall_ns_;
    if (delta_wall_ns == 0) delta_wall_ns = 1;

    // Get total memory for mem%
    uint64_t total_mem = 0;
    size_t len = sizeof(total_mem);
    sysctlbyname("hw.memsize", &total_mem, &len, nullptr, 0);

    // Enumerate processes
    int buf_size = proc_listpids(PROC_ALL_PIDS, 0, nullptr, 0);
    if (buf_size <= 0) return all_procs;

    std::vector<pid_t> pids(buf_size / sizeof(pid_t));
    buf_size = proc_listpids(PROC_ALL_PIDS, 0, pids.data(), buf_size);
    if (buf_size <= 0) return all_procs;

    size_t pid_count = buf_size / sizeof(pid_t);
    std::unordered_map<pid_t, ProcSample> cur_samples;

    for (size_t i = 0; i < pid_count; ++i) {
        pid_t pid = pids[i];
        if (pid <= 0) continue;

        // Get process name
        char name_buf[256] = {};
        if (proc_name(pid, name_buf, sizeof(name_buf)) <= 0) continue;

        // Get task info
        struct proc_taskinfo pti;
        if (proc_pidinfo(pid, PROC_PIDTASKINFO, 0, &pti, sizeof(pti)) <= 0) continue;

        ProcessInfo proc;
        proc.pid = pid;
        proc.name = name_buf;

        uint64_t total_ns = pti.pti_total_user + pti.pti_total_system;
        cur_samples[pid] = {total_ns, cur_wall_ns};

        // Delta-based CPU%
        auto it = prev_samples_.find(pid);
        if (it != prev_samples_.end()) {
            uint64_t delta_proc = total_ns - it->second.total_ns;
            // Normalize: 100% = one core fully used
            proc.cpu_pct = static_cast<float>(delta_proc) / static_cast<float>(delta_wall_ns) * 100.0f;
        } else {
            proc.cpu_pct = 0.0f;
        }

        // Memory%
        if (total_mem > 0) {
            proc.mem_pct = static_cast<float>(pti.pti_resident_size * 100) / static_cast<float>(total_mem);
        }

        all_procs.push_back(proc);
    }

    prev_samples_ = std::move(cur_samples);
    prev_wall_ns_ = cur_wall_ns;
    savePrevSamples();

    std::sort(all_procs.begin(), all_procs.end(),
        [](const ProcessInfo& a, const ProcessInfo& b) {
            return a.cpu_pct > b.cpu_pct;
        });

    if (static_cast<int>(all_procs.size()) > top_n) {
        all_procs.resize(top_n);
    }

    return all_procs;
}

SystemLive MacOSCollector::collectSystemLive() {
    SystemLive live;

    // --- Load average ---
    double load[3] = {};
    if (getloadavg(load, 3) == 3) {
        live.load.avg_1m = static_cast<float>(load[0]);
        live.load.avg_5m = static_cast<float>(load[1]);
        live.load.avg_15m = static_cast<float>(load[2]);
    }

    // --- Memory usage via host_statistics64 ---
    uint64_t page_size = 0;
    size_t ps_len = sizeof(page_size);
    sysctlbyname("vm.pagesize", &page_size, &ps_len, nullptr, 0);
    if (page_size == 0) page_size = 4096;

    vm_statistics64_data_t vm_stats;
    mach_msg_type_number_t count = HOST_VM_INFO64_COUNT;
    if (host_statistics64(mach_host_self(), HOST_VM_INFO64,
                          reinterpret_cast<host_info64_t>(&vm_stats), &count) == KERN_SUCCESS) {
        uint64_t free_count = vm_stats.free_count;
        uint64_t active_count = vm_stats.active_count;
        uint64_t inactive_count = vm_stats.inactive_count;
        uint64_t wired_count = vm_stats.wire_count;
        uint64_t compressed_count = vm_stats.compressor_page_count;

        uint64_t total = active_count + inactive_count + wired_count + free_count + compressed_count;
        (void)total;

        live.memory.used_bytes = (active_count + wired_count) * page_size;
        live.memory.cached_bytes = (inactive_count + compressed_count) * page_size;
        live.memory.available_bytes = (free_count + inactive_count) * page_size;
    }

    // --- Network interfaces via getifaddrs ---
    struct ifaddrs* ifap = nullptr;
    if (getifaddrs(&ifap) == 0) {
        std::map<std::string, NetInterface> iface_map;

        for (auto ifa = ifap; ifa; ifa = ifa->ifa_next) {
            if (!ifa->ifa_addr) continue;
            if (ifa->ifa_addr->sa_family != AF_LINK) continue;

            std::string name(ifa->ifa_name);
            // Skip loopback
            if (name == "lo0" || name == "lo" || name == "lo1") continue;

            struct if_data* ifd = reinterpret_cast<struct if_data*>(ifa->ifa_data);
            if (!ifd) continue;

            auto& ni = iface_map[name];
            ni.name = name;
            ni.rx_bytes += ifd->ifi_ibytes;
            ni.tx_bytes += ifd->ifi_obytes;
        }

        freeifaddrs(ifap);

        for (auto& [name, ni] : iface_map) {
            live.net_interfaces.push_back(std::move(ni));
        }
    }

    // --- Ports via netstat ---
    auto netstat_output = runCommand("netstat -an -p tcp 2>/dev/null");
    auto ns_lines = splitLines(netstat_output);

    for (const auto& line : ns_lines) {
        // Lines look like: tcp4  0  0  *.22  *.*  LISTEN
        if (line.find("tcp") != 0) continue;

        std::istringstream iss(line);
        std::string proto, recvq, sendq, local, foreign, state;
        if (!(iss >> proto >> recvq >> sendq >> local >> foreign >> state)) continue;

        // Skip states we don't care about
        if (state != "LISTEN" && state != "ESTABLISHED" && state != "TIME_WAIT"
            && state != "CLOSE_WAIT" && state != "SYN_SENT" && state != "SYN_RECV"
            && state != "FIN_WAIT_1" && state != "FIN_WAIT_2" && state != "CLOSING"
            && state != "LAST_ACK") {
            continue;
        }

        // Extract port from local address
        // macOS netstat uses '.' as separator: "*.22", "10.0.1.2.49852"
        // IPv6 uses '.' or ':': "[::].80", ":::80"
        uint16_t port = 0;

        auto last_dot = local.rfind('.');
        if (last_dot != std::string::npos) {
            try {
                port = static_cast<uint16_t>(std::stoul(local.substr(last_dot + 1)));
            } catch (...) {
                continue;
            }
        }

        if (port == 0) {
            // Try colon separator for IPv6
            auto last_colon = local.rfind(':');
            if (last_colon != std::string::npos) {
                try {
                    port = static_cast<uint16_t>(std::stoul(local.substr(last_colon + 1)));
                } catch (...) {
                    continue;
                }
            }
        }

        if (port == 0) continue;

        // Normalize protocol
        std::string protocol = proto.find("6") != std::string::npos ? "tcp6" : "tcp";

        PortInfo pi;
        pi.port = port;
        pi.protocol = protocol;
        pi.state = state;
        pi.pid = 0; // PID not available from netstat
        live.ports.push_back(pi);
    }

    // Top processes
    live.top_processes = collectTopProcesses(10);

    return live;
}

// === Process sample cache ===

static std::string getCachePath() {
    const char* home = std::getenv("HOME");
    if (!home || home[0] == '\0') home = "/tmp";
    return std::string(home) + "/.sys_mon_proc_cache_macos";
}

void MacOSCollector::loadPrevSamples() {
    auto path = getCachePath();
    std::ifstream f(path, std::ios::binary);
    if (!f.is_open()) return;

    uint64_t wall_ns;
    f.read(reinterpret_cast<char*>(&wall_ns), sizeof(wall_ns));
    if (!f) return;
    prev_wall_ns_ = wall_ns;

    uint32_t count;
    f.read(reinterpret_cast<char*>(&count), sizeof(count));
    if (!f) return;

    for (uint32_t i = 0; i < count; ++i) {
        int32_t pid;
        uint64_t total_ns, w_ns;
        f.read(reinterpret_cast<char*>(&pid), sizeof(pid));
        f.read(reinterpret_cast<char*>(&total_ns), sizeof(total_ns));
        f.read(reinterpret_cast<char*>(&w_ns), sizeof(w_ns));
        if (!f) return;
        prev_samples_[pid] = {total_ns, w_ns};
    }
}

void MacOSCollector::savePrevSamples() const {
    auto path = getCachePath();
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    if (!f.is_open()) return;

    f.write(reinterpret_cast<const char*>(&prev_wall_ns_), sizeof(prev_wall_ns_));
    uint32_t count = static_cast<uint32_t>(prev_samples_.size());
    f.write(reinterpret_cast<const char*>(&count), sizeof(count));

    for (const auto& [pid, sample] : prev_samples_) {
        f.write(reinterpret_cast<const char*>(&pid), sizeof(pid));
        f.write(reinterpret_cast<const char*>(&sample.total_ns), sizeof(sample.total_ns));
        f.write(reinterpret_cast<const char*>(&sample.wall_ns), sizeof(sample.wall_ns));
    }
}

// === Factory functions ===

std::unique_ptr<PlatformCollector> createPlatformCollector() {
    return std::make_unique<MacOSCollector>();
}

std::unique_ptr<PlatformCollector> createPlatformCollector(const std::string&) {
    return std::make_unique<MacOSCollector>();
}

} // namespace sys_mon
