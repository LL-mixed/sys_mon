#include "codex_options.hpp"

#include "auth_context.hpp"
#include "codex_path_resolver.hpp"
#include "config_loader.hpp"
#include "proxy_resolver.hpp"

#include <filesystem>
#include <utility>

namespace codex_usage {

CompositeSnapshotSourceOptions resolve_default_options(
    std::optional<std::string> explicit_codex_path,
    std::optional<std::string> explicit_config_path,
    int timeout_seconds) {
  SystemEnvProvider env_provider;

  // 1. Load the config file (missing file => empty config, no throw).
  ConfigFile config;
  std::optional<std::string> config_path = explicit_config_path;
  if (!config_path) {
    config_path = config_loader::default_config_path(env_provider);
  }
  if (config_path) {
    try {
      config = config_loader::load_from_path(*config_path);
    } catch (const ConfigParseError&) {
      // A malformed config file is treated as empty, matching the CLI's
      // tolerance for a missing file. The proxy simply stays unresolved.
    }
  }

  // 2. Resolve the proxy: config file > environment, no CLI override here.
  ProxyResolverInput proxy_input;
  proxy_input.config_proxy = config.proxy;
  proxy_input.use_env = true;
  ProxyResolver proxy_resolver(env_provider);
  ProxySettings proxy_settings = proxy_resolver.resolve(proxy_input);

  // 3. Codex binary path: explicit > config > resolver default candidates.
  std::string codex_path;
  if (explicit_codex_path) {
    codex_path = *explicit_codex_path;
  } else if (config.codex_path) {
    codex_path = *config.codex_path;
  } else {
    SystemFileChecker file_checker;
    CodexPathResolver path_resolver(env_provider, file_checker);
    try {
      codex_path = path_resolver.resolve(std::nullopt);
    } catch (const CodexPathResolverError&) {
      // No codex binary found — leave empty; the fetch will fail fast and the
      // panel degrades gracefully.
    }
  }

  // 4. Effective timeout: config > default.
  int effective_timeout = timeout_seconds;
  if (config.timeout_seconds.has_value() && *config.timeout_seconds > 0) {
    effective_timeout = *config.timeout_seconds;
  }

  CompositeSnapshotSourceOptions options;
  options.codex_path = codex_path;
  options.proxy = proxy_settings;
  options.timeout_seconds = effective_timeout;
  // Resolve the auth path explicitly — CompositeSnapshotSource::fetch() calls
  // load_auth_context(auth_path) which does NOT fall back to default_auth_path()
  // on an empty path; it would throw AuthContextError and banked resets would
  // be silently dropped. default_auth_path() honours $CODEX_HOME then ~/.codex.
  options.auth_path = default_auth_path();
  return options;
}

}  // namespace codex_usage
