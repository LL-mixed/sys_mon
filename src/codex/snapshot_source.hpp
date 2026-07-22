#pragma once

#include "usage_snapshot.hpp"

#include <chrono>
#include <optional>
#include <string>
#include <vector>

namespace codex_usage {

enum class FetchState { kIdle, kRefreshing, kSuccess, kFailed };

struct SnapshotFetchResult {
  std::optional<UsageSnapshot> snapshot;
  std::optional<std::string> error;
  std::vector<std::string> warnings;
  std::chrono::system_clock::time_point fetched_at;
};

// Abstracts "produce the latest snapshot" so the scheduler/UI/tests can be
// agnostic to whether the data comes from a live codex subprocess, a mock, or
// a fixture file.
class SnapshotSource {
 public:
  virtual ~SnapshotSource() = default;
  virtual SnapshotFetchResult fetch() = 0;
};

}  // namespace codex_usage
