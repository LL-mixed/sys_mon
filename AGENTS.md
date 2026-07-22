# AGENTS.md

This file provides guidance to Code Agents (like opencode/kimi/zcode) when working with code in this repository.

## Project Overview

sys_mon — system monitoring tool. Provides hardware and system status via CLI (snapshot/JSON/TUI) and embeddable shared library (C + C++ API). Design doc: `docs/plans/2026-04-26-system-monitor-design.md`.

## Build Commands

```bash
cmake --preset debug                  # Configure (debug, with tests)
cmake --build build                   # Build all targets
./build/src/cli/sys_mon               # Run CLI (snapshot mode)
./build/src/cli/sys_mon --json        # JSON output
./build/src/cli/sys_mon --watch       # TUI mode

# Testing
cmake --build build --target sys_mon_tests
ctest --test-dir build                              # Run all tests
./build/tests/sys_mon_tests "[tag]"                 # By tag: [json], [linux_static], [linux_hw_status], [linux_system], [integration], [c_api], [cli_args]
./build/tests/sys_mon_tests "test case name"        # Single test case
```

## Test Tags

| Tag | Description |
|-----|-------------|
| `[json]` | JSON serialization (6 cases) |
| `[glm]` | GLM credentials, response parsing, serialization, and CLI (5 cases) |
| `[kimi]` | Kimi credentials, managed-usage parsing, serialization, and CLI (5 cases) |
| `[linux_static]` | Linux hardware static parsing (3 cases) |
| `[linux_hw_status]` | Linux hw status: temp, battery (3 cases) |
| `[linux_system]` | Linux system live: load, network, ports (3 cases) |
| `[integration]` | Real hardware collection (3 cases) |
| `[c_api]` | C API: create/destroy, collect, JSON (6 cases) |
| `[cli_args]` | CLI argument parser (16 cases) |

## Architecture

Four layers, strict downward dependency:

1. **Platform Abstraction** (`src/platform/{linux,macos}/`) — implements `PlatformCollector` interface. Linux reads `/proc`/`/sys`/ioctl + lm-sensors/libudev/NVML. macOS uses `sysctl`/`IOKit`.
2. **Core Collectors** (`src/core/`) — three categories: `HardwareStaticCollector` (cached), `HardwareStatusCollector`, `SystemLiveCollector`. All inherit `Collector` with `refresh()`.
3. **Public API** (`src/api/`, headers in `include/sys_mon/`) — C API (`sys_mon_*` functions) + C++ API (`sys_mon::Monitor` class). Shared library target `sys_mon`.
4. **CLI Frontend** (`src/cli/`) — snapshot, JSON (`--json`), TUI (`--watch`, FTXUI). Links shared library.

External usage providers live under `src/<provider>/`. Each provider directory owns
credential discovery, HTTP transport, response parsing, and its low-frequency
background refresh loop. Provider credentials and local auth paths must never be
copied into public DTOs, JSON, UI text, or error messages. Render-facing provider
DTOs remain in `include/sys_mon/data_types.hpp` so CLI, TUI, and GUI consume the
same sanitized snapshot.

Data model: `HardwareStatic`, `HardwareStatus`, `SystemLive` in `include/sys_mon/data_types.hpp`. All optional fields use `std::optional`.

## Platform Handling

Platform source selected via CMake `if(UNIX AND NOT APPLE)` conditionals. No `#ifdef` scattered in code — platform-specific logic lives exclusively in `src/platform/{linux,macos}/`.

Collectors accept injectable data source paths for testing:
```cpp
LinuxCollector();                                  // production
LinuxCollector(const std::string& fake_proc_path); // test with fixtures
```

## Dependencies

- **FTXUI** — TUI rendering (git submodule)
- **nlohmann/json** — JSON serialization (git submodule)
- **Catch2** — test framework (FetchContent)
- **codex_usage_core** — vendored Codex rate-limit data layer (`src/codex/`, copied from the separate `codex-usage-cpp` repo; keeps its `codex_usage::` namespace for easy upstream diffing). Provides `CompositeSnapshotSource` → `SnapshotStore` ← `RefreshScheduler`, surfaced in the TUI/GUI as a compact "Codex" panel. Links **libcurl** (system) for the banked-reset HTTPS call.
- **glm_usage_core** — GLM Coding Plan data layer (`src/glm/`). Reads OpenCode credentials locally, queries the Z.ai/ZHIPU quota and model-usage APIs, and publishes only sanitized usage snapshots. Files use the `glm_usage::` namespace and `glm_` filename prefix where a name could collide with another provider. Links **libcurl** and **nlohmann/json**.
- **kimi_usage_core** — Kimi Coding usage data layer (`src/kimi/`). Reads Kimi's local OAuth access token, queries the official managed `/usages` endpoint, and uses an isolated tmux/Kimi session only to refresh expired credentials or recover from response-schema drift. Publishes only sanitized quota and Extra Usage snapshots. Links **libcurl** and **nlohmann/json**.
- System libs (optional, graceful degradation): lm-sensors, libudev, NVML, IOKit

## Conventions

- C++17, CMake presets for build configuration
- All source files in Unix line endings (LF), no trailing whitespace
- Commit messages in English
- `third_party/` managed as git submodules only
