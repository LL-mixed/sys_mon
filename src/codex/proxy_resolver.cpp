#include "proxy_resolver.hpp"

#include <algorithm>
#include <cstdlib>
#include <utility>

namespace codex_usage {

bool operator==(const ProxySettings& lhs, const ProxySettings& rhs) {
  return lhs.http_proxy == rhs.http_proxy && lhs.https_proxy == rhs.https_proxy &&
         lhs.all_proxy == rhs.all_proxy && lhs.no_proxy == rhs.no_proxy;
}

std::optional<std::string> SystemEnvProvider::lookup(std::string_view name) const {
  // ::getenv requires a null-terminated key. name is unlikely to contain a
  // null, but we copy defensively to keep the ABI simple.
  std::string key(name);
  const char* value = ::getenv(key.c_str());
  if (value == nullptr || value[0] == '\0') {
    return std::nullopt;
  }
  return std::string(value);
}

InMemoryEnvProvider::InMemoryEnvProvider() = default;

InMemoryEnvProvider::InMemoryEnvProvider(std::vector<std::pair<std::string, std::string>> entries)
    : entries_(std::move(entries)) {}

void InMemoryEnvProvider::set(std::string key, std::string value) {
  for (auto& entry : entries_) {
    if (entry.first == key) {
      entry.second = std::move(value);
      return;
    }
  }
  entries_.emplace_back(std::move(key), std::move(value));
}

void InMemoryEnvProvider::clear(std::string_view key) {
  std::string key_str(key);
  entries_.erase(
      std::remove_if(entries_.begin(), entries_.end(),
                     [&](const auto& entry) { return entry.first == key_str; }),
      entries_.end());
}

std::optional<std::string> InMemoryEnvProvider::lookup(std::string_view name) const {
  for (const auto& entry : entries_) {
    if (entry.first == name) {
      if (entry.second.empty()) {
        return std::nullopt;
      }
      return entry.second;
    }
  }
  return std::nullopt;
}

ProxyResolver::ProxyResolver(const EnvProvider& env) : env_(env) {}

ProxySettings ProxyResolver::resolve(const ProxyResolverInput& input) const {
  ProxySettings out;

  if (input.cli_all_proxy) {
    out.all_proxy = input.cli_all_proxy;
  } else if (input.config_proxy.all) {
    out.all_proxy = input.config_proxy.all;
  } else if (input.use_env) {
    out.all_proxy = lookupByNames({"ALL_PROXY", "all_proxy"});
  }

  if (input.config_proxy.http) {
    out.http_proxy = input.config_proxy.http;
  } else if (input.use_env) {
    out.http_proxy = lookupByNames({"HTTP_PROXY", "http_proxy"});
  }

  if (input.config_proxy.https) {
    out.https_proxy = input.config_proxy.https;
  } else if (input.use_env) {
    out.https_proxy = lookupByNames({"HTTPS_PROXY", "https_proxy"});
  }

  if (input.config_proxy.no_proxy) {
    out.no_proxy = input.config_proxy.no_proxy;
  } else if (input.use_env) {
    out.no_proxy = lookupByNames({"NO_PROXY", "no_proxy"});
  }

  return out;
}

std::optional<std::string> ProxyResolver::lookupByNames(
    const std::vector<std::string_view>& names) const {
  for (auto name : names) {
    if (auto value = env_.lookup(name)) {
      return value;
    }
  }
  return std::nullopt;
}

}  // namespace codex_usage
