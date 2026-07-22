#include "snapshot_store.hpp"

#include <utility>

namespace codex_usage {

void SnapshotStore::set_change_callback(ChangeCallback callback) {
  const std::lock_guard<std::mutex> lock(mutex_);
  callback_ = std::move(callback);
}

StoreSnapshot SnapshotStore::snapshot() const {
  const std::lock_guard<std::mutex> lock(mutex_);
  return state_;
}

void SnapshotStore::mark_refreshing(std::chrono::system_clock::time_point next_refresh) {
  {
    const std::lock_guard<std::mutex> lock(mutex_);
    state_.state = FetchState::kRefreshing;
    state_.next_refresh_at = next_refresh;
  }
  notifyChange();
}

void SnapshotStore::apply(SnapshotFetchResult result,
                          std::chrono::system_clock::time_point next_refresh) {
  {
    const std::lock_guard<std::mutex> lock(mutex_);
    state_.fetched_at = result.fetched_at;
    state_.next_refresh_at = next_refresh;
    state_.last_warnings = std::move(result.warnings);
    if (result.snapshot.has_value()) {
      state_.state = FetchState::kSuccess;
      state_.last_snapshot = std::move(*result.snapshot);
      state_.last_error = std::move(result.error);
      state_.last_success_at = result.fetched_at;
    } else {
      state_.state = FetchState::kFailed;
      state_.last_error = std::move(result.error);
    }
  }
  notifyChange();
}

void SnapshotStore::notifyChange() {
  ChangeCallback local;
  {
    const std::lock_guard<std::mutex> lock(mutex_);
    local = callback_;
  }
  if (local) {
    local();
  }
}

}  // namespace codex_usage
