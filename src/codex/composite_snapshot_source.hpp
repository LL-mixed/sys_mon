#pragma once

#include "auth_context.hpp"
#include "codex_app_server_client.hpp"
#include "proxy_resolver.hpp"
#include "snapshot_source.hpp"

#include <filesystem>
#include <string>

namespace codex_usage {

struct CompositeSnapshotSourceOptions {
  std::string codex_path;
  ProxySettings proxy;
  int timeout_seconds = 12;
  std::filesystem::path auth_path;
};

// Calls Codex app-server for the primary snapshot, then enriches it with banked
// reset credits via the ChatGPT backend. Reset-credit failure is downgraded to
// a warning (mirrors the standalone CLI behaviour).
class CompositeSnapshotSource final : public SnapshotSource {
 public:
  explicit CompositeSnapshotSource(CompositeSnapshotSourceOptions options);

  SnapshotFetchResult fetch() override;

 private:
  CompositeSnapshotSourceOptions options_;
};

}  // namespace codex_usage
