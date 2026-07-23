#include "snapshot_store.hpp"

#include <nlohmann/json.hpp>

#include <chrono>
#include <cstdlib>
#include <fstream>
#include <stdexcept>
#include <utility>

namespace codex_usage {

namespace {

constexpr int kUsageCacheVersion = 1;

std::optional<std::filesystem::path> resolveUsageCachePath(
    const std::optional<std::filesystem::path>& cache_path) {
  if (cache_path.has_value()) return cache_path;
  if (const char* xdg = ::getenv("XDG_CACHE_HOME");
      xdg != nullptr && xdg[0] != '\0') {
    return std::filesystem::path(xdg) / "sys_mon" / "codex_usage.json";
  }
  if (const char* home = ::getenv("HOME");
      home != nullptr && home[0] != '\0') {
    return std::filesystem::path(home) / ".cache" / "sys_mon" /
           "codex_usage.json";
  }
  return std::nullopt;
}

void readOptionalString(const nlohmann::json& source, const char* key,
                        std::optional<std::string>& destination) {
  if (source.contains(key) && source.at(key).is_string()) {
    destination = source.at(key).get<std::string>();
  }
}

}  // namespace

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
    usage.remaining_percent = cached.at("remaining_percent").get<int>();
    if (usage.remaining_percent < 0 || usage.remaining_percent > 100) {
      return std::nullopt;
    }
    if (cached.contains("reset_date")) {
      usage.reset_date = cached.at("reset_date").get<std::time_t>();
    }
    if (cached.contains("window_minutes")) {
      usage.window_minutes = cached.at("window_minutes").get<int>();
    }
    usage.available_reset_count = cached.value("available_reset_count", 0);
    readOptionalString(cached, "plan_type", usage.plan_type);
    if (cached.contains("reset_credits") &&
        cached.at("reset_credits").is_object()) {
      const auto& source = cached.at("reset_credits");
      ResetCreditsSnapshot credits;
      credits.available_count = source.value("available_count", 0);
      if (source.contains("credits") && source.at("credits").is_array()) {
        for (const auto& item : source.at("credits")) {
          if (!item.is_object()) continue;
          ResetCredit credit;
          credit.status = item.value("status", "");
          credit.is_available = item.value("is_available", false);
          readOptionalString(item, "reset_type", credit.reset_type);
          readOptionalString(item, "title", credit.title);
          readOptionalString(item, "granted_at", credit.granted_at);
          readOptionalString(item, "expires_at", credit.expires_at);
          credits.credits.push_back(std::move(credit));
        }
      }
      usage.reset_credits = std::move(credits);
    }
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
      {"remaining_percent", usage.remaining_percent},
      {"available_reset_count", usage.available_reset_count},
  };
  if (usage.reset_date.has_value()) cached["reset_date"] = *usage.reset_date;
  if (usage.window_minutes.has_value()) {
    cached["window_minutes"] = *usage.window_minutes;
  }
  if (usage.plan_type.has_value()) cached["plan_type"] = *usage.plan_type;
  if (usage.reset_credits.has_value()) {
    nlohmann::json credits = nlohmann::json::array();
    for (const auto& credit : usage.reset_credits->credits) {
      nlohmann::json item = {
          {"status", credit.status},
          {"is_available", credit.is_available},
      };
      if (credit.reset_type.has_value()) item["reset_type"] = *credit.reset_type;
      if (credit.title.has_value()) item["title"] = *credit.title;
      if (credit.granted_at.has_value()) item["granted_at"] = *credit.granted_at;
      if (credit.expires_at.has_value()) item["expires_at"] = *credit.expires_at;
      credits.push_back(std::move(item));
    }
    cached["reset_credits"] = {
        {"available_count", usage.reset_credits->available_count},
        {"credits", std::move(credits)},
    };
  }

  std::error_code error;
  std::filesystem::create_directories(resolved->parent_path(), error);
  if (error) {
    throw std::runtime_error("failed to create Codex usage cache directory");
  }
  const auto suffix =
      std::chrono::steady_clock::now().time_since_epoch().count();
  const auto temporary = resolved->string() + ".tmp." + std::to_string(suffix);
  try {
    std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
    if (!output.is_open()) {
      throw std::runtime_error("failed to write Codex usage cache");
    }
    output << nlohmann::json{{"version", kUsageCacheVersion},
                             {"usage", std::move(cached)}}.dump()
           << '\n';
    if (!output.good()) {
      throw std::runtime_error("failed to write Codex usage cache");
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
    throw std::runtime_error("failed to protect Codex usage cache");
  }
  std::filesystem::rename(temporary, *resolved, error);
  if (error) {
    std::filesystem::remove(temporary);
    throw std::runtime_error("failed to replace Codex usage cache");
  }
}

SnapshotStore::SnapshotStore(
    std::optional<std::filesystem::path> cache_path)
    : cache_path_(std::move(cache_path)) {
  state_.last_snapshot = load_cached_usage(cache_path_);
}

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
  std::optional<UsageSnapshot> snapshot_to_cache;
  {
    const std::lock_guard<std::mutex> lock(mutex_);
    state_.fetched_at = result.fetched_at;
    state_.next_refresh_at = next_refresh;
    state_.last_warnings = std::move(result.warnings);
    if (result.snapshot.has_value()) {
      state_.state = FetchState::kSuccess;
      state_.last_snapshot = std::move(*result.snapshot);
      snapshot_to_cache = state_.last_snapshot;
      state_.last_error = std::move(result.error);
      state_.last_success_at = result.fetched_at;
    } else {
      state_.state = FetchState::kFailed;
      state_.last_error = std::move(result.error);
    }
  }
  if (snapshot_to_cache.has_value()) {
    try {
      save_cached_usage(*snapshot_to_cache, cache_path_);
    } catch (const std::exception&) {
      // Cache persistence is best-effort and must not hide live usage.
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
