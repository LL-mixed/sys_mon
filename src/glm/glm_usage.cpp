#include "glm_usage.hpp"

#include <curl/curl.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <utility>
#include <vector>

namespace glm_usage {

namespace {

constexpr const char* kZaiQuotaUrl =
    "https://api.z.ai/api/monitor/usage/quota/limit";
constexpr const char* kZaiModelUsageUrl =
    "https://api.z.ai/api/monitor/usage/model-usage";
constexpr const char* kZhipuQuotaUrl =
    "https://open.bigmodel.cn/api/monitor/usage/quota/limit";
constexpr const char* kZhipuModelUsageUrl =
    "https://open.bigmodel.cn/api/monitor/usage/model-usage";
constexpr int kUsageCacheVersion = 1;

constexpr const char* kProviderIds[] = {
    "zai-coding-plan", "zai", "z-ai", "z.ai", "zhipu", "zhipuai"};
constexpr const char* kTokenFields[] = {
    "apiKey", "api_key", "token", "key", "accessToken", "auth_token"};

class CurlGlobalInit {
 public:
  CurlGlobalInit() { ::curl_global_init(CURL_GLOBAL_DEFAULT); }
  ~CurlGlobalInit() { ::curl_global_cleanup(); }
};

void ensureCurlGlobalInit() {
  static CurlGlobalInit instance;
  (void)instance;
}

struct CurlHandle {
  CURL* value = ::curl_easy_init();
  ~CurlHandle() {
    if (value != nullptr) {
      ::curl_easy_cleanup(value);
    }
  }
};

struct HeaderList {
  curl_slist* value = nullptr;
  ~HeaderList() { ::curl_slist_free_all(value); }
};

struct Endpoints {
  const char* quota;
  const char* model_usage;
};

Endpoints endpointsFor(Platform platform) {
  if (platform == Platform::kZhipu) {
    return {kZhipuQuotaUrl, kZhipuModelUsageUrl};
  }
  return {kZaiQuotaUrl, kZaiModelUsageUrl};
}

Platform platformForProvider(const std::string& provider_id) {
  if (provider_id.find("zhipu") != std::string::npos ||
      provider_id.find("bigmodel") != std::string::npos) {
    return Platform::kZhipu;
  }
  return Platform::kZai;
}

std::optional<std::string> tokenFromEntry(const nlohmann::json& entry) {
  if (entry.is_string()) {
    auto token = entry.get<std::string>();
    return token.empty() ? std::nullopt : std::optional<std::string>(std::move(token));
  }
  if (!entry.is_object()) {
    return std::nullopt;
  }
  for (const char* field : kTokenFields) {
    if (entry.contains(field) && entry.at(field).is_string()) {
      auto token = entry.at(field).get<std::string>();
      if (!token.empty()) {
        return token;
      }
    }
  }
  if (entry.contains("options") && entry.at("options").is_object()) {
    return tokenFromEntry(entry.at("options"));
  }
  return std::nullopt;
}

std::optional<std::string> readTextFile(const std::filesystem::path& path) {
  std::ifstream input(path, std::ios::binary);
  if (!input.is_open()) {
    return std::nullopt;
  }
  std::ostringstream buffer;
  buffer << input.rdbuf();
  return buffer.str();
}

std::optional<std::filesystem::path> defaultAuthPath() {
  const char* home = ::getenv("HOME");
  if (home == nullptr || home[0] == '\0') {
    return std::nullopt;
  }
  return std::filesystem::path(home) / ".local" / "share" / "opencode" /
         "auth.json";
}

std::optional<std::filesystem::path> resolveUsageCachePath(
    const std::optional<std::filesystem::path>& cache_path) {
  if (cache_path.has_value()) return cache_path;
  if (const char* xdg = ::getenv("XDG_CACHE_HOME");
      xdg != nullptr && xdg[0] != '\0') {
    return std::filesystem::path(xdg) / "sys_mon" / "glm_usage.json";
  }
  if (const char* home = ::getenv("HOME");
      home != nullptr && home[0] != '\0') {
    return std::filesystem::path(home) / ".cache" / "sys_mon" /
           "glm_usage.json";
  }
  return std::nullopt;
}

std::vector<std::filesystem::path> defaultConfigPaths() {
  std::filesystem::path config_dir;
  if (const char* xdg_config_home = ::getenv("XDG_CONFIG_HOME");
      xdg_config_home != nullptr && xdg_config_home[0] != '\0') {
    config_dir = std::filesystem::path(xdg_config_home) / "opencode";
  } else if (const char* home = ::getenv("HOME");
             home != nullptr && home[0] != '\0') {
    config_dir = std::filesystem::path(home) / ".config" / "opencode";
  } else {
    return {};
  }
  return {config_dir / "opencode.json", config_dir / "opencode.jsonc"};
}

std::optional<Credentials> credentialsFromEnvironment() {
  if (const char* token = ::getenv("ZAI_API_KEY")) {
    if (token[0] != '\0') {
      return Credentials{token, Platform::kZai};
    }
  }
  for (const char* name : {"ZHIPU_API_KEY", "ZHIPUAI_API_KEY"}) {
    if (const char* token = ::getenv(name)) {
      if (token[0] != '\0') {
        return Credentials{token, Platform::kZhipu};
      }
    }
  }
  return std::nullopt;
}

size_t writeCallback(char* ptr, size_t size, size_t nmemb, void* userdata) {
  auto* body = static_cast<std::string*>(userdata);
  body->append(ptr, size * nmemb);
  return size * nmemb;
}

std::string httpGet(const std::string& url, const std::string& token,
                    int timeout_seconds) {
  ensureCurlGlobalInit();
  CurlHandle curl;
  if (curl.value == nullptr) {
    throw std::runtime_error("failed to initialize GLM HTTP client");
  }

  HeaderList headers;
  const std::string auth_header = "Authorization: " + token;
  headers.value = ::curl_slist_append(headers.value, auth_header.c_str());
  headers.value = ::curl_slist_append(headers.value, "Accept-Language: en-US,en");
  headers.value = ::curl_slist_append(headers.value, "Content-Type: application/json");

  std::string body;
  ::curl_easy_setopt(curl.value, CURLOPT_URL, url.c_str());
  ::curl_easy_setopt(curl.value, CURLOPT_HTTPGET, 1L);
  ::curl_easy_setopt(curl.value, CURLOPT_HTTPHEADER, headers.value);
  ::curl_easy_setopt(curl.value, CURLOPT_WRITEFUNCTION, writeCallback);
  ::curl_easy_setopt(curl.value, CURLOPT_WRITEDATA, &body);
  ::curl_easy_setopt(curl.value, CURLOPT_USERAGENT, "sys-mon-glm-usage/0.1");
  ::curl_easy_setopt(curl.value, CURLOPT_NOSIGNAL, 1L);
  ::curl_easy_setopt(curl.value, CURLOPT_TIMEOUT_MS,
                     static_cast<long>(timeout_seconds) * 1000L);
  ::curl_easy_setopt(curl.value, CURLOPT_CONNECTTIMEOUT_MS,
                     static_cast<long>(timeout_seconds) * 1000L);

  const CURLcode result = ::curl_easy_perform(curl.value);
  if (result != CURLE_OK) {
    throw std::runtime_error(std::string("GLM usage request failed: ") +
                             ::curl_easy_strerror(result));
  }

  long status = 0;
  ::curl_easy_getinfo(curl.value, CURLINFO_RESPONSE_CODE, &status);
  if (status < 200 || status >= 300) {
    throw std::runtime_error("GLM usage request returned HTTP " +
                             std::to_string(status));
  }
  return body;
}

std::string urlEncode(const std::string& value) {
  ensureCurlGlobalInit();
  CurlHandle curl;
  if (curl.value == nullptr) {
    throw std::runtime_error("failed to initialize GLM URL encoder");
  }
  char* encoded = ::curl_easy_escape(curl.value, value.c_str(),
                                     static_cast<int>(value.size()));
  if (encoded == nullptr) {
    throw std::runtime_error("failed to encode GLM usage time window");
  }
  std::string result(encoded);
  ::curl_free(encoded);
  return result;
}

std::string formatLocalTime(std::time_t value) {
  std::tm tm_value{};
  ::localtime_r(&value, &tm_value);
  char buffer[20];
  std::strftime(buffer, sizeof(buffer), "%Y-%m-%d %H:%M:%S", &tm_value);
  return buffer;
}

std::string modelUsageQuery() {
  const std::time_t now = std::time(nullptr);
  std::tm start_tm{};
  std::tm end_tm{};
  ::localtime_r(&now, &start_tm);
  end_tm = start_tm;

  start_tm.tm_mday -= 1;
  start_tm.tm_min = 0;
  start_tm.tm_sec = 0;
  end_tm.tm_min = 59;
  end_tm.tm_sec = 59;

  const std::time_t start = std::mktime(&start_tm);
  const std::time_t end = std::mktime(&end_tm);
  return "startTime=" + urlEncode(formatLocalTime(start)) +
         "&endTime=" + urlEncode(formatLocalTime(end));
}

const nlohmann::json& responseData(const nlohmann::json& root) {
  if (root.is_object() && root.contains("data") && root.at("data").is_object()) {
    return root.at("data");
  }
  return root;
}

std::optional<double> finiteNumber(const nlohmann::json& object,
                                   const char* field) {
  if (!object.contains(field) || !object.at(field).is_number()) {
    return std::nullopt;
  }
  const double value = object.at(field).get<double>();
  return std::isfinite(value) ? std::optional<double>(value) : std::nullopt;
}

std::optional<std::uint64_t> unsignedNumber(const nlohmann::json& object,
                                            const char* field) {
  auto value = finiteNumber(object, field);
  if (!value.has_value() || *value < 0.0) {
    return std::nullopt;
  }
  return static_cast<std::uint64_t>(*value);
}

bool isTokenLimit(const nlohmann::json& limit) {
  return limit.is_object() && limit.value("type", "") == "TOKENS_LIMIT";
}

bool matchesWindow(const nlohmann::json& limit, int unit, int number) {
  auto actual_unit = finiteNumber(limit, "unit");
  auto actual_number = finiteNumber(limit, "number");
  return actual_unit.has_value() && actual_number.has_value() &&
         *actual_unit == unit && *actual_number == number;
}

std::optional<std::time_t> resetTime(const nlohmann::json& limit) {
  auto milliseconds = finiteNumber(limit, "nextResetTime");
  if (!milliseconds.has_value() || *milliseconds <= 0.0) {
    return std::nullopt;
  }
  return static_cast<std::time_t>(*milliseconds / 1000.0);
}

}  // namespace

std::optional<Credentials> parse_credentials_json(const std::string& body) {
  nlohmann::json root;
  try {
    root = nlohmann::json::parse(body, nullptr, true, true);
  } catch (const nlohmann::json::exception&) {
    return std::nullopt;
  }
  if (!root.is_object()) {
    return std::nullopt;
  }

  const auto credentials_from = [](const nlohmann::json& providers)
      -> std::optional<Credentials> {
    if (!providers.is_object()) {
      return std::nullopt;
    }
    for (const char* provider_id : kProviderIds) {
      if (!providers.contains(provider_id)) {
        continue;
      }
      auto token = tokenFromEntry(providers.at(provider_id));
      if (token.has_value()) {
        return Credentials{std::move(*token), platformForProvider(provider_id)};
      }
    }
    return std::nullopt;
  };

  if (root.contains("provider")) {
    if (auto credentials = credentials_from(root.at("provider"))) {
      return credentials;
    }
  }
  return credentials_from(root);
}

std::optional<Credentials> load_credentials(
    std::optional<std::filesystem::path> auth_path) {
  if (auth_path.has_value()) {
    if (auto body = readTextFile(*auth_path)) {
      if (auto credentials = parse_credentials_json(*body)) {
        return credentials;
      }
    }
  } else {
    for (const auto& config_path : defaultConfigPaths()) {
      if (auto body = readTextFile(config_path)) {
        if (auto credentials = parse_credentials_json(*body)) {
          return credentials;
        }
      }
    }
    if (auto default_auth_path = defaultAuthPath()) {
      if (auto body = readTextFile(*default_auth_path)) {
        if (auto credentials = parse_credentials_json(*body)) {
          return credentials;
        }
      }
    }
  }
  return credentialsFromEnvironment();
}

UsageSnapshot parse_usage_responses(
    const std::string& quota_body,
    const std::optional<std::string>& model_usage_body,
    Platform platform) {
  nlohmann::json quota_root;
  try {
    quota_root = nlohmann::json::parse(quota_body);
  } catch (const nlohmann::json::exception&) {
    throw std::runtime_error("GLM quota response is not valid JSON");
  }
  const auto& quota = responseData(quota_root);
  if (!quota.is_object() || !quota.contains("limits") ||
      !quota.at("limits").is_array()) {
    throw std::runtime_error("GLM quota response does not include limits");
  }

  const nlohmann::json* five_hour = nullptr;
  const nlohmann::json* fallback_token = nullptr;
  const nlohmann::json* weekly = nullptr;
  for (const auto& limit : quota.at("limits")) {
    if (!isTokenLimit(limit)) {
      continue;
    }
    if (fallback_token == nullptr) {
      fallback_token = &limit;
    }
    if (matchesWindow(limit, 3, 5)) {
      five_hour = &limit;
    } else if (matchesWindow(limit, 6, 1)) {
      weekly = &limit;
    }
  }
  if (five_hour == nullptr) {
    five_hour = fallback_token;
  }
  if (five_hour == nullptr) {
    throw std::runtime_error("GLM quota response does not include token usage");
  }

  UsageSnapshot snapshot;
  snapshot.five_hour_used_percent = std::clamp(
      finiteNumber(*five_hour, "percentage").value_or(0.0), 0.0, 100.0);
  snapshot.reset_at = resetTime(*five_hour);
  if (weekly != nullptr) {
    snapshot.weekly_used_percent = std::clamp(
        finiteNumber(*weekly, "percentage").value_or(0.0), 0.0, 100.0);
  }
  if (quota.contains("level") && quota.at("level").is_string()) {
    snapshot.plan_level = quota.at("level").get<std::string>();
  }
  snapshot.platform = platform == Platform::kZhipu ? "ZHIPU" : "Z.AI";

  if (model_usage_body.has_value()) {
    try {
      const auto model_root = nlohmann::json::parse(*model_usage_body);
      const auto& model = responseData(model_root);
      if (model.is_object() && model.contains("totalUsage") &&
          model.at("totalUsage").is_object()) {
        const auto& total = model.at("totalUsage");
        snapshot.accumulated_tokens = unsignedNumber(total, "totalTokensUsage");
        snapshot.accumulated_calls = unsignedNumber(total, "totalModelCallCount");
      }
    } catch (const nlohmann::json::exception&) {
      // Quota data remains useful when the optional model-usage response is bad.
    }
  }
  return snapshot;
}

UsageSnapshot Client::fetch(const Credentials& credentials,
                            int timeout_seconds) const {
  const auto endpoints = endpointsFor(credentials.platform);
  const std::string quota_body =
      httpGet(endpoints.quota, credentials.token, timeout_seconds);

  std::optional<std::string> model_body;
  try {
    model_body = httpGet(std::string(endpoints.model_usage) + "?" + modelUsageQuery(),
                         credentials.token, timeout_seconds);
  } catch (const std::exception&) {
    // The 5H quota is the primary signal; cumulative usage degrades independently.
  }
  return parse_usage_responses(quota_body, model_body, credentials.platform);
}

std::optional<UsageSnapshot> load_cached_usage(
    std::optional<std::filesystem::path> cache_path) {
  const auto resolved = resolveUsageCachePath(cache_path);
  if (!resolved.has_value()) return std::nullopt;
  std::ifstream input(*resolved, std::ios::binary);
  if (!input.is_open()) return std::nullopt;
  try {
    const auto root = nlohmann::json::parse(input);
    if (root.value("version", 0) != kUsageCacheVersion ||
        !root.contains("usage") || !root.at("usage").is_object()) {
      return std::nullopt;
    }
    const auto& cached = root.at("usage");
    UsageSnapshot usage;
    usage.five_hour_used_percent =
        cached.at("five_hour_used_percent").get<double>();
    if (!std::isfinite(usage.five_hour_used_percent) ||
        usage.five_hour_used_percent < 0.0 ||
        usage.five_hour_used_percent > 100.0) {
      return std::nullopt;
    }
    if (cached.contains("reset_at")) {
      usage.reset_at = cached.at("reset_at").get<std::time_t>();
    }
    if (cached.contains("weekly_used_percent")) {
      usage.weekly_used_percent =
          cached.at("weekly_used_percent").get<double>();
      if (!std::isfinite(*usage.weekly_used_percent) ||
          *usage.weekly_used_percent < 0.0 ||
          *usage.weekly_used_percent > 100.0) {
        return std::nullopt;
      }
    }
    if (cached.contains("accumulated_tokens")) {
      usage.accumulated_tokens =
          cached.at("accumulated_tokens").get<std::uint64_t>();
    }
    if (cached.contains("accumulated_calls")) {
      usage.accumulated_calls =
          cached.at("accumulated_calls").get<std::uint64_t>();
    }
    usage.plan_level = cached.value("plan_level", "");
    usage.platform = cached.value("platform", "");
    return usage;
  } catch (const std::exception&) {
    return std::nullopt;
  }
}

void save_cached_usage(const UsageSnapshot& usage,
                       std::optional<std::filesystem::path> cache_path) {
  const auto resolved = resolveUsageCachePath(cache_path);
  if (!resolved.has_value()) return;
  nlohmann::json cached = {
      {"five_hour_used_percent", usage.five_hour_used_percent},
      {"plan_level", usage.plan_level},
      {"platform", usage.platform},
  };
  if (usage.reset_at.has_value()) cached["reset_at"] = *usage.reset_at;
  if (usage.weekly_used_percent.has_value()) {
    cached["weekly_used_percent"] = *usage.weekly_used_percent;
  }
  if (usage.accumulated_tokens.has_value()) {
    cached["accumulated_tokens"] = *usage.accumulated_tokens;
  }
  if (usage.accumulated_calls.has_value()) {
    cached["accumulated_calls"] = *usage.accumulated_calls;
  }

  std::error_code error;
  std::filesystem::create_directories(resolved->parent_path(), error);
  if (error) throw std::runtime_error("failed to create GLM usage cache directory");
  const auto suffix =
      std::chrono::steady_clock::now().time_since_epoch().count();
  const auto temporary = resolved->string() + ".tmp." + std::to_string(suffix);
  try {
    std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
    if (!output.is_open()) throw std::runtime_error("failed to write GLM usage cache");
    output << nlohmann::json{{"version", kUsageCacheVersion},
                             {"usage", std::move(cached)}}.dump()
           << '\n';
    if (!output.good()) throw std::runtime_error("failed to write GLM usage cache");
  } catch (const std::exception&) {
    std::filesystem::remove(temporary);
    throw;
  }
  std::filesystem::permissions(
      temporary,
      std::filesystem::perms::owner_read |
          std::filesystem::perms::owner_write,
      std::filesystem::perm_options::replace, error);
  if (error) {
    std::filesystem::remove(temporary);
    throw std::runtime_error("failed to protect GLM usage cache");
  }
  std::filesystem::rename(temporary, *resolved, error);
  if (error) {
    std::filesystem::remove(temporary);
    throw std::runtime_error("failed to replace GLM usage cache");
  }
}

StoreSnapshot mark_refresh_failed(StoreSnapshot current, std::string error) {
  current.state = FetchState::kFailed;
  current.last_error = std::move(error);
  return current;
}

Monitor::Monitor(std::chrono::milliseconds interval,
                 std::optional<std::filesystem::path> cache_path)
    : interval_(interval), cache_path_(std::move(cache_path)) {
  state_.usage = load_cached_usage(cache_path_);
}

Monitor::~Monitor() { stop(); }

void Monitor::start() {
  std::lock_guard<std::mutex> lock(mutex_);
  if (thread_.joinable()) {
    return;
  }
  stopped_ = false;
  thread_ = std::thread([this] { run(); });
}

void Monitor::stop() {
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (stopped_ && !thread_.joinable()) {
      return;
    }
    stopped_ = true;
    cv_.notify_all();
  }
  if (thread_.joinable()) {
    thread_.join();
  }
}

void Monitor::set_change_callback(ChangeCallback callback) {
  std::lock_guard<std::mutex> lock(mutex_);
  callback_ = std::move(callback);
}

StoreSnapshot Monitor::snapshot() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return state_;
}

void Monitor::publish(StoreSnapshot state) {
  ChangeCallback callback;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    state_ = std::move(state);
    callback = callback_;
  }
  if (callback) {
    callback();
  }
}

void Monitor::run() {
  while (true) {
    StoreSnapshot refreshing = snapshot();
    refreshing.state = FetchState::kRefreshing;
    refreshing.last_error.clear();
    publish(std::move(refreshing));

    StoreSnapshot next = snapshot();
    try {
      auto credentials = load_credentials();
      if (!credentials.has_value()) {
        throw std::runtime_error(
            "GLM credentials not found in OpenCode config or auth; configure "
            "zai-coding-plan or set ZAI_API_KEY");
      }
      Client client;
      next.usage = client.fetch(*credentials);
      next.state = FetchState::kSuccess;
      try {
        save_cached_usage(*next.usage, cache_path_);
      } catch (const std::exception&) {
        // Cache persistence is best-effort and must not hide live usage.
      }
    } catch (const std::exception& error) {
      next = mark_refresh_failed(std::move(next), error.what());
    }
    publish(std::move(next));

    std::unique_lock<std::mutex> lock(mutex_);
    if (cv_.wait_for(lock, interval_, [this] { return stopped_; })) {
      return;
    }
  }
}

}  // namespace glm_usage
