# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Project Overview

sys_mon — system monitoring tool. Provides hardware and system status via CLI (snapshot/JSON/TUI) and embeddable shared library (C + C++ API). Design doc: `docs/plans/2026-04-26-system-monitor-design.md`.

## Build Commands

```bash
cmake --preset debug          # Configure (debug)
cmake --build build           # Build all targets
cmake --build build --target sys_mon_cli     # Build CLI only
cmake --build build --target sys_mon         # Build shared library only
cmake --build build --target sys_mon_tests   # Build tests
ctest --test-dir build                         # Run all tests
./build/tests/sys_mon_tests "[tag]"           # Run specific test suite
./build/tests/sys_mon_tests "test case name"  # Run single test case
```

## Architecture

Four layers, strict downward dependency:

1. **Platform Abstraction** (`src/platform/{linux,macos}/`) — implements `PlatformCollector` interface. Linux reads `/proc`/`/sys`/ioctl + lm-sensors/libudev/NVML. macOS uses `sysctl`/`IOKit`.
2. **Core Collectors** (`src/core/`) — three categories: `HardwareStaticCollector` (cached), `HardwareStatusCollector`, `SystemLiveCollector`. All inherit `Collector` with `refresh()`.
3. **Public API** (`src/api/`, headers in `include/sys_mon/`) — C API (`sys_mon_*` functions) + C++ API (`sys_mon::Monitor` class). Shared library target `sys_mon`.
4. **CLI Frontend** (`src/cli/`) — snapshot, JSON (`--json`), TUI (`--watch`, FTXUI). Links shared library.

Data model: `HardwareStatic`, `HardwareStatus`, `SystemLive` in `src/core/`. All optional fields use `std::optional`.

## Platform Handling

Platform source selected via CMake conditional `target_sources`. No `#ifdef` scattered in code — platform-specific logic lives exclusively in `src/platform/{linux,macos}/`.

Collectors accept injectable data source paths for testing:
```cpp
LinuxCollector();                                  // production
LinuxCollector(const std::string& fake_proc_path); // test with fixtures
```

## Dependencies

- **FTXUI** — TUI rendering (git submodule)
- **nlohmann/json** — JSON serialization (git submodule)
- **Catch2** — test framework (FetchContent)
- System libs (optional, graceful degradation): lm-sensors, libudev, NVML, IOKit

## Conventions

- C++17, CMake presets for build configuration
- All source files in Unix line endings (LF), no trailing whitespace
- Commit messages in English
- `third_party/` managed as git submodules only
