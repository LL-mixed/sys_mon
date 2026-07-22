#pragma once

#include <ctime>
#include <optional>
#include <string>
#include <vector>

namespace codex_usage {

struct ResetCredit {
  std::string status;
  std::optional<std::string> reset_type;
  std::optional<std::string> title;
  std::optional<std::string> granted_at;
  std::optional<std::string> expires_at;
  bool is_available = false;
};

struct ResetCreditsSnapshot {
  int available_count = 0;
  std::vector<ResetCredit> credits;
};

struct UsageSnapshot {
  int remaining_percent = 0;
  std::optional<std::time_t> reset_date;
  std::optional<int> window_minutes;
  int available_reset_count = 0;
  std::optional<std::string> plan_type;
  std::optional<ResetCreditsSnapshot> reset_credits;
};

}  // namespace codex_usage
