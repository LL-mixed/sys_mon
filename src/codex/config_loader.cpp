#include "config_loader.hpp"

#include <nlohmann/json.hpp>

#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>

namespace codex_usage {

namespace {

std::optional<std::string> readTextFile(const std::filesystem::path& path) {
  std::ifstream input(path, std::ios::binary);
  if (!input.is_open()) {
    return std::nullopt;
  }
  std::ostringstream buffer;
  buffer << input.rdbuf();
  return buffer.str();
}

std::optional<std::string> optionalString(const nlohmann::json& parent, const char* key) {
  if (!parent.contains(key)) {
    return std::nullopt;
  }
  const auto& value = parent.at(key);
  if (value.is_null()) {
    return std::nullopt;
  }
  if (!value.is_string()) {
    throw ConfigParseError(std::string("config field '") + key + "' must be a string");
  }
  return value.get<std::string>();
}

std::optional<int> optionalInt(const nlohmann::json& parent, const char* key) {
  if (!parent.contains(key)) {
    return std::nullopt;
  }
  const auto& value = parent.at(key);
  if (value.is_null()) {
    return std::nullopt;
  }
  if (!value.is_number_integer()) {
    throw ConfigParseError(std::string("config field '") + key + "' must be an integer");
  }
  return value.get<int>();
}

ConfigProxy parseProxy(const nlohmann::json& root) {
  ConfigProxy proxy;
  if (!root.contains("proxy") || root.at("proxy").is_null()) {
    return proxy;
  }
  const auto& proxyJson = root.at("proxy");
  if (!proxyJson.is_object()) {
    throw ConfigParseError("config field 'proxy' must be an object");
  }
  proxy.http = optionalString(proxyJson, "http");
  proxy.https = optionalString(proxyJson, "https");
  proxy.all = optionalString(proxyJson, "all");
  proxy.no_proxy = optionalString(proxyJson, "no_proxy");
  return proxy;
}

}  // namespace

namespace config_loader {

std::optional<std::string> default_config_path(const EnvProvider& env) {
  if (auto xdg = env.lookup("XDG_CONFIG_HOME")) {
    std::filesystem::path base(*xdg);
    return (base / "codex-usage" / "config.json").string();
  }
  if (auto home = env.lookup("HOME")) {
    std::filesystem::path base(*home);
    return (base / ".config" / "codex-usage" / "config.json").string();
  }
  return std::nullopt;
}

ConfigFile load_from_path(const std::filesystem::path& path) {
  ConfigFile config;
  auto text = readTextFile(path);
  if (!text.has_value()) {
    return config;
  }

  nlohmann::json root;
  try {
    root = nlohmann::json::parse(*text);
  } catch (const nlohmann::json::parse_error& error) {
    throw ConfigParseError(std::string("failed to parse config: ") + error.what());
  }

  if (!root.is_object()) {
    throw ConfigParseError("config root must be an object");
  }

  config.proxy = parseProxy(root);
  config.codex_path = optionalString(root, "codex_path");
  config.timeout_seconds = optionalInt(root, "timeout_seconds");
  return config;
}

}  // namespace config_loader

}  // namespace codex_usage
