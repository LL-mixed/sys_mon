# sys_mon Implementation Plan

> **For Claude:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** Build a working system monitor with CLI (snapshot/JSON/TUI) and embeddable shared library, targeting Linux first.

**Architecture:** Four-layer design — platform abstraction, core collectors, public API, CLI frontend. Bottom-up implementation: data model → platform collectors → API → CLI.

**Tech Stack:** C++17, CMake 3.16+, FTXUI, nlohmann/json, Catch2, lm-sensors, libudev, libdrm.

**Design doc:** `docs/plans/2026-04-26-system-monitor-design.md`

---

## Phase 1: CMake Skeleton + Project Structure

### Task 1: Create directory structure and top-level CMakeLists

**Files:**
- Create: `CMakeLists.txt`
- Create: `src/core/CMakeLists.txt`
- Create: `src/platform/CMakeLists.txt`
- Create: `src/platform/linux/CMakeLists.txt`
- Create: `src/api/CMakeLists.txt`
- Create: `src/cli/CMakeLists.txt`
- Create: `CMakePresets.json`

**Step 1: Create all directories**

```bash
mkdir -p src/core src/platform/linux src/api src/cli include/sys_mon tests/unit tests/platform tests/integration third_party
```

**Step 2: Add git submodules for FTXUI and nlohmann/json**

```bash
git submodule add https://github.com/ArthurSonzogni/ftxui.git third_party/ftxui
git submodule add https://github.com/nlohmann/json.git third_party/json
```

**Step 3: Write top-level CMakeLists.txt**

```cmake
cmake_minimum_required(VERSION 3.16)
project(sys_mon VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Third-party: nlohmann/json (header-only)
add_subdirectory(third_party/json)

# Third-party: FTXUI
add_subdirectory(third_party/ftxui)

# Project modules
add_subdirectory(src/core)
add_subdirectory(src/platform)
add_subdirectory(src/api)
add_subdirectory(src/cli)

# Testing
include(CTest)
if(BUILD_TESTING)
    include(FetchContent)
    FetchContent_Declare(
        Catch2
        GIT_REPOSITORY https://github.com/catchorg/Catch2.git
        GIT_TAG        v3.5.2
    )
    FetchContent_MakeAvailable(Catch2)
    add_subdirectory(tests)
endif()
```

**Step 4: Write CMakePresets.json**

```json
{
  "version": 3,
  "configurePresets": [
    {
      "name": "debug",
      "binaryDir": "${sourceDir}/build",
      "cacheVariables": {
        "CMAKE_BUILD_TYPE": "Debug",
        "BUILD_TESTING": "ON"
      }
    },
    {
      "name": "release",
      "binaryDir": "${sourceDir}/build",
      "cacheVariables": {
        "CMAKE_BUILD_TYPE": "Release",
        "BUILD_TESTING": "OFF"
      }
    }
  ]
}
```

**Step 5: Write src/core/CMakeLists.txt**

```cmake
add_library(sys_mon_core STATIC
    data_types.cpp
    collector.cpp
)
target_include_directories(sys_mon_core PUBLIC
    ${PROJECT_SOURCE_DIR}/include
    ${PROJECT_SOURCE_DIR}/src
)
target_link_libraries(sys_mon_core PUBLIC nlohmann_json::nlohmann_json)
```

**Step 6: Write stub src/platform/CMakeLists.txt**

```cmake
if(LINUX)
    add_subdirectory(linux)
endif()
# macOS: add_subdirectory(macos) when implemented
```

**Step 7: Write src/platform/linux/CMakeLists.txt**

```cmake
find_package(PkgConfig REQUIRED)
pkg_check_modules(SENSORS IMPORTED_TARGET libsensors)
pkg_check_modules(UDEV IMPORTED_TARGET libudev)
pkg_check_modules(DRM IMPORTED_TARGET libdrm)

target_sources(sys_mon_core PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/linux_collector.cpp
)
if(SENSORS_FOUND)
    target_compile_definitions(sys_mon_core PRIVATE HAS_LIBSENSORS)
    target_link_libraries(sys_mon_core PRIVATE PkgConfig::SENSORS)
endif()
if(UDEV_FOUND)
    target_compile_definitions(sys_mon_core PRIVATE HAS_LIBUDEV)
    target_link_libraries(sys_mon_core PRIVATE PkgConfig::UDEV)
endif()
if(DRM_FOUND)
    target_compile_definitions(sys_mon_core PRIVATE HAS_LIBDRM)
    target_link_libraries(sys_mon_core PRIVATE PkgConfig::DRM)
endif()
```

**Step 8: Write stub src/api/CMakeLists.txt**

```cmake
add_library(sys_mon SHARED api.cpp)
target_link_libraries(sys_mon PRIVATE sys_mon_core)
set_target_properties(sys_mon PROPERTIES
    VERSION ${PROJECT_VERSION}
    SOVERSION 0
)
target_include_directories(sys_mon PUBLIC
    ${PROJECT_SOURCE_DIR}/include
)
```

**Step 9: Write stub src/cli/CMakeLists.txt**

```cmake
add_executable(sys_mon_cli main.cpp)
target_link_libraries(sys_mon_cli PRIVATE sys_mon ftxui::screen ftxui::dom ftxui::component)
set_target_properties(sys_mon_cli PROPERTIES OUTPUT_NAME sys_mon)
```

**Step 10: Write stub source files**

Create minimal stubs so CMake can configure:
- `src/core/data_types.cpp` — empty
- `src/core/collector.cpp` — empty
- `src/platform/linux/linux_collector.cpp` — empty
- `src/api/api.cpp` — empty
- `src/cli/main.cpp` — `int main() { return 0; }`

**Step 11: Configure and build**

```bash
cmake --preset debug
cmake --build build
```

Expected: all targets build without errors, `./build/cli/sys_mon` runs and exits 0.

**Step 12: Commit**

```bash
git add -A
git commit -m "feat: project skeleton with CMake and directory structure"
```

---

## Phase 2: Data Model + JSON Serialization

### Task 2: Define data types header

**Files:**
- Create: `include/sys_mon/data_types.hpp`

**Step 1: Write data_types.hpp with all structs from design doc**

All structs: `CPUInfo`, `MemoryInfo`, `DiskInfo`, `GPUInfo`, `HardwareStatic`, `CPUTemp`, `FanSpeed`, `DiskHealth`, `BatteryStatus`, `GPUStatus`, `HardwareStatus`, `LoadAvg`, `MemoryUsage`, `ProcessInfo`, `NetInterface`, `PortInfo`, `SystemLive`.

Key points:
- `#pragma once`
- `#include <string>`, `<vector>`, `<optional>`, `<cstdint>`, `<sys/types.h>` for `pid_t`
- `HardwareStatus` and `SystemLive` use `std::optional` for platform-optional fields
- All structs are plain data (no methods)

**Step 2: Verify build**

```bash
cmake --build build
```

Expected: compiles (data_types.cpp includes the header).

**Step 3: Commit**

```bash
git add include/sys_mon/data_types.hpp
git commit -m "feat: define all data model structs"
```

### Task 3: JSON serialization — write tests first

**Files:**
- Create: `tests/unit/test_json.cpp`
- Create: `tests/CMakeLists.txt`

**Step 1: Write tests/CMakeLists.txt**

```cmake
add_executable(sys_mon_tests
    unit/test_json.cpp
)
target_link_libraries(sys_mon_tests PRIVATE sys_mon_core Catch2::Catch2WithMain)
catch_discover_tests(sys_mon_tests)
```

**Step 2: Write test_json.cpp**

Test cases:
- `[json]` tag on all tests
- `HardwareStatic` serialization: construct a struct with known values, serialize to JSON, parse back and verify each field
- `HardwareStatus` serialization: test with optional fields present and absent
- `SystemLive` serialization: test with all fields populated
- Round-trip test: struct → JSON → verify key paths exist with correct types

**Step 3: Build tests, verify they fail to link (json_serialize not implemented yet)**

```bash
cmake --build build --target sys_mon_tests
```

Expected: linker error — `jsonSerialize` functions undefined.

### Task 4: Implement JSON serialization

**Files:**
- Create: `include/sys_mon/json_serialize.hpp`
- Create: `src/core/json_serialize.cpp`
- Modify: `src/core/CMakeLists.txt` — add `json_serialize.cpp`

**Step 1: Write json_serialize.hpp**

```cpp
#pragma once
#include <string>
#include "sys_mon/data_types.hpp"

namespace sys_mon {

std::string toJson(const HardwareStatic& data);
std::string toJson(const HardwareStatus& data);
std::string toJson(const SystemLive& data);

} // namespace sys_mon
```

**Step 2: Write json_serialize.cpp**

Use `nlohmann/json` (`nlohmann/json.hpp`). For each struct, create a `nlohmann::json` object, populate fields, return `dump(2)`. Use `is_null()` to skip optional fields.

**Step 3: Add json_serialize.cpp to src/core/CMakeLists.txt**

**Step 4: Build and run tests**

```bash
cmake --build build --target sys_mon_tests
ctest --test-dir build -R json
```

Expected: all JSON tests PASS.

**Step 5: Commit**

```bash
git add src/core/json_serialize.cpp include/sys_mon/json_serialize.hpp tests/ src/core/CMakeLists.txt
git commit -m "feat: JSON serialization for all data types with tests"
```

---

## Phase 3: Platform Abstraction + Linux Collector

### Task 5: Define platform collector interface

**Files:**
- Create: `src/platform/platform_collector.hpp`

**Step 1: Write PlatformCollector interface**

```cpp
#pragma once
#include "sys_mon/data_types.hpp"
#include <memory>

namespace sys_mon {

class PlatformCollector {
public:
    virtual ~PlatformCollector() = default;
    virtual HardwareStatic  collectHardwareStatic() = 0;
    virtual HardwareStatus  collectHardwareStatus() = 0;
    virtual SystemLive      collectSystemLive() = 0;
};

// Factory: returns platform-appropriate implementation
std::unique_ptr<PlatformCollector> createPlatformCollector();
std::unique_ptr<PlatformCollector> createPlatformCollector(const std::string& fake_sys_path);

} // namespace sys_mon
```

**Step 2: Commit**

```bash
git add src/platform/platform_collector.hpp
git commit -m "feat: define PlatformCollector interface"
```

### Task 6: Linux collector — hardware static (test fixtures + test)

**Files:**
- Create: `tests/platform/test_linux_static.cpp`
- Create: `tests/platform/fixtures/cpuinfo.txt` — sample `/proc/cpuinfo` content
- Create: `tests/platform/fixtures/meminfo.txt` — sample `/proc/meminfo` content

**Step 1: Create fixture files**

`cpuinfo.txt` — a realistic multi-core CPU info from `/proc/cpuinfo` (e.g., Intel i7 with 8 threads).

`meminfo.txt` — realistic `/proc/meminfo` content with MemTotal, MemFree, MemAvailable, etc.

**Step 2: Write test_linux_static.cpp**

Test cases tagged `[linux_static]`:
- Parse cpuinfo → verify vendor, model, cores, threads
- Parse meminfo → verify total_bytes
- LinuxCollector with fake path → collectHardwareStatic() → verify struct fields

**Step 3: Add to tests/CMakeLists.txt**

```cmake
if(LINUX)
    target_sources(sys_mon_tests PRIVATE
        platform/test_linux_static.cpp
    )
    # Copy fixtures to build directory
    file(COPY ${CMAKE_CURRENT_SOURCE_DIR}/platform/fixtures DESTINATION ${CMAKE_BINARY_DIR}/tests)
endif()
```

**Step 4: Build, verify linker errors (LinuxCollector not implemented)**

### Task 7: Linux collector — implement hardware static

**Files:**
- Create: `src/platform/linux/linux_collector.hpp`
- Create: `src/platform/linux/linux_collector.cpp`

**Step 1: Write linux_collector.hpp**

```cpp
#pragma once
#include "platform/platform_collector.hpp"
#include <string>

namespace sys_mon {

class LinuxCollector : public PlatformCollector {
public:
    LinuxCollector();
    explicit LinuxCollector(const std::string& fake_sys_path);
    ~LinuxCollector() override = default;

    HardwareStatic  collectHardwareStatic() override;
    HardwareStatus  collectHardwareStatus() override;
    SystemLive      collectSystemLive() override;

private:
    std::string sys_path_;  // "/" for production, custom for testing
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace sys_mon
```

**Step 2: Implement hardware static collection in linux_collector.cpp**

Key implementations:
- `collectHardwareStatic()`:
  - CPU: parse `{sys_path}proc/cpuinfo` — extract `vendor_id`, `model name`, count `processor` lines for threads, `cpu cores` for physical cores
  - Memory: parse `{sys_path}proc/meminfo` — extract `MemTotal`, convert kB to bytes
  - Disks: enumerate `{sys_path}sys/block/` entries, read `device/model`, `size` (in 512-byte sectors)
  - GPU: if HAS_LIBDRM, enumerate DRM devices; otherwise leave empty

`collectHardwareStatus()` and `collectSystemLive()` return empty/default structs for now.

**Step 3: Implement the factory function**

In `linux_collector.cpp`, implement `createPlatformCollector()` and `createPlatformCollector(const std::string&)` returning `LinuxCollector`.

**Step 4: Build and run tests**

```bash
cmake --build build --target sys_mon_tests
ctest --test-dir build -R linux_static
```

Expected: all `linux_static` tests PASS.

**Step 5: Commit**

```bash
git add src/platform/linux/ tests/platform/
git commit -m "feat: Linux hardware static collection with fixture-based tests"
```

### Task 8: Linux collector — hardware status

**Files:**
- Create: `tests/platform/test_linux_hw_status.cpp`
- Create: `tests/platform/fixtures/hwmon/` — fixture for temperature
- Modify: `src/platform/linux/linux_collector.cpp`

**Step 1: Create hwmon fixtures**

Create directory structure mimicking `/sys/class/hwmon/hwmon0/`:
- `temp1_input` — e.g. "45000" (millidegrees)
- `temp1_max` — e.g. "100000"
- `name` — e.g. "coretemp"

**Step 2: Write test_linux_hw_status.cpp**

Test cases tagged `[linux_hw_status]`:
- Parse hwmon fixtures → verify CPU temp values
- `collectHardwareStatus()` → verify `cpu_temp` optional is populated

**Step 3: Implement hardware status collection**

- Temperature: iterate `{sys_path}sys/class/hwmon/hwmon*/temp*_input`, read millidegree values, convert to float Celsius. Read `temp*_max` for threshold.
- If `HAS_LIBSENSORS`: use `sensors_init()` + `sensors_get_features()` as primary source, fallback to sysfs
- Disk health: read `{sys_path}sys/block/*/device/` — basic only without SMART ioctl in this phase
- Battery: read `{sys_path}sys/class/power_supply/*/capacity` and `status`
- GPU status: placeholder (returns empty vector)

**Step 4: Build and run tests**

```bash
cmake --build build --target sys_mon_tests
ctest --test-dir build -R linux_hw_status
```

**Step 5: Commit**

```bash
git add -A
git commit -m "feat: Linux hardware status collection (temp, battery) with tests"
```

### Task 9: Linux collector — system live

**Files:**
- Create: `tests/platform/test_linux_system.cpp`
- Create: `tests/platform/fixtures/loadavg.txt`
- Create: `tests/platform/fixtures/stat.txt`
- Create: `tests/platform/fixtures/net_dev.txt`
- Create: `tests/platform/fixtures/net_tcp.txt`

**Step 1: Create fixture files**

- `loadavg.txt` — e.g. `"0.52 0.38 0.41 2/873 1234"`
- `stat.txt` — first few lines of `/proc/stat`
- `net_dev.txt` — sample `/proc/net/dev` with Inter-| face, lo, eth0 entries
- `net_tcp.txt` — sample `/proc/net/tcp` with hex addresses

**Step 2: Write test_linux_system.cpp**

Test cases tagged `[linux_system]`:
- Parse loadavg → verify LoadAvg struct
- Parse net_dev → verify NetInterface structs (rx_bytes, tx_bytes)
- Parse net_tcp → verify PortInfo structs (port number, protocol, state)

**Step 3: Implement system live collection**

- Load: parse `{sys_path}proc/loadavg` — three floats
- Memory usage: parse `{sys_path}proc/meminfo` — MemTotal, MemFree, MemAvailable, Cached
- Top processes: enumerate `{sys_path}proc/[0-9]*/stat` — extract pid, comm, utime+stime for CPU, VmRSS from `status` for memory. Sort by CPU%, take top N (default 10).
- Network: parse `{sys_path}proc/net/dev` — skip header lines, parse interface name and rx/tx byte columns
- Ports: parse `{sys_path}proc/net/tcp` and `tcp6` — decode hex local address for port, decode state code

**Step 4: Build and run tests**

```bash
cmake --build build --target sys_mon_tests
ctest --test-dir build -R linux_system
```

**Step 5: Commit**

```bash
git add -A
git commit -m "feat: Linux system live collection (load, mem, processes, net, ports)"
```

### Task 10: Integration test — real hardware

**Files:**
- Create: `tests/integration/test_live.cpp`

**Step 1: Write integration tests**

Tagged `[integration]`:
- `sys_mon::createPlatformCollector()` → `collectAll()` → verify no crash
- JSON output is valid JSON (parse with nlohmann/json, verify it's an object)
- HardwareStatic has non-empty CPU model string
- LoadAvg values are >= 0

These tests don't assert exact values, only structure and non-crash.

**Step 2: Run integration tests**

```bash
cmake --build build --target sys_mon_tests
ctest --test-dir build -R integration
```

**Step 3: Commit**

```bash
git add tests/integration/
git commit -m "test: add integration tests for real hardware collection"
```

---

## Phase 4: Public API (C + C++)

### Task 11: C API — write tests

**Files:**
- Create: `tests/unit/test_c_api.cpp`

**Step 1: Write test_c_api.cpp**

Tagged `[c_api]`:
- `sys_mon_create()` returns non-null
- `sys_mon_destroy(nullptr)` is safe (no crash)
- `sys_mon_collect_all()` returns 0
- `sys_mon_get_json()` returns non-null, valid JSON string
- `sys_mon_get_json()` result can be `free()`'d
- `sys_mon_last_error()` returns empty string after success

**Step 2: Build, verify linker errors**

### Task 12: Implement C API

**Files:**
- Create: `include/sys_mon/sys_mon.h` — public C header
- Create: `include/sys_mon/monitor.hpp` — public C++ header
- Modify: `src/api/api.cpp`

**Step 1: Write include/sys_mon/sys_mon.h**

```c
#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct sys_mon_ctx sys_mon_ctx;

sys_mon_ctx* sys_mon_create(void);
void         sys_mon_destroy(sys_mon_ctx* ctx);

int  sys_mon_collect_static(sys_mon_ctx* ctx);
int  sys_mon_collect_hw_status(sys_mon_ctx* ctx);
int  sys_mon_collect_system_live(sys_mon_ctx* ctx);
int  sys_mon_collect_all(sys_mon_ctx* ctx);

char*       sys_mon_get_json(sys_mon_ctx* ctx);
char*       sys_mon_get_static_json(sys_mon_ctx* ctx);
char*       sys_mon_get_hw_status_json(sys_mon_ctx* ctx);
char*       sys_mon_get_system_live_json(sys_mon_ctx* ctx);

const char* sys_mon_last_error(void);

#ifdef __cplusplus
}
#endif
```

**Step 2: Write include/sys_mon/monitor.hpp**

```cpp
#pragma once
#include "sys_mon/data_types.hpp"
#include <memory>
#include <string>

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

    Monitor(const Monitor&) = delete;
    Monitor& operator=(const Monitor&) = delete;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace sys_mon
```

**Step 3: Implement api.cpp**

`sys_mon_ctx` internally holds a `Monitor` instance. Each C function delegates to the corresponding `Monitor` method. `sys_mon_get_json*` uses `strdup()` for returned strings (caller `free()`s). `sys_mon_last_error` uses `thread_local std::string`.

`Monitor::Impl` holds: `std::unique_ptr<PlatformCollector>`, cached `HardwareStatic`, `HardwareStatus`, `SystemLive`, and `std::string last_error`.

**Step 4: Build and run tests**

```bash
cmake --build build --target sys_mon_tests
ctest --test-dir build -R c_api
```

**Step 5: Commit**

```bash
git add include/sys_mon/ src/api/
git commit -m "feat: C and C++ API implementation with tests"
```

---

## Phase 5: CLI Frontend

### Task 13: CLI argument parser — write tests

**Files:**
- Create: `tests/unit/test_cli_args.cpp`
- Create: `src/cli/args.hpp` — args struct definition

**Step 1: Define args.hpp**

```cpp
#pragma once
#include <string>
#include <cstdint>

namespace sys_mon::cli {

enum class Mode { Snapshot, Json, Watch };
enum class Category { All, Hardware, System };

struct Args {
    Mode     mode       = Mode::Snapshot;
    Category category   = Category::All;
    int      top_n      = 10;
    int      interval   = 1;
    bool     list_ports = false;
};

Args parseArgs(int argc, char* argv[]);

} // namespace sys_mon::cli
```

**Step 2: Write test_cli_args.cpp**

Tagged `[cli_args]`:
- No args → Mode::Snapshot, Category::All
- `--json` → Mode::Json
- `--watch` → Mode::Watch
- `hardware` → Category::Hardware
- `system` → Category::System
- `--top 5` → top_n == 5
- `--list-ports` → list_ports == true
- `--watch --interval 2` → interval == 2
- Unknown flag → throws/returns error

**Step 3: Build, verify linker errors**

### Task 14: Implement CLI argument parser

**Files:**
- Create: `src/cli/args.cpp`
- Modify: `src/cli/CMakeLists.txt` — add `args.cpp`

**Step 1: Implement parseArgs**

Simple argv iteration. Positional arg `hardware`/`system` sets category. `--json`, `--watch`, `--top N`, `--interval N`, `--list-ports` set flags.

**Step 2: Build and run tests**

```bash
cmake --build build --target sys_mon_tests
ctest --test-dir build -R cli_args
```

**Step 3: Commit**

```bash
git add src/cli/args.hpp src/cli/args.cpp tests/unit/test_cli_args.cpp src/cli/CMakeLists.txt
git commit -m "feat: CLI argument parser with tests"
```

### Task 15: CLI snapshot and JSON output

**Files:**
- Modify: `src/cli/main.cpp`

**Step 1: Implement main.cpp**

Flow:
1. Parse args
2. If `--list-ports` → collect system live, print ports table, exit
3. If `--top N` → collect system live, print top N processes, exit
4. Otherwise → collect based on category
5. If `--json` → print JSON to stdout
6. If snapshot mode → print formatted text tables to stdout
7. Exit code: 0 on success, 1 on partial failure, 2 on bad args

Formatted text output uses simple `printf`/`std::cout` with aligned columns (no FTXUI needed for snapshot mode).

**Step 2: Manual integration test**

```bash
cmake --build build
./build/cli/sys_mon --json | python3 -m json.tool  # verify valid JSON
./build/cli/sys_mon hardware
./build/cli/sys_mon system
./build/cli/sys_mon --list-ports
./build/cli/sys_mon --top 5
```

**Step 3: Commit**

```bash
git add src/cli/main.cpp
git commit -m "feat: CLI snapshot and JSON output modes"
```

### Task 16: CLI TUI mode

**Files:**
- Create: `src/cli/tui.hpp`
- Create: `src/cli/tui.cpp`
- Modify: `src/cli/main.cpp`
- Modify: `src/cli/CMakeLists.txt` — add `tui.cpp`

**Step 1: Write tui.hpp**

```cpp
#pragma once
#include "platform/platform_collector.hpp"
#include <memory>

namespace sys_mon::cli {

int runTUI(std::unique_ptr<PlatformCollector> collector, int interval_sec);

} // namespace sys_mon::cli
```

**Step 2: Implement tui.cpp with FTXUI**

Layout:
- Top bar: title + refresh interval
- Main area: two tab views (Hardware / System), switch with `h`/`s` keys
- Hardware tab: CPU info, temps, fans, disk health, GPU status, battery
- System tab: load avg, memory bar, top processes table, network table, ports table
- Bottom bar: keybinding hints (`h` hardware, `s` system, `q` quit)

Use `ftxui::Component` with `ftxui::Renderer` for each section. Wrap in a `ftxui::ScreenInteractive::Loop` with a timer-based refresh using `ftxui::ScreenInteractive::Loop::RunOnce()` or `SetInterval`.

**Step 3: Wire into main.cpp**

When `Mode::Watch`, call `runTUI()` instead of snapshot output.

**Step 4: Build and manual test**

```bash
cmake --build build
./build/cli/sys_mon --watch
```

Verify TUI renders, `h`/`s` switches tabs, `q` exits.

**Step 5: Commit**

```bash
git add src/cli/tui.hpp src/cli/tui.cpp src/cli/main.cpp src/cli/CMakeLists.txt
git commit -m "feat: TUI mode with FTXUI (hardware and system views)"
```

---

## Phase 6: Final Cleanup + All Tests

### Task 17: Run full test suite, fix any failures

**Step 1: Run all tests**

```bash
cmake --build build --target sys_mon_tests
ctest --test-dir build --output-on-failure
```

**Step 2: Fix any failures**

**Step 3: Commit**

```bash
git commit -m "fix: resolve test failures"
```

### Task 18: Update CLAUDE.md with any discovered conventions

Review what was actually built vs what was planned. Update CLAUDE.md build commands if they changed.

**Step 1: Commit**

```bash
git commit -m "docs: update CLAUDE.md with final build commands"
```
