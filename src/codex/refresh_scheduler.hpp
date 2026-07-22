#pragma once

#include "snapshot_source.hpp"
#include "snapshot_store.hpp"

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace codex_usage {

// Drives periodic and immediate fetches on a dedicated worker thread.
//
// Lifecycle: construct → start() → optionally triggerImmediate() any number of
// times → stop() (or destroy). Destructor joins the worker thread.
//
// Debounce: triggerImmediate() collapses multiple calls within 1 second into a
// single fetch so users mashing `r` do not spawn concurrent codex processes.
class RefreshScheduler {
 public:
  RefreshScheduler(SnapshotSource& source, SnapshotStore& store,
                   std::chrono::milliseconds interval);
  ~RefreshScheduler();

  RefreshScheduler(const RefreshScheduler&) = delete;
  RefreshScheduler& operator=(const RefreshScheduler&) = delete;

  void start();
  void stop();
  void triggerImmediate();

 private:
  SnapshotSource& source_;
  SnapshotStore& store_;
  std::chrono::milliseconds interval_;

  std::mutex mutex_;
  std::condition_variable cv_;
  bool stopped_ = false;
  bool immediate_requested_ = false;
  std::thread thread_;

  void run();
};

}  // namespace codex_usage
