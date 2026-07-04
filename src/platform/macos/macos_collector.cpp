#include "platform/macos/macos_collector.hpp"
#include "platform/platform_collector.hpp"

#include <fstream>
#include <sstream>
#include <algorithm>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <tuple>
#include <sys/sysctl.h>
#include <sys/types.h>
#include <mach/mach.h>
#include <mach/mach_host.h>
#include <mach/mach_time.h>
#include <libproc.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <notify.h>
#include <netinet/in.h>
#include <sys/mount.h>

#include <IOKit/IOKitLib.h>
#include <CoreFoundation/CoreFoundation.h>

// === IOHIDEventSystemClient forward declarations (Apple Silicon temperature sensors) ===
// These are public APIs but not shipped with public headers on macOS.
extern "C" {
typedef struct __IOHIDEventSystemClient* IOHIDEventSystemClientRef;
typedef struct __IOHIDServiceClient* IOHIDServiceClientRef;
IOHIDEventSystemClientRef IOHIDEventSystemClientCreate(CFAllocatorRef allocator);
void IOHIDEventSystemClientSetMatching(IOHIDEventSystemClientRef client, CFDictionaryRef match);
CFArrayRef IOHIDEventSystemClientCopyServices(IOHIDEventSystemClientRef client);
CFTypeRef IOHIDServiceClientCopyEvent(IOHIDServiceClientRef service, int64_t type, int64_t mask, int64_t options);
CFTypeRef IOHIDServiceClientCopyProperty(IOHIDServiceClientRef service, CFStringRef key);
double IOHIDEventGetFloatValue(CFTypeRef event, int64_t field);
}

namespace sys_mon {

namespace {

// === Apple SMC IOKit types and helpers (Intel Macs) ===

#define SMC_KERNEL_INDEX  2
#define SMC_CMD_READ_KEYINFO  9
#define SMC_CMD_READ_BYTES    5

typedef char UInt32Char_t[5];

typedef struct {
    char major;
    char minor;
    char build;
    char reserved[1];
    uint16_t release;
} SMCKeyData_vers_t;

typedef struct {
    uint16_t version;
    uint16_t length;
    uint32_t cpuPLimit;
    uint32_t gpuPLimit;
    uint32_t memPLimit;
} SMCKeyData_pLimitData_t;

typedef struct {
    uint32_t dataSize;
    uint32_t dataType;
    char     dataAttributes;
} SMCKeyData_keyInfo_t;

typedef char SMCBytes_t[32];

typedef struct {
    uint32_t              key;
    SMCKeyData_vers_t     vers;
    SMCKeyData_pLimitData_t pLimitData;
    SMCKeyData_keyInfo_t  keyInfo;
    char     result;
    char     status;
    char     data8;
    uint32_t data32;
    SMCBytes_t bytes;
} SMCKeyData_t;

typedef struct {
    UInt32Char_t key;
    uint32_t     dataSize;
    UInt32Char_t dataType;
    SMCBytes_t   bytes;
} SMCVal_t;

static io_connect_t g_smc_conn = IO_OBJECT_NULL;

kern_return_t smcOpen() {
    io_iterator_t iter;
    CFMutableDictionaryRef matching = IOServiceMatching("AppleSMC");
    kern_return_t kr = IOServiceGetMatchingServices(kIOMainPortDefault, matching, &iter);
    if (kr != kIOReturnSuccess) return kr;

    io_object_t device = IOIteratorNext(iter);
    IOObjectRelease(iter);
    if (device == 0) return kIOReturnNotFound;

    kr = IOServiceOpen(device, mach_task_self(), 0, &g_smc_conn);
    IOObjectRelease(device);
    return kr;
}

kern_return_t smcClose() {
    if (g_smc_conn != IO_OBJECT_NULL) {
        kern_return_t kr = IOServiceClose(g_smc_conn);
        g_smc_conn = IO_OBJECT_NULL;
        return kr;
    }
    return kIOReturnSuccess;
}

kern_return_t smcCall(int index, SMCKeyData_t* input, SMCKeyData_t* output) {
    size_t inSize = sizeof(SMCKeyData_t);
    size_t outSize = sizeof(SMCKeyData_t);
    return IOConnectCallStructMethod(g_smc_conn, index,
                                     input, inSize, output, &outSize);
}

static uint32_t smcStrToU32(const char* str, int size) {
    uint32_t total = 0;
    for (int i = 0; i < size; i++) {
        total += (unsigned char)str[i] << (size - 1 - i) * 8;
    }
    return total;
}

static void smcU32ToStr(char* str, uint32_t val) {
    snprintf(str, 5, "%c%c%c%c",
             (unsigned int)val >> 24,
             (unsigned int)val >> 16,
             (unsigned int)val >> 8,
             (unsigned int)val);
}

kern_return_t smcReadKey(const char* key, SMCVal_t* val) {
    SMCKeyData_t input = {};
    SMCKeyData_t output = {};
    memset(val, 0, sizeof(SMCVal_t));

    strncpy(val->key, key, 4);
    val->key[4] = '\0';

    input.key = smcStrToU32(key, 4);
    input.data8 = SMC_CMD_READ_KEYINFO;

    kern_return_t kr = smcCall(SMC_KERNEL_INDEX, &input, &output);
    if (kr != kIOReturnSuccess) return kr;

    val->dataSize = output.keyInfo.dataSize;
    smcU32ToStr(val->dataType, output.keyInfo.dataType);

    input.keyInfo.dataSize = val->dataSize;
    input.data8 = SMC_CMD_READ_BYTES;

    kr = smcCall(SMC_KERNEL_INDEX, &input, &output);
    if (kr != kIOReturnSuccess) return kr;

    memcpy(val->bytes, output.bytes, sizeof(output.bytes));
    return kIOReturnSuccess;
}

// Read temperature (sp78) in °C. Returns 0.0 on failure.
double smcGetTemperature(const char* key) {
    SMCVal_t val;
    if (smcReadKey(key, &val) != kIOReturnSuccess) return 0.0;
    if (val.dataSize == 0) return 0.0;

    // sp78: 8-bit signed integer + 8-bit fraction (Intel Mac legacy)
    if (strcmp(val.dataType, "sp78") == 0) {
        int intValue = (val.bytes[0] << 8) | (unsigned char)val.bytes[1];
        return intValue / 256.0;
    }
    // flt : 4-byte IEEE little-endian float (Apple Silicon GPU/temp sensors)
    if (strcmp(val.dataType, "flt ") == 0 && val.dataSize >= 4) {
        float f;
        memcpy(&f, val.bytes, sizeof(f));
        if (f > 0.0f && f < 150.0f) return static_cast<double>(f);
    }
    // ui16: rare for temperature, included for completeness
    if (strcmp(val.dataType, "ui16") == 0 && val.dataSize >= 2) {
        unsigned int u = ((unsigned char)val.bytes[0] << 8) | (unsigned char)val.bytes[1];
        if (u > 0 && u < 150) return static_cast<double>(u);
    }
    return 0.0;
}

// Read fan RPM (fpe2). Returns negative on failure.
float smcGetFanRPM(const char* key) {
    SMCVal_t val;
    if (smcReadKey(key, &val) != kIOReturnSuccess) return -1.0f;
    if (val.dataSize > 0 && strcmp(val.dataType, "fpe2") == 0) {
        return ntohs(*(uint16_t*)val.bytes) / 4.0f;
    }
    return -1.0f;
}

// === Apple Silicon GPU via IOAccelerator PerformanceStatistics ===
// Reads GPU utilization and memory usage from IOKit private API.
// Keys observed on Apple Silicon (M1-M4): "Device Utilization %", "In use system memory"
bool readAppleSiliconGPUStats(float& out_util_pct, uint64_t& out_vram_used) {
    out_util_pct = 0.0f;
    out_vram_used = 0;

    CFMutableDictionaryRef matching = IOServiceMatching("IOAccelerator");
    if (!matching) return false;

    io_iterator_t iter = 0;
    kern_return_t kr = IOServiceGetMatchingServices(kIOMainPortDefault, matching, &iter);
    if (kr != kIOReturnSuccess || iter == 0) return false;

    bool success = false;
    io_object_t service = 0;
    while ((service = IOIteratorNext(iter)) != 0) {
        CFMutableDictionaryRef props = nullptr;
        kr = IORegistryEntryCreateCFProperties(service, &props, kCFAllocatorDefault, 0);
        IOObjectRelease(service);
        if (kr != kIOReturnSuccess || !props) continue;

        CFStringRef psKey = CFSTR("PerformanceStatistics");
        CFDictionaryRef ps = (CFDictionaryRef)CFDictionaryGetValue(props, psKey);
        if (ps && CFGetTypeID(ps) == CFDictionaryGetTypeID()) {
            // Device Utilization %
            CFNumberRef utilVal = (CFNumberRef)CFDictionaryGetValue(ps, CFSTR("Device Utilization %"));
            if (utilVal && CFGetTypeID(utilVal) == CFNumberGetTypeID()) {
                int32_t util = 0;
                if (CFNumberGetValue(utilVal, kCFNumberSInt32Type, &util)) {
                    out_util_pct = static_cast<float>(util);
                    success = true;
                }
            }
            // In use system memory (unified memory, in bytes)
            CFNumberRef memVal = (CFNumberRef)CFDictionaryGetValue(ps, CFSTR("In use system memory"));
            if (memVal && CFGetTypeID(memVal) == CFNumberGetTypeID()) {
                int64_t mem = 0;
                if (CFNumberGetValue(memVal, kCFNumberSInt64Type, &mem)) {
                    out_vram_used = static_cast<uint64_t>(mem);
                }
            }
        }
        CFRelease(props);
        if (success) break; // Found the GPU accelerator
    }
    IOObjectRelease(iter);
    return success;
}

// Read Apple Silicon die temperatures via IOHIDEventSystemClient.
// Returns (cpu_temp, gpu_temp) in Celsius.  Uses the PMU tdie sensors
// exposed by the PMP (Power Management Platform).  On M-series chips
// these are the only reliable no-root temperature source.
std::pair<float, float> readAppleSiliconTemperatures() {
    float cpu_temp = 0.0f;
    float gpu_temp = 0.0f;

    int32_t page_val = 0xFF00;   // IOHIDPageAppleVendor
    int32_t usage_val = 0x05;    // IOHIDUsageAppleVendorTemperatureSensor
    CFNumberRef page  = CFNumberCreate(kCFAllocatorDefault, kCFNumberSInt32Type, &page_val);
    CFNumberRef usage = CFNumberCreate(kCFAllocatorDefault, kCFNumberSInt32Type, &usage_val);
    CFStringRef keyPage  = CFSTR("PrimaryUsagePage");
    CFStringRef keyUsage = CFSTR("PrimaryUsage");

    CFMutableDictionaryRef match = CFDictionaryCreateMutable(
        kCFAllocatorDefault, 0,
        &kCFTypeDictionaryKeyCallBacks,
        &kCFTypeDictionaryValueCallBacks);
    CFDictionarySetValue(match, keyPage, page);
    CFDictionarySetValue(match, keyUsage, usage);

    IOHIDEventSystemClientRef client = IOHIDEventSystemClientCreate(kCFAllocatorDefault);
    if (client) {
        IOHIDEventSystemClientSetMatching(client, match);
        CFArrayRef services = IOHIDEventSystemClientCopyServices(client);
        if (services) {
            float cpu_sum = 0.0f;
            int cpu_count = 0;
            float max_cpu = 0.0f;
            float tdie10 = 0.0f;
            bool found_tdie10 = false;

            for (CFIndex i = 0; i < CFArrayGetCount(services); i++) {
                IOHIDServiceClientRef svc =
                    (IOHIDServiceClientRef)CFArrayGetValueAtIndex(services, i);
                CFStringRef name = (CFStringRef)IOHIDServiceClientCopyProperty(svc, CFSTR("Product"));
                if (!name) continue;

                char buf[256];
                if (!CFStringGetCString(name, buf, sizeof(buf), kCFStringEncodingUTF8)) {
                    CFRelease(name);
                    continue;
                }
                CFRelease(name);

                CFTypeRef event = IOHIDServiceClientCopyEvent(svc, 0x0F, 0, 0);
                if (!event) continue;
                double value = IOHIDEventGetFloatValue(event, 0x0F << 0x10);
                CFRelease(event);

                // We only care about PMU tdie sensors for CPU/GPU temp.
                if (strncmp(buf, "PMU tdie", 8) != 0) continue;

                float t = static_cast<float>(value);
                if (strcmp(buf, "PMU tdie10") == 0) {
                    tdie10 = t;
                    found_tdie10 = true;
                } else {
                    cpu_sum += t;
                    cpu_count++;
                    if (t > max_cpu) max_cpu = t;
                }
            }

            if (cpu_count > 0) {
                // CPU package temp: average of CPU-cluster tdie sensors (1..9).
                cpu_temp = cpu_sum / cpu_count;
            }
            if (found_tdie10) {
                // pmptool-temp-sensor-config index 10 is mtr_top_agx (GPU).
                gpu_temp = tdie10;
            } else if (cpu_count > 0) {
                gpu_temp = max_cpu;
            }
            CFRelease(services);
        }
        CFRelease(client);
    }

    CFRelease(match);
    CFRelease(page);
    CFRelease(usage);
    return {cpu_temp, gpu_temp};
}

// === Utility functions ===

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
    is_intel_ = !is_apple_silicon;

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
        uint64_t free = 0;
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
            current_drive.free = 0;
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
        } else if (trimmed.find("Free:") == 0) {
            auto paren = trimmed.find('(');
            if (paren != std::string::npos) {
                auto close = trimmed.find(" bytes)", paren);
                if (close != std::string::npos) {
                    std::string num = trimmed.substr(paren + 1, close - paren - 1);
                    num.erase(std::remove(num.begin(), num.end(), ','), num.end());
                    try { current_drive.free = std::stoull(num); } catch (...) {}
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
        disk.free_bytes = entry.free;
        hw.disks.push_back(disk);
    }

    if (hw.disks.empty()) {
        struct statfs root_stats {};
        if (statfs("/", &root_stats) == 0) {
            DiskInfo disk;
            disk.device = root_stats.f_mntfromname;
            disk.model = "Root Volume";
            disk.type = root_stats.f_fstypename[0] ? root_stats.f_fstypename : "APFS";
            disk.capacity_bytes = static_cast<uint64_t>(root_stats.f_blocks) * root_stats.f_bsize;
            disk.free_bytes = static_cast<uint64_t>(root_stats.f_bavail) * root_stats.f_bsize;
            if (disk.capacity_bytes > 0) {
                hw.disks.push_back(disk);
            }
        }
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
    cached_gpu_model_ = gpu_model;

    return hw;
}

// === HardwareStatus ===

HardwareStatus MacOSCollector::collectHardwareStatus() {
    HardwareStatus status;

    // --- CPU/GPU Temperature & Fans via SMC (Intel Macs only) ---
    float gpu_temp_val = 0.0f;
    if (is_intel_ && smcOpen() == kIOReturnSuccess) {
        // CPU temperature
        double cpu_temp = smcGetTemperature("TC0P");
        if (cpu_temp > 0.0) {
            CPUTemp ct;
            ct.current = static_cast<float>(cpu_temp);
            ct.max_threshold = 105.0f; // Intel Tjmax typical
            status.cpu_temp = ct;
        }

        // GPU temperature (read while SMC is open)
        double gpu_temp = smcGetTemperature("TG0P");
        if (gpu_temp > 0.0) {
            gpu_temp_val = static_cast<float>(gpu_temp);
        }

        // Fans
        SMCVal_t fnum_val;
        int total_fans = 0;
        if (smcReadKey("FNum", &fnum_val) == kIOReturnSuccess && fnum_val.dataSize > 0) {
            total_fans = smcStrToU32(fnum_val.bytes, fnum_val.dataSize);
        }
        for (int i = 0; i < total_fans; ++i) {
            char key[8];
            snprintf(key, sizeof(key), "F%dAc", i);
            float rpm = smcGetFanRPM(key);
            if (rpm < 0.0f) continue;

            // Get min RPM for display (actual minus minimum)
            snprintf(key, sizeof(key), "F%dMn", i);
            float min_rpm = smcGetFanRPM(key);

            // Get fan name
            snprintf(key, sizeof(key), "F%dID", i);
            SMCVal_t id_val;
            std::string fan_name = "Fan " + std::to_string(i);
            if (smcReadKey(key, &id_val) == kIOReturnSuccess && id_val.dataSize > 4) {
                const char* name = id_val.bytes + 4;
                fan_name = name;
                // Trim trailing whitespace and non-printable chars
                while (!fan_name.empty() && (fan_name.back() <= ' ' || fan_name.back() == '\x7f')) {
                    fan_name.pop_back();
                }
            }

            FanSpeed fs;
            fs.label = fan_name;
            fs.rpm = static_cast<uint32_t>(rpm > min_rpm ? rpm - min_rpm : rpm);
            status.fans.push_back(fs);
        }

        smcClose();
    }

    // --- Apple Silicon: CPU/GPU Temperature via IOHID ---
    if (!is_intel_) {
        auto temps = readAppleSiliconTemperatures();
        if (temps.first > 0.0f) {
            CPUTemp ct;
            ct.current = temps.first;
            ct.max_threshold = 100.0f;  // Apple Silicon typical Tjmax
            status.cpu_temp = ct;
        }
        if (temps.second > 0.0f) {
            gpu_temp_val = temps.second;
        }
    }

    // --- Thermal Pressure (always available) ---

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
    // GPU model is cached from collectHardwareStatic() to avoid slow system_profiler calls.
    // Fall back to system_profiler if cache is empty (standalone collectHardwareStatus() call).
    std::string gpu_model = cached_gpu_model_;
    if (gpu_model.empty()) {
        auto gpu_output = runCommand("system_profiler SPDisplaysDataType 2>/dev/null");
        auto gpu_lines = splitLines(gpu_output);
        for (const auto& line : gpu_lines) {
            auto trimmed = trim(line);
            if (trimmed.find("Chipset Model:") == 0) {
                gpu_model = trim(trimmed.substr(14));
            }
        }
    }
    if (!gpu_model.empty()) {
        GPUStatus gs;
        gs.device = gpu_model;
        gs.gpu_util_pct = 0.0f;
        gs.mem_util_pct = 0.0f;
        gs.vram_used_bytes = 0;
        gs.temperature = gpu_temp_val;

        // Apple Silicon: read utilization via IOKit PerformanceStatistics
        if (!is_intel_) {
            float gpu_util = 0.0f;
            uint64_t vram_used = 0;
            if (readAppleSiliconGPUStats(gpu_util, vram_used)) {
                gs.gpu_util_pct = gpu_util;
                gs.vram_used_bytes = vram_used;

                // Compute memory utilization % against total system RAM (unified memory)
                uint64_t total_mem = 0;
                size_t tm_len = sizeof(total_mem);
                sysctlbyname("hw.memsize", &total_mem, &tm_len, nullptr, 0);
                if (total_mem > 0) {
                    gs.mem_util_pct = static_cast<float>(vram_used * 100) / static_cast<float>(total_mem);
                }
            }
        }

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

    // --- Ports via lsof (includes process name) ---
    // Deduplicate by (protocol, port, pid) because lsof may list the same
    // socket multiple times (e.g. IPv4 + IPv6, or multiple threads).
    auto parseLsofPorts = [&](const std::string& protocol, const std::string& cmd) {
        auto output = runCommand(cmd);
        auto lines = splitLines(output);

        pid_t current_pid = 0;
        std::string current_cmd;
        std::set<std::tuple<std::string, uint16_t, pid_t>> seen;

        for (const auto& line : lines) {
            if (line.empty()) continue;
            char tag = line[0];
            std::string value = line.substr(1);

            if (tag == 'p') {
                try { current_pid = static_cast<pid_t>(std::stoi(value)); } catch (...) { current_pid = 0; }
            } else if (tag == 'c') {
                current_cmd = value;
            } else if (tag == 'n') {
                // Skip connected sockets (contain '->')
                if (value.find("->") != std::string::npos) continue;

                auto colon = value.rfind(':');
                if (colon == std::string::npos) continue;

                std::string port_str = value.substr(colon + 1);
                if (port_str.empty() || port_str == "*") continue;

                uint16_t port = 0;
                try { port = static_cast<uint16_t>(std::stoul(port_str)); } catch (...) { continue; }
                if (port == 0) continue;

                auto key = std::make_tuple(protocol, port, current_pid);
                if (seen.count(key)) continue;
                seen.insert(key);

                PortInfo pi;
                pi.port = port;
                pi.protocol = protocol;
                pi.state = (protocol.find("tcp") == 0) ? "LISTEN" : "BOUND";
                pi.pid = current_pid;
                pi.process_name = current_cmd;
                live.ports.push_back(pi);
            }
        }
    };

    parseLsofPorts("tcp", "lsof -Fpcnt -iTCP -sTCP:LISTEN -nP 2>/dev/null");
    parseLsofPorts("udp", "lsof -Fpcnt -iUDP -nP 2>/dev/null");

    // --- CPU utilization ---
    host_cpu_load_info_data_t cpu_info;
    mach_msg_type_number_t cpu_count = HOST_CPU_LOAD_INFO_COUNT;
    if (host_statistics(mach_host_self(), HOST_CPU_LOAD_INFO,
                        reinterpret_cast<host_info_t>(&cpu_info), &cpu_count) == KERN_SUCCESS) {
        uint64_t cur_user = cpu_info.cpu_ticks[CPU_STATE_USER];
        uint64_t cur_sys  = cpu_info.cpu_ticks[CPU_STATE_SYSTEM];
        uint64_t cur_idle = cpu_info.cpu_ticks[CPU_STATE_IDLE];
        uint64_t cur_nice = cpu_info.cpu_ticks[CPU_STATE_NICE];
        uint64_t cur_total = cur_user + cur_sys + cur_idle + cur_nice;
        if (prev_cpu_total_ticks_ > 0 && cur_total > prev_cpu_total_ticks_) {
            uint64_t total_delta = cur_total - prev_cpu_total_ticks_;
            uint64_t idle_delta  = cur_idle - prev_cpu_idle_ticks_;
            if (total_delta > 0) {
                live.cpu_util_pct = static_cast<float>(total_delta - idle_delta) /
                                    static_cast<float>(total_delta) * 100.0f;
            }
        }
        prev_cpu_total_ticks_ = cur_total;
        prev_cpu_idle_ticks_  = cur_idle;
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
