#include "refresh_scheduler.hpp"

#include <chrono>
#include <utility>

namespace codex_usage {

namespace {

constexpr auto kImmediateDebounce = std::chrono::seconds(1);

}  // namespace

RefreshScheduler::RefreshScheduler(SnapshotSource& source, SnapshotStore& store,
                                   std::chrono::milliseconds interval)
    : source_(source), store_(store), interval_(interval) {}

RefreshScheduler::~RefreshScheduler() { stop(); }

void RefreshScheduler::start() {
  {
    const std::lock_guard<std::mutex> lock(mutex_);
    if (thread_.joinable()) {
      return;
    }
    stopped_ = false;
    immediate_requested_ = true;
  }
  thread_ = std::thread([this] { run(); });
}

void RefreshScheduler::stop() {
  {
    const std::lock_guard<std::mutex> lock(mutex_);
    if (stopped_) {
      return;
    }
    stopped_ = true;
    cv_.notify_all();
  }
  if (thread_.joinable()) {
    thread_.join();
  }
}

void RefreshScheduler::triggerImmediate() {
  const std::lock_guard<std::mutex> lock(mutex_);
  if (immediate_requested_) {
    return;
  }
  immediate_requested_ = true;
  cv_.notify_all();
}

void RefreshScheduler::run() {
  while (true) {
    std::chrono::system_clock::time_point refresh_start = std::chrono::system_clock::now();
    // Mark "refreshing" with a provisional deadline based on the loop start so
    // the UI has something to display before the fetch completes.
    store_.mark_refreshing(refresh_start + interval_);

    SnapshotFetchResult result;
    try {
      result = source_.fetch();
    } catch (const std::exception& error) {
      result.error = error.what();
      result.fetched_at = std::chrono::system_clock::now();
    }
    // Recompute next_refresh_at after the fetch completes so the displayed
    // deadline accounts for the time the fetch actually took.
    store_.apply(std::move(result), std::chrono::system_clock::now() + interval_);

    std::unique_lock<std::mutex> lock(mutex_);
    cv_.wait_for(lock, interval_, [this] {
      return stopped_ || (immediate_requested_ && !stopped_);
    });
    if (stopped_) {
      return;
    }
    // Honour the immediate request but keep a small debounce to coalesce
    // rapid key presses.
    if (immediate_requested_) {
      cv_.wait_for(lock, kImmediateDebounce, [this] { return stopped_; });
      immediate_requested_ = false;
      if (stopped_) {
        return;
      }
    }
  }
}

}  // namespace codex_usage
