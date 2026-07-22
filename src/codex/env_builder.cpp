#include "env_builder.hpp"

#include <algorithm>
#include <cstdlib>
#include <string>

extern char** environ;

namespace codex_usage {

namespace env_builder {

namespace {

void removeKey(std::vector<std::pair<std::string, std::string>>& env, const std::string& key) {
  env.erase(std::remove_if(env.begin(), env.end(),
                           [&](const auto& entry) { return entry.first == key; }),
            env.end());
}

void setKey(std::vector<std::pair<std::string, std::string>>& env, const std::string& key,
            const std::string& value) {
  for (auto& entry : env) {
    if (entry.first == key) {
      entry.second = value;
      return;
    }
  }
  env.emplace_back(key, value);
}

void applyField(std::vector<std::pair<std::string, std::string>>& env, const char* upper_key,
                const char* lower_key, const std::optional<std::string>& value) {
  removeKey(env, upper_key);
  removeKey(env, lower_key);
  if (value.has_value()) {
    setKey(env, upper_key, *value);
    setKey(env, lower_key, *value);
  }
}

}  // namespace

std::vector<std::pair<std::string, std::string>> current_process_env() {
  std::vector<std::pair<std::string, std::string>> env;
  for (char** cursor = environ; cursor != nullptr && *cursor != nullptr; ++cursor) {
    std::string entry(*cursor);
    auto pos = entry.find('=');
    if (pos == std::string::npos) {
      continue;
    }
    env.emplace_back(entry.substr(0, pos), entry.substr(pos + 1));
  }
  return env;
}

std::vector<std::pair<std::string, std::string>> apply_proxy(
    std::vector<std::pair<std::string, std::string>> env, const ProxySettings& proxy) {
  applyField(env, "HTTP_PROXY", "http_proxy", proxy.http_proxy);
  applyField(env, "HTTPS_PROXY", "https_proxy", proxy.https_proxy);
  applyField(env, "ALL_PROXY", "all_proxy", proxy.all_proxy);
  applyField(env, "NO_PROXY", "no_proxy", proxy.no_proxy);
  return env;
}

}  // namespace env_builder

}  // namespace codex_usage
