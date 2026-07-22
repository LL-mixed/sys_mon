#include "dashboard_common.hpp"

#include <algorithm>
#include <ctime>
#include <iomanip>
#include <sstream>

namespace codex_usage {

namespace dashboard_common {

Severity severity_for_remaining(int remaining_percent) {
  if (remaining_percent >= 50) return Severity::kOk;
  if (remaining_percent >= 25) return Severity::kWarn;
  return Severity::kCritical;
}

Severity severity_for_banked_reset(TimePoint expiry) {
  auto now = std::chrono::system_clock::now();
  if (expiry <= now) return Severity::kCritical;
  auto hours_left = std::chrono::duration_cast<std::chrono::hours>(expiry - now).count();
  if (hours_left <= 48) return Severity::kWarn;
  return Severity::kOk;
}

const char* severity_label(Severity severity) {
  switch (severity) {
    case Severity::kOk:
      return "OK";
    case Severity::kWarn:
      return "WARN";
    case Severity::kCritical:
      return "CRITICAL";
  }
  return "—";
}

std::string format_time_point(TimePoint tp) {
  std::time_t raw = std::chrono::system_clock::to_time_t(tp);
  std::tm tm_value{};
  ::localtime_r(&raw, &tm_value);
  char buffer[32];
  std::strftime(buffer, sizeof(buffer), "%Y-%m-%d %H:%M:%S", &tm_value);
  return std::string(buffer);
}

std::string format_short_date(TimePoint tp) {
  std::time_t raw = std::chrono::system_clock::to_time_t(tp);
  std::tm tm_value{};
  ::localtime_r(&raw, &tm_value);
  char buffer[24];
  std::strftime(buffer, sizeof(buffer), "%Y-%m-%d %H:%M", &tm_value);
  return std::string(buffer);
}

std::string format_in_duration(TimePoint future) {
  auto now = std::chrono::system_clock::now();
  if (future <= now) {
    return "now";
  }
  auto seconds_total = std::chrono::duration_cast<std::chrono::seconds>(future - now).count();
  long days = seconds_total / 86400;
  long hours = (seconds_total % 86400) / 3600;
  long minutes = (seconds_total % 3600) / 60;
  if (days > 0) {
    return hours > 0 ? std::to_string(days) + "d " + std::to_string(hours) + "h"
                     : std::to_string(days) + "d";
  }
  if (hours > 0) {
    return minutes > 0 ? std::to_string(hours) + "h " + std::to_string(minutes) + "m"
                       : std::to_string(hours) + "h";
  }
  return std::to_string(std::max<long>(1, minutes)) + "m";
}

std::string format_window_minutes(std::optional<int> minutes) {
  if (!minutes.has_value()) {
    return "unknown";
  }
  int value = *minutes;
  if (value >= 1440 && value % 1440 == 0) {
    return std::to_string(value / 1440) + "d rolling window";
  }
  if (value >= 60 && value % 60 == 0) {
    return std::to_string(value / 60) + "h rolling window";
  }
  return std::to_string(value) + "m rolling window";
}

std::optional<TimePoint> parse_iso8601(const std::string& text) {
  std::tm tm_value{};
  std::istringstream stream(text);
  stream >> std::get_time(&tm_value, "%Y-%m-%dT%H:%M:%S");
  if (stream.fail()) {
    return std::nullopt;
  }
  // std::get_time with %Y-%m-%dT%H:%M:%S interprets as local time; the
  // ChatGPT backend returns UTC. Treat the parsed tm as UTC by going through
  // timegm where available, otherwise mktime is close enough for dashboard
  // display.
  std::time_t raw = ::timegm(&tm_value);
  if (raw == static_cast<std::time_t>(-1)) {
    raw = ::mktime(&tm_value);
  }
  return std::chrono::system_clock::from_time_t(raw);
}

}  // namespace dashboard_common

}  // namespace codex_usage
