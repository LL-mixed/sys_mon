#pragma once

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace codex_usage {

struct ProxySettings {
  std::optional<std::string> http_proxy;
  std::optional<std::string> https_proxy;
  std::optional<std::string> all_proxy;
  std::optional<std::string> no_proxy;
};

bool operator==(const ProxySettings& lhs, const ProxySettings& rhs);

struct ConfigProxy {
  std::optional<std::string> http;
  std::optional<std::string> https;
  std::optional<std::string> all;
  std::optional<std::string> no_proxy;
};

struct ProxyResolverInput {
  // CLI `--proxy <url>` populates `all` only; finer control is delegated to
  // the configuration file.
  std::optional<std::string> cli_all_proxy;
  ConfigProxy config_proxy;
  bool use_env = true;
};

class EnvProvider {
 public:
  virtual ~EnvProvider() = default;
  virtual std::optional<std::string> lookup(std::string_view name) const = 0;
};

class SystemEnvProvider final : public EnvProvider {
 public:
  std::optional<std::string> lookup(std::string_view name) const override;
};

// InMemoryEnvProvider is exposed for tests and for callers that want to inject
// a captive environment (e.g. when constructing the codex subprocess).
class InMemoryEnvProvider final : public EnvProvider {
 public:
  InMemoryEnvProvider();
  explicit InMemoryEnvProvider(std::vector<std::pair<std::string, std::string>> entries);

  void set(std::string key, std::string value);
  void clear(std::string_view key);
  std::optional<std::string> lookup(std::string_view name) const override;

  const std::vector<std::pair<std::string, std::string>>& entries() const { return entries_; }

 private:
  std::vector<std::pair<std::string, std::string>> entries_;
};

class ProxyResolver {
 public:
  explicit ProxyResolver(const EnvProvider& env);

  ProxySettings resolve(const ProxyResolverInput& input) const;

 private:
  const EnvProvider& env_;

  std::optional<std::string> lookupByNames(const std::vector<std::string_view>& names) const;
};

}  // namespace codex_usage
