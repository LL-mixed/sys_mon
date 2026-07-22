#pragma once

#include <chrono>
#include <condition_variable>
#include <ctime>
#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

namespace kimi_usage {

enum class FetchState { kIdle, kRefreshing, kSuccess, kFailed };

struct Credentials {
  std::string access_token;
  std::optional<std::time_t> expires_at;
};

struct UsageSnapshot {
  double weekly_used_percent = 0.0;
  std::optional<std::time_t> weekly_reset_at;
  std::optional<double> five_hour_used_percent;
  std::optional<std::time_t> five_hour_reset_at;
  std::optional<long long> extra_used_cents;
  std::optional<long long> monthly_limit_cents;
  std::optional<long long> balance_cents;
  std::string currency;
};

struct StoreSnapshot {
  FetchState state = FetchState::kIdle;
  std::optional<UsageSnapshot> usage;
  std::string last_error;
};

std::optional<Credentials> parse_credentials_json(const std::string& body);
std::optional<Credentials> load_credentials(
    std::optional<std::filesystem::path> credentials_path = std::nullopt);

UsageSnapshot parse_usage_json(const std::string& body,
                               std::time_t now = std::time(nullptr));
UsageSnapshot parse_usage_pane(const std::string& body,
                               std::time_t now = std::time(nullptr));

class Client {
 public:
  UsageSnapshot fetch(int timeout_seconds = 8) const;
};

class Monitor {
 public:
  using ChangeCallback = std::function<void()>;

  explicit Monitor(std::chrono::milliseconds interval = std::chrono::minutes(5));
  ~Monitor();

  Monitor(const Monitor&) = delete;
  Monitor& operator=(const Monitor&) = delete;

  void start();
  void stop();
  void set_change_callback(ChangeCallback callback);
  StoreSnapshot snapshot() const;

 private:
  void run();
  void publish(StoreSnapshot state);

  std::chrono::milliseconds interval_;
  mutable std::mutex mutex_;
  std::condition_variable cv_;
  std::thread thread_;
  bool stopped_ = true;
  StoreSnapshot state_;
  ChangeCallback callback_;
};

}  // namespace kimi_usage
