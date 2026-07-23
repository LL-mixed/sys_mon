#pragma once

#include "snapshot_source.hpp"
#include "usage_snapshot.hpp"

#include <chrono>
#include <functional>
#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace codex_usage {

// Immutable snapshot of what the UI should render. Copied under the store mutex
// so the UI thread can read without holding the lock.
struct StoreSnapshot {
  FetchState state = FetchState::kIdle;
  std::optional<UsageSnapshot> last_snapshot;
  std::optional<std::string> last_error;
  std::vector<std::string> last_warnings;
  std::optional<std::chrono::system_clock::time_point> last_success_at;
  std::optional<std::chrono::system_clock::time_point> fetched_at;
  std::optional<std::chrono::system_clock::time_point> next_refresh_at;
};

std::optional<UsageSnapshot> load_cached_usage(
    std::optional<std::filesystem::path> cache_path = std::nullopt);
void save_cached_usage(
    const UsageSnapshot& usage,
    std::optional<std::filesystem::path> cache_path = std::nullopt);

// Thread-safe state shared between the worker (writer) and UI (reader).
// All operations are O(1) under a short critical section.
class SnapshotStore {
 public:
  using ChangeCallback = std::function<void()>;

  explicit SnapshotStore(
      std::optional<std::filesystem::path> cache_path = std::nullopt);

  // Registers a callback invoked after every successful state transition.
  // The callback runs on the worker thread; callers are expected to forward
  // to their UI loop (e.g. via ScreenInteractive::PostEvent).
  void set_change_callback(ChangeCallback callback);

  StoreSnapshot snapshot() const;

  // Transitions to kRefreshing and records the next scheduled refresh.
  void mark_refreshing(std::chrono::system_clock::time_point next_refresh);

  // Applies a fetch result: kSuccess if it carried a snapshot, kFailed otherwise.
  // Warnings always overwrite the previous batch.
  void apply(SnapshotFetchResult result, std::chrono::system_clock::time_point next_refresh);

 private:
  mutable std::mutex mutex_;
  StoreSnapshot state_;
  ChangeCallback callback_;
  std::optional<std::filesystem::path> cache_path_;

  void notifyChange();
};

}  // namespace codex_usage
