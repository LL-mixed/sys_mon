#pragma once

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <ctime>
#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

namespace glm_usage {

enum class Platform { kZai, kZhipu };
enum class FetchState { kIdle, kRefreshing, kSuccess, kFailed };

struct Credentials {
  std::string token;
  Platform platform = Platform::kZai;
};

struct UsageSnapshot {
  double five_hour_used_percent = 0.0;
  std::optional<std::time_t> reset_at;
  std::optional<double> weekly_used_percent;
  std::optional<std::uint64_t> accumulated_tokens;
  std::optional<std::uint64_t> accumulated_calls;
  std::string plan_level;
  std::string platform;
};

struct StoreSnapshot {
  FetchState state = FetchState::kIdle;
  std::optional<UsageSnapshot> usage;
  std::string last_error;
};

StoreSnapshot mark_refresh_failed(StoreSnapshot current, std::string error);
std::optional<UsageSnapshot> load_cached_usage(
    std::optional<std::filesystem::path> cache_path = std::nullopt);
void save_cached_usage(
    const UsageSnapshot& usage,
    std::optional<std::filesystem::path> cache_path = std::nullopt);

std::optional<Credentials> parse_credentials_json(const std::string& body);
std::optional<Credentials> load_credentials(
    std::optional<std::filesystem::path> auth_path = std::nullopt);

UsageSnapshot parse_usage_responses(
    const std::string& quota_body,
    const std::optional<std::string>& model_usage_body,
    Platform platform);

class Client {
 public:
  UsageSnapshot fetch(const Credentials& credentials, int timeout_seconds = 10) const;
};

class Monitor {
 public:
  using ChangeCallback = std::function<void()>;

  explicit Monitor(
      std::chrono::milliseconds interval = std::chrono::minutes(5),
      std::optional<std::filesystem::path> cache_path = std::nullopt);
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
  std::optional<std::filesystem::path> cache_path_;
  mutable std::mutex mutex_;
  std::condition_variable cv_;
  std::thread thread_;
  bool stopped_ = true;
  StoreSnapshot state_;
  ChangeCallback callback_;
};

}  // namespace glm_usage
