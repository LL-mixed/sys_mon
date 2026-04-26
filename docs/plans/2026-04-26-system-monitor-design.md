# sys_mon — System Monitor Design

## Overview

A system monitoring tool that provides hardware and system status through multiple interfaces: interactive TUI, CLI snapshot/JSON output, and an embeddable shared library with C/C++ API.

**Target platforms**: Linux (primary), macOS M4+ (secondary).
**Language**: C++17, CMake.

## Architecture

```
┌──────────────────────────────────────────┐
│  CLI Frontend  │  Web Frontend (future)  │
│ snapshot/json  │  HTTP API + static UI   │
│ /TUI (FTXUI)   │                         │
├────────────────┴─────────────────────────┤
│            Public API Layer              │
│   C API (.so/.dylib) + C++ API           │
├──────────────────────────────────────────┤
│         Core Collectors                  │
│ hardware_static │ hw_status │ system_live│
├──────────────────────────────────────────┤
│       Platform Abstraction               │
│    Linux impl   │   macOS impl           │
└──────────────────────────────────────────┘
```

Dependencies flow strictly downward. Each layer only depends on the layer below it.

The Web Frontend is a future extension point — it sits alongside CLI as another frontend, calling the same Public API. Not implemented in the first phase, but the architecture does not block it.

## Data Model

### HardwareStatic — collected once, then cached

```cpp
struct CPUInfo {
    std::string vendor;
    std::string model;
    uint32_t    cores;
    uint32_t    threads;
};

struct MemoryInfo {
    uint64_t    total_bytes;
    std::string type;      // DDR4, DDR5, LPDDR5, etc.
    std::string speed;     // e.g. "3200 MHz"
};

struct DiskInfo {
    std::string device;    // e.g. sda, nvme0n1
    std::string model;
    std::string serial;
    uint64_t    capacity_bytes;
    std::string type;      // SSD, HDD
};

struct GPUInfo {
    std::string vendor;
    std::string model;
    uint64_t    vram_bytes;
};

struct HardwareStatic {
    CPUInfo                  cpu;
    MemoryInfo               memory;
    std::vector<DiskInfo>    disks;
    std::vector<GPUInfo>     gpus;
};
```

### HardwareStatus — refreshed each sample

```cpp
struct CPUTemp {
    float current;
    float max_threshold;
};

struct FanSpeed {
    std::string label;
    uint32_t    rpm;
};

struct DiskHealth {
    std::string device;
    float       temperature;
    std::string smart_status; // OK, WARN, FAIL
};

struct BatteryStatus {
    float       percent;
    std::string state; // charging, discharging, full
};

struct GPUStatus {
    std::string device;
    float       gpu_util_pct;
    float       mem_util_pct;
    uint64_t    vram_used_bytes;
    float       temperature;
};

struct HardwareStatus {
    std::optional<CPUTemp>              cpu_temp;
    std::vector<FanSpeed>               fans;
    std::vector<DiskHealth>             disks;
    std::optional<BatteryStatus>        battery;
    std::vector<GPUStatus>              gpus;
};
```

### SystemLive — high-frequency sampling

```cpp
struct LoadAvg {
    float avg_1m;
    float avg_5m;
    float avg_15m;
};

struct MemoryUsage {
    uint64_t used_bytes;
    uint64_t cached_bytes;
    uint64_t available_bytes;
};

struct ProcessInfo {
    pid_t       pid;
    std::string name;
    float       cpu_pct;
    float       mem_pct;
};

struct NetInterface {
    std::string name;
    uint64_t    rx_bytes;
    uint64_t    tx_bytes;
};

struct PortInfo {
    uint16_t    port;
    std::string protocol; // tcp, udp
    std::string state;    // LISTEN, ESTABLISHED, etc.
    pid_t       pid;
};

struct SystemLive {
    LoadAvg                   load;
    MemoryUsage               memory;
    std::vector<ProcessInfo>  top_processes;
    std::vector<NetInterface> net_interfaces;
    std::vector<PortInfo>     ports;
};
```

All fields use `std::optional` where data may not be available on all platforms or without elevated privileges.

## Collector Interface

```cpp
class Collector {
public:
    virtual ~Collector() = default;
    virtual bool refresh() = 0;
};
```

Three collector categories, each inheriting `Collector`:
- **HardwareStaticCollector** — one-shot, cached after first collection
- **HardwareStatusCollector** — refreshes temperature, health, GPU utilization
- **SystemLiveCollector** — refreshes load, processes, network, ports

Callers can selectively refresh only the categories they need.

## Project Structure

```
sys_mon/
├── CMakeLists.txt
├── src/
│   ├── core/                # Collector interfaces + data structures
│   ├── platform/
│   │   ├── linux/           # Linux implementation
│   │   └── macos/           # macOS implementation
│   ├── api/                 # C API + C++ API export
│   └── cli/                 # CLI frontend (snapshot/json/TUI)
├── include/sys_mon/         # Public headers (visible to library users)
├── tests/
│   ├── unit/
│   ├── platform/
│   └── integration/
├── third_party/             # git submodules
└── docs/
```

### CMake Targets

| Target | Type | Description |
|--------|------|-------------|
| `sys_mon_core` | static lib | Collectors + platform abstraction |
| `sys_mon` | shared lib | Exported C/C++ API, links core |
| `sys_mon_cli` | executable | CLI tool, links shared lib + ftxui |
| `sys_mon_tests` | executable | Tests, links core, uses Catch2 |

Platform selection via CMake presets. Linux and macOS source directories compiled conditionally with `target_sources`.

### Third-party Dependencies

| Library | Purpose | Integration |
|---------|---------|-------------|
| FTXUI | TUI rendering | git submodule |
| nlohmann/json | JSON serialization | git submodule |
| Catch2 | Test framework | FetchContent |

Platform-specific system libraries (lm-sensors, libudev, NVML, IOKit) detected via CMake `find_package` / `pkg_check_modules`. Missing optional libraries degrade gracefully.

## CLI Interface

```
sys_mon                        # Default: snapshot, formatted text, all categories
sys_mon --json                 # Snapshot, JSON output
sys_mon --watch                # TUI mode (FTXUI), continuous refresh
sys_mon --watch --interval 2   # TUI with custom refresh interval (seconds)

sys_mon hardware               # Hardware only (static + dynamic)
sys_mon system                 # System live only (load, processes, network, ports)
sys_mon hardware --json        # Hardware, JSON output
sys_mon system --json          # System live, JSON output

sys_mon --list-ports           # Quick: list open ports only
sys_mon --top 10               # Quick: top N processes (default 10)
```

**TUI keybindings**: `h` hardware view, `s` system view, `q` quit.

**Exit codes**: 0 success, 1 partial collection failure (outputs what succeeded), 2 invalid arguments.

## Platform Abstraction

```cpp
// platform/platform.hpp
class PlatformCollector {
public:
    virtual ~PlatformCollector() = default;
    virtual HardwareStatic  collectHardwareStatic() = 0;
    virtual HardwareStatus  collectHardwareStatus() = 0;
    virtual SystemLive      collectSystemLive() = 0;
};
```

### Linux Data Sources

| Data | Source | Fallback |
|------|--------|----------|
| CPU static | `/proc/cpuinfo` | — |
| Memory static | `/proc/meminfo` + `sysinfo()` | — |
| Disk info | `libudev` | `/sys/block/` |
| Temperature/fan | `libsensors` | `/sys/class/thermal/`, `/sys/class/hwmon/` |
| Disk health | SMART via `ioctl` | Basic info without root |
| GPU | NVML (NVIDIA), `libdrm` (AMD/Intel) | — |
| System load | `/proc/loadavg`, `/proc/stat` | — |
| Top processes | `/proc/[pid]/stat`, `/proc/[pid]/status` | — |
| Network traffic | `/proc/net/dev` | — |
| Open ports | `/proc/net/tcp`, `/proc/net/tcp6` | — |
| Battery | `/sys/class/power_supply/` | — |

### macOS Data Sources

| Data | Source |
|------|--------|
| CPU static | `sysctlbyname()` |
| Memory static | `sysctl()` + `mach/mach_host.h` |
| Disk info | `DADiskCreateFromBSDName()` / `statfs()` |
| Temperature/fan | `IOKit` (AppleSMC) |
| GPU | `IOKit` (AGX/Intel GPU) |
| System load | `getloadavg()`, `host_statistics()` |
| Top processes | `proc_listpids()` + `proc_pidinfo()` |
| Network traffic | `sysctl NET_RT_IFLIST` |
| Open ports | `lsof` or `sysctl` |
| Battery | `IOPSCopyPowerSourcesInfo()` |

**Privilege degradation**: without root/admin, fields requiring elevation are left as `std::optional` empty. Available data still collected and returned normally.

### Testability

Platform collectors accept an injectable data source path for testing:

```cpp
class LinuxCollector : public PlatformCollector {
public:
    LinuxCollector();                              // Production: reads real /proc
    explicit LinuxCollector(const std::string& fake_proc_path); // Test: reads fixtures
};
```

## C API

```c
// sys_mon.h — public header

// Lifecycle
sys_mon_ctx* sys_mon_create(void);
void         sys_mon_destroy(sys_mon_ctx* ctx);

// Collection
int sys_mon_collect_static(sys_mon_ctx* ctx);
int sys_mon_collect_hw_status(sys_mon_ctx* ctx);
int sys_mon_collect_system_live(sys_mon_ctx* ctx);
int sys_mon_collect_all(sys_mon_ctx* ctx);

// Results — caller must free() returned strings
char* sys_mon_get_json(sys_mon_ctx* ctx);
char* sys_mon_get_static_json(sys_mon_ctx* ctx);
char* sys_mon_get_hw_status_json(sys_mon_ctx* ctx);
char* sys_mon_get_system_live_json(sys_mon_ctx* ctx);

// Error handling (thread-local)
const char* sys_mon_last_error(void);
```

Return values: 0 success, non-zero failure. Error details via `sys_mon_last_error()`.

## C++ API

```cpp
namespace sys_mon {

class Monitor {
public:
    Monitor();
    ~Monitor();

    bool collectStatic();
    bool collectHardwareStatus();
    bool collectSystemLive();
    bool collectAll();

    std::string    toJson() const;
    HardwareStatic staticInfo() const;
    HardwareStatus hwStatus() const;
    SystemLive     systemLive() const;

    std::string lastError() const;
};

} // namespace sys_mon
```

RAII wrapper over C API. Returns structured objects directly. Thread safety: `sys_mon_ctx` not shared across threads; `last_error` uses thread-local storage.

## Testing

**Framework**: Catch2 via FetchContent.

### Unit Tests (CI, platform-independent)

- Data structure construction, defaults, optional field behavior
- JSON serialization correctness against fixtures
- CLI argument parsing: valid/invalid combinations

### Platform Tests (mock data sources)

- Linux: fixture files mimicking `/proc/cpuinfo`, `/proc/stat`, etc.
- macOS: mocked `sysctl` and `IOKit` calls
- Collectors instantiated with fake data source paths

### Integration Tests (real hardware, platform-specific)

- `sys_mon --json` runs and produces valid JSON schema
- `sys_mon` exits with code 0
- Subcommands run without crash
- Values not asserted (hardware-dependent), only structure and types

```bash
# Run all tests
cmake --build build --target sys_mon_tests
ctest --test-dir build

# Run specific test suite
./build/tests/sys_mon_tests "[json_output]"

# Run single test case
./build/tests/sys_mon_tests "cli_args - invalid port"
```
