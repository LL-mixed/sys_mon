#pragma once

#include <chrono>
#include <ctime>
#include <optional>
#include <string>

namespace codex_usage {

namespace dashboard_common {

using TimePoint = std::chrono::system_clock::time_point;

// Three-band severity used by both TUI and GUI to colour remaining-percentage
// and banked-reset countdowns. Keeping the type shared lets both front-ends
// agree on thresholds (>= 50 % OK, >= 25 % WARN, else CRITICAL).
enum class Severity { kOk, kWarn, kCritical };

// Severity thresholds for the "remaining usage" percentage.
Severity severity_for_remaining(int remaining_percent);

// Severity for a banked reset credit's expiry time.
Severity severity_for_banked_reset(TimePoint expiry);

// Human-readable label for a severity band ("OK" / "WARN" / "CRITICAL").
const char* severity_label(Severity severity);

// 2026-07-21 22:05:03 — used for the "last refresh" timestamp.
std::string format_time_point(TimePoint tp);

// 2026-07-21 22:05 — used for reset dates and banked-reset expiry dates.
std::string format_short_date(TimePoint tp);

// "4d 22h", "3h 15m", "12m", "now" — compact countdown relative to now.
std::string format_in_duration(TimePoint future);

// "7d rolling window", "24h rolling window", "10080m rolling window".
std::string format_window_minutes(std::optional<int> minutes);

// Parses the ChatGPT backend's ISO-8601 UTC timestamps (e.g.
// "2026-07-27T08:00:00Z"). Returns nullopt on malformed input.
std::optional<TimePoint> parse_iso8601(const std::string& text);

}  // namespace dashboard_common

}  // namespace codex_usage
