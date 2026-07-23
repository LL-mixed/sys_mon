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
./build/src/cli/sys_mon layout show   # Shared GUI/TUI card layout
./build/src/cli/sys_mon layout columns 3
./build/src/cli/sys_mon layout height kimi 320
./build/src/cli/sys_mon layout height kimi auto
./build/src/cli/sys_mon layout card temperature show
./build/src/cli/sys_mon layout card gpu hide

# Testing
cmake --build build --target sys_mon_tests
ctest --test-dir build                              # Run all tests
./build/tests/sys_mon_tests "[tag]"                 # By tag: [json], [linux_static], [linux_hw_status], [linux_system], [integration], [c_api], [cli_args]
./build/tests/sys_mon_tests "test case name"        # Single test case
cd src/tauri-app && npm test                        # GUI interaction logic
```

## Test Tags

| Tag | Description |
|-----|-------------|
| `[json]` | JSON serialization (6 cases) |
| `[codex]` | Codex stale-data retention and sanitized cache recovery (2 cases) |
| `[glm]` | GLM credentials, parsing, stale-data retention, cache recovery, serialization, and CLI (7 cases) |
| `[kimi]` | Kimi credentials, managed-usage parsing, stale-data retention, serialization, and CLI (9 cases) |
| `[layout]` | Shared layout defaults, visibility, persistence, C API, and CLI (15 cases) |
| `[linux_static]` | Linux hardware static parsing (3 cases) |
| `[linux_hw_status]` | Linux hw status: temp, battery (3 cases) |
| `[linux_system]` | Linux system live: load, network, ports (3 cases) |
| `[integration]` | Real hardware collection (3 cases) |
| `[c_api]` | C API: create/destroy, collect, JSON, layout (7 cases) |
| `[cli_args]` | CLI argument parser (23 cases) |

GUI interaction helpers use Node's built-in test runner under
`src/tauri-app/tests/`. Dashboard card reordering uses Pointer Events rather
than native HTML drag/drop because it must behave consistently in Tauri's
WebKit view. The persisted layout model is the source of truth: pointer previews
may move DOM placeholders, but pointer release updates the model before the DOM
is rendered. Keep pointer targeting and layout transitions independent from
Tauri so they remain testable without launching a desktop window.
Native Tauri menu commands are mapped from fixed Rust-side IDs and dispatched
directly to the `main` WebView as the `sys-mon-layout-menu` DOM event. Keep this
single-hop bridge observable: missing WebViews and evaluation failures must be
logged rather than silently ignored.
The application icon source is
`src/tauri-app/src-tauri/icons/app-icon.svg`. Keep it as a full-bleed square
without pre-rounded corners so platform masks are applied only once. Regenerate
the platform icon set with `npx tauri icon` after changing the source; tray icons
remain independent monochrome assets.
Multi-ring cards must allocate responsive width on the parent grid or flex
tracks. Do not size a ring as a percentage of an intrinsically sized flex item;
WebKit can collapse that circular dependency and overlap the ring labels.
Single-ring provider cards must reuse the Codex ring geometry and caption
rhythm. Provider identity metadata belongs in diagnostics, not as a subtitle in
the compact dashboard card.
All provider quota rings, including Kimi's Weekly and 5H pair, visualize the
remaining percentage. Metadata below every ring shows only the reset countdown;
do not repeat the used percentage because the displayed remaining percentage
already conveys the quota state.
Provider quota rings use a three-line center: period, percentage, then
`REMAINING`. Codex uses `7D`, GLM uses `5H`, and Kimi uses `7D` and `5H` for
its paired rings.
Dashboard cards must never shrink below their content or allow descendants to
paint outside the card border. When a column exceeds the viewport, keep cards
intact and scroll the column instead of compressing individual cards. Columns
remain wheel/trackpad-scrollable, but scrollbar chrome stays hidden. Do not use
timers or transient CSS state to toggle scrollbar visibility.
CPU, GPU, and future hardware temperatures belong in the dedicated
`temperature` card. CPU and GPU cards show compute identity and utilization but
must not duplicate temperature values. Keep the temperature renderer driven by
a list of sensor readings so new sensor types do not require another card.
Card visibility is a global part of the shared dashboard layout, independent of
the active two- or three-column arrangement. Hiding a card must preserve its
order and height so showing it restores the previous placement. GUI visibility
changes use the Layout menu card dialog; TUI consumes the same persisted state,
and CLI uses `layout card CARD show|hide`.

## Architecture

Four layers, strict downward dependency:

1. **Platform Abstraction** (`src/platform/{linux,macos}/`) — implements `PlatformCollector` interface. Linux reads `/proc`/`/sys`/ioctl + lm-sensors/libudev/NVML. macOS uses `sysctl`/`IOKit`.
2. **Core Services** (`src/core/`) — the three collector categories plus shared,
   frontend-independent configuration models. Dashboard layout configuration
   lives here so the GUI, TUI, and CLI use the same validation and persistence
   rules.
   Collectors inherit `Collector` with `refresh()`.
3. **Public API** (`src/api/`, headers in `include/sys_mon/`) — C API (`sys_mon_*` functions) + C++ API (`sys_mon::Monitor` class). Shared library target `sys_mon`.
4. **CLI Frontend** (`src/cli/`) — snapshot, JSON (`--json`), TUI (`--watch`, FTXUI). Links shared library.

External usage providers live under `src/<provider>/`. Each provider directory owns
credential discovery, HTTP transport, response parsing, and its low-frequency
background refresh loop. Provider credentials and local auth paths must never be
copied into public DTOs, JSON, UI text, or error messages. Render-facing provider
DTOs remain in `include/sys_mon/data_types.hpp` so CLI, TUI, and GUI consume the
same sanitized snapshot.
Provider fetch state and data availability are independent. After the first
successful refresh, a later refresh failure must retain and publish the last
successful usage snapshot together with the failed state and actionable error.
Only providers that have never returned usable data may publish an empty state.
Persist the last successful sanitized provider snapshot under the user's cache
directory so a cold-start refresh failure can still present last-known usage.
Cache files must never contain credentials, tokens, or local authentication paths.

Data model: `HardwareStatic`, `HardwareStatus`, `SystemLive` in `include/sys_mon/data_types.hpp`. All optional fields use `std::optional`.

Dashboard layout is stored as versioned JSON under
`$XDG_CONFIG_HOME/sys_mon/layout.json` (falling back to
`~/.config/sys_mon/layout.json`). Two-column and three-column arrangements are
stored independently; card IDs are stable public identifiers and unknown or
duplicate IDs are removed during normalization. GUI card minimum heights are
also stored independently for each card in each column mode. They are edited by
dragging the card's bottom edge in Layout Edit mode and may be set or cleared
with `layout height CARD PX|auto`. The TUI intentionally ignores pixel heights
while sharing the active column count and card order.
Hidden card IDs are stored once for both column modes. Unknown hidden IDs are
discarded during normalization, and older layout files without visibility state
remain valid with every card visible.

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
- **codex_usage_core** — vendored Codex rate-limit data layer (`src/codex/`, copied from the separate `codex-usage-cpp` repo; keeps its `codex_usage::` namespace for easy upstream diffing). Provides `CompositeSnapshotSource` → `SnapshotStore` ← `RefreshScheduler`, surfaced in the TUI/GUI as a compact "Codex" panel. The store persists only its sanitized last-success snapshot for cold-start failure recovery. Links **libcurl** (system) for the banked-reset HTTPS call.
- **glm_usage_core** — GLM Coding Plan data layer (`src/glm/`). Reads OpenCode credentials locally, queries the Z.ai/ZHIPU quota and model-usage APIs, and publishes only sanitized usage snapshots. Its monitor retains and caches the last successful snapshot independently from fetch state. Files use the `glm_usage::` namespace and `glm_` filename prefix where a name could collide with another provider. Links **libcurl** and **nlohmann/json**.
- **kimi_usage_core** — Kimi Coding usage data layer (`src/kimi/`). Reads Kimi's local OAuth access token, queries the official managed `/usages` endpoint, and uses an isolated tmux/Kimi session only to refresh expired credentials or recover from response-schema drift. Publishes only sanitized quota and Extra Usage snapshots. Links **libcurl** and **nlohmann/json**.
- System libs (optional, graceful degradation): lm-sensors, libudev, NVML, IOKit

## Conventions

- C++17, CMake presets for build configuration
- All source files in Unix line endings (LF), no trailing whitespace
- Commit messages in English
- `third_party/` managed as git submodules only
