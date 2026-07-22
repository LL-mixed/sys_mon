#pragma once

#include "composite_snapshot_source.hpp"

#include <optional>
#include <string>

namespace codex_usage {

// Builds the CompositeSnapshotSourceOptions exactly as the upstream
// codex-usage CLI does: resolves the proxy from the config file
// ($XDG_CONFIG_HOME/codex-usage/config.json or ~/.config/codex-usage/config.json)
// merged with the process environment (HTTP_PROXY/HTTPS_PROXY/ALL_PROXY), and
// resolves the codex binary path / auth path from their defaults. A missing
// config file is treated as empty (no proxy) — matching upstream behaviour.
//
// Callers may override individual pieces: an explicit codex_path bypasses the
// path resolver, and an explicit config_path bypasses the default location.
CompositeSnapshotSourceOptions resolve_default_options(
    std::optional<std::string> codex_path = std::nullopt,
    std::optional<std::string> config_path = std::nullopt,
    int timeout_seconds = 12);

}  // namespace codex_usage
