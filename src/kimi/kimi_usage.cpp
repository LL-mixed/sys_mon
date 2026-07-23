#include "kimi_usage.hpp"

#include <curl/curl.h>
#include <nlohmann/json.hpp>

#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <regex>
#include <sstream>
#include <stdexcept>
#include <utility>
#include <vector>

namespace kimi_usage {

namespace {

constexpr const char* kDefaultBaseUrl = "https://api.kimi.com/coding/v1";
constexpr int kUsageCacheVersion = 1;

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

struct HttpResponse {
  long status = 0;
  std::string body;
};

struct CommandResult {
  int exit_code = -1;
  std::string output;
};

std::optional<std::string> readTextFile(const std::filesystem::path& path) {
  std::ifstream input(path, std::ios::binary);
  if (!input.is_open()) {
    return std::nullopt;
  }
  std::ostringstream buffer;
  buffer << input.rdbuf();
  return buffer.str();
}

std::optional<std::filesystem::path> defaultCredentialsPath() {
  std::filesystem::path kimi_home;
  if (const char* override = ::getenv("KIMI_CODE_HOME");
      override != nullptr && override[0] != '\0') {
    kimi_home = override;
  } else if (const char* home = ::getenv("HOME");
             home != nullptr && home[0] != '\0') {
    kimi_home = std::filesystem::path(home) / ".kimi-code";
  } else {
    return std::nullopt;
  }
  return kimi_home / "credentials" / "kimi-code.json";
}

std::optional<std::filesystem::path> resolveUsageCachePath(
    const std::optional<std::filesystem::path>& cache_path) {
  if (cache_path.has_value()) {
    return cache_path;
  }
  if (const char* xdg = ::getenv("XDG_CACHE_HOME");
      xdg != nullptr && xdg[0] != '\0') {
    return std::filesystem::path(xdg) / "sys_mon" / "kimi_usage.json";
  }
  if (const char* home = ::getenv("HOME");
      home != nullptr && home[0] != '\0') {
    return std::filesystem::path(home) / ".cache" / "sys_mon" /
           "kimi_usage.json";
  }
  return std::nullopt;
}

std::string usageUrl() {
  std::string base = kDefaultBaseUrl;
  if (const char* override = ::getenv("KIMI_CODE_BASE_URL");
      override != nullptr && override[0] != '\0') {
    base = override;
  }
  while (!base.empty() && base.back() == '/') {
    base.pop_back();
  }
  return base + "/usages";
}

size_t writeCallback(char* ptr, size_t size, size_t nmemb, void* userdata) {
  auto* body = static_cast<std::string*>(userdata);
  body->append(ptr, size * nmemb);
  return size * nmemb;
}

HttpResponse httpGet(const std::string& url, const std::string& token,
                     int timeout_seconds) {
  ensureCurlGlobalInit();
  CurlHandle curl;
  if (curl.value == nullptr) {
    throw std::runtime_error("failed to initialize Kimi HTTP client");
  }

  HeaderList headers;
  const std::string auth_header = "Authorization: Bearer " + token;
  headers.value = ::curl_slist_append(headers.value, auth_header.c_str());
  headers.value = ::curl_slist_append(headers.value, "Accept: application/json");

  HttpResponse response;
  ::curl_easy_setopt(curl.value, CURLOPT_URL, url.c_str());
  ::curl_easy_setopt(curl.value, CURLOPT_HTTPGET, 1L);
  ::curl_easy_setopt(curl.value, CURLOPT_HTTPHEADER, headers.value);
  ::curl_easy_setopt(curl.value, CURLOPT_WRITEFUNCTION, writeCallback);
  ::curl_easy_setopt(curl.value, CURLOPT_WRITEDATA, &response.body);
  ::curl_easy_setopt(curl.value, CURLOPT_USERAGENT, "sys-mon-kimi-usage/0.1");
  ::curl_easy_setopt(curl.value, CURLOPT_NOSIGNAL, 1L);
  ::curl_easy_setopt(curl.value, CURLOPT_TIMEOUT_MS,
                     static_cast<long>(timeout_seconds) * 1000L);
  ::curl_easy_setopt(curl.value, CURLOPT_CONNECTTIMEOUT_MS,
                     static_cast<long>(timeout_seconds) * 1000L);

  const CURLcode result = ::curl_easy_perform(curl.value);
  if (result != CURLE_OK) {
    throw std::runtime_error(std::string("Kimi usage request failed: ") +
                             ::curl_easy_strerror(result));
  }
  ::curl_easy_getinfo(curl.value, CURLINFO_RESPONSE_CODE, &response.status);
  return response;
}

std::optional<double> numberValue(const nlohmann::json& object,
                                  const char* field) {
  if (!object.is_object() || !object.contains(field)) {
    return std::nullopt;
  }
  const auto& value = object.at(field);
  double parsed = 0.0;
  if (value.is_number()) {
    parsed = value.get<double>();
  } else if (value.is_string()) {
    try {
      parsed = std::stod(value.get<std::string>());
    } catch (const std::exception&) {
      return std::nullopt;
    }
  } else {
    return std::nullopt;
  }
  return std::isfinite(parsed) ? std::optional<double>(parsed) : std::nullopt;
}

std::optional<long long> integerValue(const nlohmann::json& object,
                                      const char* field) {
  auto value = numberValue(object, field);
  if (!value.has_value()) {
    return std::nullopt;
  }
  return static_cast<long long>(*value);
}

std::optional<std::time_t> parseIso8601(const std::string& value) {
  if (value.size() < 19) {
    return std::nullopt;
  }
  std::tm tm_value{};
  std::istringstream input(value.substr(0, 19));
  input >> std::get_time(&tm_value, "%Y-%m-%dT%H:%M:%S");
  if (input.fail()) {
    return std::nullopt;
  }
  return ::timegm(&tm_value);
}

std::optional<std::time_t> resetTime(const nlohmann::json& row,
                                     std::time_t now) {
  for (const char* field : {"reset_at", "resetAt", "reset_time", "resetTime"}) {
    if (row.contains(field) && row.at(field).is_string()) {
      if (auto parsed = parseIso8601(row.at(field).get<std::string>())) {
        return parsed;
      }
    }
  }
  for (const char* field : {"reset_in", "resetIn", "ttl", "window"}) {
    auto seconds = integerValue(row, field);
    if (seconds.has_value() && *seconds > 0) {
      return now + static_cast<std::time_t>(*seconds);
    }
  }
  return std::nullopt;
}

std::optional<double> usedPercent(const nlohmann::json& row) {
  auto limit = numberValue(row, "limit");
  auto used = numberValue(row, "used");
  if (!used.has_value() && limit.has_value()) {
    if (auto remaining = numberValue(row, "remaining")) {
      used = *limit - *remaining;
    }
  }
  if (!limit.has_value() || *limit <= 0.0 || !used.has_value()) {
    return std::nullopt;
  }
  return std::clamp(*used / *limit * 100.0, 0.0, 100.0);
}

std::string lower(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  return value;
}

bool isFiveHourLimit(const nlohmann::json& item,
                     const nlohmann::json& detail) {
  for (const char* field : {"name", "title", "scope"}) {
    const nlohmann::json* value = nullptr;
    if (item.contains(field)) {
      value = &item.at(field);
    } else if (detail.contains(field)) {
      value = &detail.at(field);
    }
    if (value != nullptr && value->is_string() &&
        lower(value->get<std::string>()).find("5h") != std::string::npos) {
      return true;
    }
  }

  const nlohmann::json empty = nlohmann::json::object();
  const auto& window = item.contains("window") && item.at("window").is_object()
                           ? item.at("window")
                           : empty;
  auto duration = integerValue(window, "duration");
  if (!duration.has_value()) {
    duration = integerValue(item, "duration");
  }
  if (!duration.has_value()) {
    duration = integerValue(detail, "duration");
  }
  std::string unit;
  for (const auto* source : {&window, &item, &detail}) {
    if (source->contains("timeUnit") && source->at("timeUnit").is_string()) {
      unit = lower(source->at("timeUnit").get<std::string>());
      break;
    }
  }
  return duration.has_value() &&
         ((unit.find("hour") != std::string::npos && *duration == 5) ||
          (unit.find("minute") != std::string::npos && *duration == 300));
}

long long fixedPointToCents(long long value) {
  constexpr long long kFixedPointCents = 1000000;
  const double cents = static_cast<double>(value) / kFixedPointCents;
  if (cents > 0.0 && cents < 1.0) {
    return 1;
  }
  return static_cast<long long>(std::llround(cents));
}

std::optional<std::filesystem::path> findExecutable(
    const std::string& name,
    const std::vector<std::filesystem::path>& candidates) {
  if (const char* path = ::getenv("PATH")) {
    std::istringstream paths(path);
    std::string directory;
    while (std::getline(paths, directory, ':')) {
      const auto candidate = std::filesystem::path(directory) / name;
      if (::access(candidate.c_str(), X_OK) == 0) {
        return candidate;
      }
    }
  }
  for (const auto& candidate : candidates) {
    if (::access(candidate.c_str(), X_OK) == 0) {
      return candidate;
    }
  }
  return std::nullopt;
}

std::vector<char*> commandArgv(std::vector<std::string>& storage) {
  std::vector<char*> argv;
  argv.reserve(storage.size() + 1);
  for (auto& value : storage) {
    argv.push_back(value.data());
  }
  argv.push_back(nullptr);
  return argv;
}

CommandResult runCommand(const std::filesystem::path& executable,
                         const std::vector<std::string>& arguments) {
  int output_pipe[2];
  if (::pipe(output_pipe) != 0) {
    throw std::runtime_error("failed to create Kimi command pipe");
  }

  const pid_t pid = ::fork();
  if (pid < 0) {
    ::close(output_pipe[0]);
    ::close(output_pipe[1]);
    throw std::runtime_error("failed to start Kimi helper");
  }
  if (pid == 0) {
    ::dup2(output_pipe[1], STDOUT_FILENO);
    ::dup2(output_pipe[1], STDERR_FILENO);
    ::close(output_pipe[0]);
    ::close(output_pipe[1]);
    std::vector<std::string> storage{executable.string()};
    storage.insert(storage.end(), arguments.begin(), arguments.end());
    auto argv = commandArgv(storage);
    ::execv(executable.c_str(), argv.data());
    std::_Exit(127);
  }

  ::close(output_pipe[1]);
  CommandResult result;
  char buffer[4096];
  while (true) {
    const ssize_t count = ::read(output_pipe[0], buffer, sizeof(buffer));
    if (count > 0) {
      if (result.output.size() < 1024 * 1024) {
        result.output.append(buffer, static_cast<size_t>(count));
      }
      continue;
    }
    if (count < 0 && errno == EINTR) {
      continue;
    }
    break;
  }
  ::close(output_pipe[0]);

  int status = 0;
  while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {
  }
  if (WIFEXITED(status)) {
    result.exit_code = WEXITSTATUS(status);
  }
  return result;
}

std::string shellQuote(const std::string& value) {
  std::string quoted = "'";
  for (char c : value) {
    if (c == '\'') {
      quoted += "'\\''";
    } else {
      quoted += c;
    }
  }
  quoted += "'";
  return quoted;
}

std::time_t parseDuration(const std::string& value) {
  static const std::regex part(R"((\d+)\s*([dhms]))",
                               std::regex::icase);
  std::time_t seconds = 0;
  for (auto it = std::sregex_iterator(value.begin(), value.end(), part);
       it != std::sregex_iterator(); ++it) {
    const auto amount = static_cast<std::time_t>(std::stoll((*it)[1].str()));
    switch (static_cast<char>(std::tolower((*it)[2].str()[0]))) {
      case 'd': seconds += amount * 86400; break;
      case 'h': seconds += amount * 3600; break;
      case 'm': seconds += amount * 60; break;
      case 's': seconds += amount; break;
    }
  }
  return seconds;
}

std::optional<std::pair<std::string, double>> parseMoneyLine(
    const std::string& body, const std::string& label) {
  const std::regex line(label + R"(\s+([^\d\s]*)([\d,]+(?:\.\d+)?))",
                        std::regex::icase);
  std::smatch match;
  if (!std::regex_search(body, match, line)) {
    return std::nullopt;
  }
  std::string number = match[2].str();
  number.erase(std::remove(number.begin(), number.end(), ','), number.end());
  try {
    return std::make_pair(match[1].str(), std::stod(number));
  } catch (const std::exception&) {
    return std::nullopt;
  }
}

std::string captureKimiUsagePane() {
  std::vector<std::filesystem::path> kimi_candidates;
  if (const char* kimi_home = ::getenv("KIMI_CODE_HOME");
      kimi_home != nullptr && kimi_home[0] != '\0') {
    kimi_candidates.emplace_back(std::filesystem::path(kimi_home) / "bin" / "kimi");
  }
  if (const char* home = ::getenv("HOME"); home != nullptr && home[0] != '\0') {
    kimi_candidates.emplace_back(std::filesystem::path(home) / ".kimi-code" / "bin" /
                                 "kimi");
  }
  const auto kimi = findExecutable("kimi", kimi_candidates);
  const auto tmux = findExecutable(
      "tmux", {"/opt/homebrew/bin/tmux", "/usr/local/bin/tmux", "/usr/bin/tmux"});
  if (!kimi.has_value()) {
    throw std::runtime_error("Kimi CLI not found; install Kimi Code and run kimi login");
  }
  if (!tmux.has_value()) {
    throw std::runtime_error("tmux not found; install tmux for Kimi credential refresh");
  }

  static std::atomic<unsigned long> sequence{0};
  const std::string socket = "sys-mon-kimi-" + std::to_string(::getpid()) + "-" +
                             std::to_string(sequence.fetch_add(1));
  const auto tmuxCommand = [&](const std::vector<std::string>& args) {
    std::vector<std::string> full_args{"-L", socket};
    full_args.insert(full_args.end(), args.begin(), args.end());
    return runCommand(*tmux, full_args);
  };
  struct Cleanup {
    std::function<void()> run;
    ~Cleanup() {
      try {
        run();
      } catch (...) {
      }
    }
  } cleanup{[&] { (void)tmuxCommand({"kill-server"}); }};

  const auto created = tmuxCommand({"-f", "/dev/null", "new-session", "-d", "-s",
                                    "usage", "-x", "120", "-y", "40", "-c",
                                    std::filesystem::temp_directory_path().string(),
                                    "exec " + shellQuote(kimi->string())});
  if (created.exit_code != 0) {
    throw std::runtime_error("failed to start isolated Kimi usage session");
  }

  std::string pane;
  bool ready = false;
  for (int attempt = 0; attempt < 60; ++attempt) {
    const auto captured =
        tmuxCommand({"capture-pane", "-p", "-t", "usage:0.0", "-S", "-120"});
    if (captured.exit_code == 0) {
      pane = captured.output;
      if (pane.find("Send /help") != std::string::npos ||
          pane.find("context:") != std::string::npos) {
        ready = true;
        break;
      }
    }
    ::usleep(100000);
  }
  if (!ready) {
    throw std::runtime_error("Kimi did not become ready; run kimi login once");
  }

  if (tmuxCommand({"send-keys", "-t", "usage:0.0", "-l", "/usage"}).exit_code != 0 ||
      tmuxCommand({"send-keys", "-t", "usage:0.0", "Enter"}).exit_code != 0) {
    throw std::runtime_error("failed to request Kimi usage");
  }
  for (int attempt = 0; attempt < 100; ++attempt) {
    const auto captured =
        tmuxCommand({"capture-pane", "-p", "-t", "usage:0.0", "-S", "-160"});
    if (captured.exit_code == 0) {
      pane = captured.output;
      if (pane.find("Plan usage") != std::string::npos &&
          pane.find("5h limit") != std::string::npos) {
        return pane;
      }
    }
    ::usleep(100000);
  }
  throw std::runtime_error("Kimi usage timed out; run kimi login once");
}

UsageSnapshot refreshThroughKimi(int timeout_seconds) {
  const std::string pane = captureKimiUsagePane();
  if (auto credentials = load_credentials()) {
    const auto response = httpGet(usageUrl(), credentials->access_token, timeout_seconds);
    if (response.status >= 200 && response.status < 300) {
      return parse_usage_json(response.body);
    }
  }
  return parse_usage_pane(pane);
}

}  // namespace

std::optional<Credentials> parse_credentials_json(const std::string& body) {
  try {
    const auto root = nlohmann::json::parse(body);
    if (!root.is_object() || !root.contains("access_token") ||
        !root.at("access_token").is_string()) {
      return std::nullopt;
    }
    auto token = root.at("access_token").get<std::string>();
    if (token.empty()) {
      return std::nullopt;
    }
    Credentials credentials;
    credentials.access_token = std::move(token);
    if (auto expires = integerValue(root, "expires_at"); expires.has_value()) {
      credentials.expires_at = static_cast<std::time_t>(*expires);
    }
    return credentials;
  } catch (const nlohmann::json::exception&) {
    return std::nullopt;
  }
}

std::optional<Credentials> load_credentials(
    std::optional<std::filesystem::path> credentials_path) {
  if (!credentials_path.has_value()) {
    credentials_path = defaultCredentialsPath();
  }
  if (!credentials_path.has_value()) {
    return std::nullopt;
  }
  const auto body = readTextFile(*credentials_path);
  return body.has_value() ? parse_credentials_json(*body) : std::nullopt;
}

UsageSnapshot parse_usage_json(const std::string& body, std::time_t now) {
  nlohmann::json root;
  try {
    root = nlohmann::json::parse(body);
  } catch (const nlohmann::json::exception&) {
    throw std::runtime_error("Kimi usage response is not valid JSON");
  }
  if (!root.is_object()) {
    throw std::runtime_error("Kimi usage response is not an object");
  }

  UsageSnapshot snapshot;
  if (root.contains("usage") && root.at("usage").is_object()) {
    const auto& weekly = root.at("usage");
    snapshot.weekly_used_percent = usedPercent(weekly).value_or(0.0);
    snapshot.weekly_reset_at = resetTime(weekly, now);
  }

  if (root.contains("limits") && root.at("limits").is_array()) {
    for (const auto& item : root.at("limits")) {
      if (!item.is_object()) {
        continue;
      }
      const auto& detail = item.contains("detail") && item.at("detail").is_object()
                               ? item.at("detail")
                               : item;
      if (isFiveHourLimit(item, detail)) {
        snapshot.five_hour_used_percent = usedPercent(detail);
        snapshot.five_hour_reset_at = resetTime(detail, now);
        break;
      }
    }
  }

  if (root.contains("boosterWallet") && root.at("boosterWallet").is_object()) {
    const auto& wallet = root.at("boosterWallet");
    if (wallet.contains("balance") && wallet.at("balance").is_object()) {
      const auto& balance = wallet.at("balance");
      if (balance.value("type", "") == "BOOSTER") {
        if (auto amount_left = integerValue(balance, "amountLeft")) {
          snapshot.balance_cents = fixedPointToCents(*amount_left);
        }
      }
    }
    if (wallet.contains("monthlyUsed") && wallet.at("monthlyUsed").is_object()) {
      const auto& used = wallet.at("monthlyUsed");
      snapshot.extra_used_cents = integerValue(used, "priceInCents");
      if (used.contains("currency") && used.at("currency").is_string()) {
        snapshot.currency = used.at("currency").get<std::string>();
      }
    }
    if (wallet.value("monthlyChargeLimitEnabled", false) &&
        wallet.contains("monthlyChargeLimit") &&
        wallet.at("monthlyChargeLimit").is_object()) {
      const auto& limit = wallet.at("monthlyChargeLimit");
      snapshot.monthly_limit_cents = integerValue(limit, "priceInCents");
      if (snapshot.currency.empty() && limit.contains("currency") &&
          limit.at("currency").is_string()) {
        snapshot.currency = limit.at("currency").get<std::string>();
      }
    }
    if (snapshot.currency.empty() && snapshot.extra_used_cents.has_value()) {
      snapshot.currency = "USD";
    }
  }

  if (!snapshot.five_hour_used_percent.has_value() &&
      snapshot.weekly_used_percent == 0.0 && !snapshot.weekly_reset_at.has_value()) {
    throw std::runtime_error("Kimi usage response does not include plan limits");
  }
  return snapshot;
}

UsageSnapshot parse_usage_pane(const std::string& body, std::time_t now) {
  UsageSnapshot snapshot;
  const std::regex weekly(
      R"(Weekly\s+limit.*?([\d.]+)%\s+used\s+resets\s+in\s+([^\n│]+))",
      std::regex::icase);
  const std::regex five_hour(
      R"(5h\s+limit.*?([\d.]+)%\s+used\s+resets\s+in\s+([^\n│]+))",
      std::regex::icase);
  std::smatch match;
  if (std::regex_search(body, match, weekly)) {
    snapshot.weekly_used_percent = std::clamp(std::stod(match[1].str()), 0.0, 100.0);
    snapshot.weekly_reset_at = now + parseDuration(match[2].str());
  } else {
    throw std::runtime_error("Kimi /usage output does not include weekly limit");
  }
  if (std::regex_search(body, match, five_hour)) {
    snapshot.five_hour_used_percent =
        std::clamp(std::stod(match[1].str()), 0.0, 100.0);
    snapshot.five_hour_reset_at = now + parseDuration(match[2].str());
  }

  const auto used = parseMoneyLine(body, "Used this month");
  const auto limit = parseMoneyLine(body, "Monthly limit");
  const auto balance = parseMoneyLine(body, "Balance");
  if (used.has_value()) {
    snapshot.extra_used_cents = static_cast<long long>(std::llround(used->second * 100.0));
    snapshot.currency = used->first;
  }
  if (limit.has_value()) {
    snapshot.monthly_limit_cents =
        static_cast<long long>(std::llround(limit->second * 100.0));
    if (snapshot.currency.empty()) snapshot.currency = limit->first;
  }
  if (balance.has_value()) {
    snapshot.balance_cents =
        static_cast<long long>(std::llround(balance->second * 100.0));
    if (snapshot.currency.empty()) snapshot.currency = balance->first;
  }
  return snapshot;
}

UsageSnapshot Client::fetch(int timeout_seconds) const {
  const auto credentials = load_credentials();
  if (!credentials.has_value() ||
      (credentials->expires_at.has_value() &&
       *credentials->expires_at <= std::time(nullptr) + 30)) {
    return refreshThroughKimi(timeout_seconds);
  }

  const auto response = httpGet(usageUrl(), credentials->access_token, timeout_seconds);
  if (response.status == 401 || response.status == 403) {
    return refreshThroughKimi(timeout_seconds);
  }
  if (response.status < 200 || response.status >= 300) {
    throw std::runtime_error("Kimi usage request returned HTTP " +
                             std::to_string(response.status));
  }
  try {
    return parse_usage_json(response.body);
  } catch (const std::exception&) {
    return refreshThroughKimi(timeout_seconds);
  }
}

std::optional<UsageSnapshot> load_cached_usage(
    std::optional<std::filesystem::path> cache_path) {
  const auto resolved = resolveUsageCachePath(cache_path);
  if (!resolved.has_value()) {
    return std::nullopt;
  }

  std::ifstream input(*resolved, std::ios::binary);
  if (!input.is_open()) {
    return std::nullopt;
  }
  try {
    const auto root = nlohmann::json::parse(input);
    if (root.value("version", 0) != kUsageCacheVersion ||
        !root.contains("usage") || !root["usage"].is_object()) {
      return std::nullopt;
    }
    const auto& cached = root["usage"];
    UsageSnapshot usage;
    usage.weekly_used_percent = cached.at("weekly_used_percent").get<double>();
    if (!std::isfinite(usage.weekly_used_percent) ||
        usage.weekly_used_percent < 0.0 || usage.weekly_used_percent > 100.0) {
      return std::nullopt;
    }
    if (cached.contains("weekly_reset_at")) {
      usage.weekly_reset_at = cached.at("weekly_reset_at").get<std::time_t>();
    }
    if (cached.contains("five_hour_used_percent")) {
      usage.five_hour_used_percent =
          cached.at("five_hour_used_percent").get<double>();
    }
    if (cached.contains("five_hour_reset_at")) {
      usage.five_hour_reset_at =
          cached.at("five_hour_reset_at").get<std::time_t>();
    }
    if (cached.contains("extra_used_cents")) {
      usage.extra_used_cents = cached.at("extra_used_cents").get<long long>();
    }
    if (cached.contains("monthly_limit_cents")) {
      usage.monthly_limit_cents =
          cached.at("monthly_limit_cents").get<long long>();
    }
    if (cached.contains("balance_cents")) {
      usage.balance_cents = cached.at("balance_cents").get<long long>();
    }
    usage.currency = cached.value("currency", "");
    return usage;
  } catch (const std::exception&) {
    return std::nullopt;
  }
}

void save_cached_usage(const UsageSnapshot& usage,
                       std::optional<std::filesystem::path> cache_path) {
  const auto resolved = resolveUsageCachePath(cache_path);
  if (!resolved.has_value()) {
    return;
  }

  nlohmann::json cached = {
      {"weekly_used_percent", usage.weekly_used_percent},
      {"currency", usage.currency},
  };
  if (usage.weekly_reset_at.has_value()) {
    cached["weekly_reset_at"] = *usage.weekly_reset_at;
  }
  if (usage.five_hour_used_percent.has_value()) {
    cached["five_hour_used_percent"] = *usage.five_hour_used_percent;
  }
  if (usage.five_hour_reset_at.has_value()) {
    cached["five_hour_reset_at"] = *usage.five_hour_reset_at;
  }
  if (usage.extra_used_cents.has_value()) {
    cached["extra_used_cents"] = *usage.extra_used_cents;
  }
  if (usage.monthly_limit_cents.has_value()) {
    cached["monthly_limit_cents"] = *usage.monthly_limit_cents;
  }
  if (usage.balance_cents.has_value()) {
    cached["balance_cents"] = *usage.balance_cents;
  }

  std::error_code error;
  std::filesystem::create_directories(resolved->parent_path(), error);
  if (error) {
    throw std::runtime_error("failed to create Kimi usage cache directory");
  }
  const auto suffix =
      std::chrono::steady_clock::now().time_since_epoch().count();
  const auto temporary = resolved->string() + ".tmp." + std::to_string(suffix);
  try {
    std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
    if (!output.is_open()) {
      throw std::runtime_error("failed to write Kimi usage cache");
    }
    output << nlohmann::json{{"version", kUsageCacheVersion},
                             {"usage", std::move(cached)}}.dump()
           << '\n';
    if (!output.good()) {
      throw std::runtime_error("failed to write Kimi usage cache");
    }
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
    throw std::runtime_error("failed to protect Kimi usage cache");
  }
  std::filesystem::rename(temporary, *resolved, error);
  if (error) {
    std::filesystem::remove(temporary);
    throw std::runtime_error("failed to replace Kimi usage cache");
  }
}

StoreSnapshot mark_refresh_failed(StoreSnapshot current,
                                  std::string error) {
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
      Client client;
      next.usage = client.fetch();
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

}  // namespace kimi_usage
