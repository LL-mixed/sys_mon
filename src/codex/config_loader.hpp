#pragma once

#include "proxy_resolver.hpp"

#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>

namespace codex_usage {

struct ConfigFile {
  ConfigProxy proxy;
  std::optional<std::string> codex_path;
  std::optional<int> timeout_seconds;
};

class ConfigParseError final : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

namespace config_loader {

// Resolves `$XDG_CONFIG_HOME/codex-usage/config.json`, falling back to
// `$HOME/.config/codex-usage/config.json`. Returns std::nullopt when neither
// environment variable is available.
std::optional<std::string> default_config_path(const EnvProvider& env);

// Parses a configuration file. A missing file is treated as an empty config
// and does not raise. Malformed JSON or invalid types raise ConfigParseError.
ConfigFile load_from_path(const std::filesystem::path& path);

}  // namespace config_loader

}  // namespace codex_usage
