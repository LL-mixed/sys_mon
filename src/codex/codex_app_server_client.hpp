#pragma once

#include "usage_snapshot.hpp"

#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace codex_usage {

class CodexClientError final : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

class CodexClientTimeoutError final : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

class CodexAppServerClient {
 public:
  struct Options {
    std::string codex_path;
    int timeout_seconds = 12;
    std::vector<std::pair<std::string, std::string>> env;
    std::vector<std::string> extra_args;
  };

  // Spawns `codex_path app-server --stdio`, performs the JSON-RPC handshake,
  // and returns the parsed usage snapshot. Throws CodexClientError on failure.
  UsageSnapshot fetch(const Options& options) const;
};

}  // namespace codex_usage
