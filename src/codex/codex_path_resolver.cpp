#include "codex_path_resolver.hpp"

#include <algorithm>
#include <cstdlib>
#include <stdexcept>
#include <unistd.h>

namespace codex_usage {

bool SystemFileChecker::isExecutable(const std::string& path) const {
  return ::access(path.c_str(), X_OK) == 0;
}

void InMemoryFileChecker::markExecutable(std::string path) {
  if (std::find(paths_.begin(), paths_.end(), path) == paths_.end()) {
    paths_.push_back(std::move(path));
  }
}

bool InMemoryFileChecker::isExecutable(const std::string& path) const {
  return std::find(paths_.begin(), paths_.end(), path) != paths_.end();
}

CodexPathResolver::CodexPathResolver(const EnvProvider& env, const FileChecker& fs)
    : env_(env), fs_(fs) {}

std::vector<std::string> CodexPathResolver::default_candidate_paths() {
  return {
      "/Applications/ChatGPT.app/Contents/Resources/codex",
      "/Applications/Codex.app/Contents/Resources/codex",
      "/opt/homebrew/bin/codex",
      "/usr/local/bin/codex",
  };
}

std::string CodexPathResolver::resolve(const std::optional<std::string>& explicit_path) const {
  if (explicit_path.has_value()) {
    if (fs_.isExecutable(*explicit_path)) {
      return *explicit_path;
    }
    throw CodexPathResolverError("codex executable not found at: " + *explicit_path);
  }

  std::vector<std::string> candidates;
  if (auto envPath = env_.lookup("CODEX_CLI_PATH")) {
    candidates.push_back(*envPath);
  }
  auto defaults = default_candidate_paths();
  candidates.insert(candidates.end(), defaults.begin(), defaults.end());

  for (const auto& candidate : candidates) {
    if (fs_.isExecutable(candidate)) {
      return candidate;
    }
  }

  throw CodexPathResolverError(
      "codex executable not found; install codex CLI, set CODEX_CLI_PATH, or use --codex-path");
}

}  // namespace codex_usage
