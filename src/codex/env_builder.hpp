#pragma once

#include "proxy_resolver.hpp"

#include <utility>
#include <vector>

namespace codex_usage {

namespace env_builder {

// Snapshot of the current process environment. Each entry preserves the
// original insertion order so callers can reason about precedence.
std::vector<std::pair<std::string, std::string>> current_process_env();

// Returns a copy of `env` with proxy variables replaced according to `proxy`.
// `std::nullopt` removes the variable; a populated optional overrides it.
// Both upper- and lower-case variants are normalised so the subprocess never
// inherits stale proxy values from the parent shell.
std::vector<std::pair<std::string, std::string>> apply_proxy(
    std::vector<std::pair<std::string, std::string>> env,
    const ProxySettings& proxy);

}  // namespace env_builder

}  // namespace codex_usage
