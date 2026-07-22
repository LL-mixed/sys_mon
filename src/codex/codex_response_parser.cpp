#include "codex_response_parser.hpp"

#include <algorithm>
#include <optional>
#include <string>

namespace codex_usage {

namespace {

nlohmann::json::number_integer_t coerceInt(const nlohmann::json& parent, const char* field) {
  if (!parent.contains(field)) {
    throw ResponseParseError(std::string("field '") + field + "' is missing");
  }
  const auto& value = parent.at(field);
  if (!value.is_number_integer() && !value.is_number_unsigned()) {
    throw ResponseParseError(std::string("field '") + field + "' must be an integer");
  }
  return value.get<nlohmann::json::number_integer_t>();
}

std::optional<nlohmann::json::number_integer_t> optionalInt(const nlohmann::json& parent,
                                                            const char* field) {
  if (!parent.contains(field) || parent.at(field).is_null()) {
    return std::nullopt;
  }
  return coerceInt(parent, field);
}

std::optional<std::string> optionalString(const nlohmann::json& parent, const char* field) {
  if (!parent.contains(field) || parent.at(field).is_null()) {
    return std::nullopt;
  }
  const auto& value = parent.at(field);
  if (!value.is_string()) {
    throw ResponseParseError(std::string("field '") + field + "' must be a string");
  }
  return value.get<std::string>();
}

struct RateLimitWindow {
  int used_percent = 0;
  std::optional<int> window_duration_mins;
  std::optional<int> resets_at;
};

std::optional<RateLimitWindow> parseWindow(const nlohmann::json& parent, const char* field) {
  if (!parent.contains(field) || parent.at(field).is_null()) {
    return std::nullopt;
  }
  const auto& value = parent.at(field);
  if (!value.is_object()) {
    throw ResponseParseError(std::string("field '") + field + "' must be an object");
  }
  RateLimitWindow window;
  if (!value.contains("usedPercent")) {
    throw ResponseParseError("rate-limit window is missing 'usedPercent'");
  }
  window.used_percent = static_cast<int>(coerceInt(value, "usedPercent"));
  if (auto mins = optionalInt(value, "windowDurationMins")) {
    window.window_duration_mins = static_cast<int>(*mins);
  }
  if (auto resets = optionalInt(value, "resetsAt")) {
    window.resets_at = static_cast<int>(*resets);
  }
  return window;
}

}  // namespace

Envelope parse_envelope(const std::string& line) {
  Envelope envelope;
  nlohmann::json root;
  try {
    root = nlohmann::json::parse(line);
  } catch (const nlohmann::json::parse_error& error) {
    throw ResponseParseError(std::string("failed to parse JSON line: ") + error.what());
  }
  if (!root.is_object()) {
    throw ResponseParseError("envelope must be a JSON object");
  }
  if (root.contains("id") && !root.at("id").is_null()) {
    if (!root.at("id").is_number_integer() && !root.at("id").is_number_unsigned()) {
      throw ResponseParseError("envelope 'id' must be an integer");
    }
    envelope.id = root.at("id").get<long long>();
  }
  if (root.contains("result") && !root.at("result").is_null()) {
    envelope.has_result = true;
    envelope.result = root.at("result");
  }
  if (root.contains("error") && !root.at("error").is_null()) {
    envelope.has_error = true;
    const auto& error = root.at("error");
    if (!error.is_object() || !error.contains("message") || !error.at("message").is_string()) {
      envelope.error_message = "unknown server error";
    } else {
      envelope.error_message = error.at("message").get<std::string>();
    }
  }
  return envelope;
}

UsageSnapshot build_usage_snapshot(const Envelope& envelope) {
  if (envelope.has_error) {
    throw ResponseParseError("codex returned error: " + envelope.error_message);
  }
  if (!envelope.has_result || !envelope.result.is_object()) {
    throw ResponseParseError("rate-limit response is missing 'result' object");
  }

  const auto& result = envelope.result;
  std::optional<nlohmann::json> limits_json;
  if (result.contains("rateLimitsByLimitId") && result.at("rateLimitsByLimitId").is_object() &&
      result.at("rateLimitsByLimitId").contains("codex") &&
      !result.at("rateLimitsByLimitId").at("codex").is_null()) {
    limits_json = result.at("rateLimitsByLimitId").at("codex");
  } else if (result.contains("rateLimits") && !result.at("rateLimits").is_null()) {
    limits_json = result.at("rateLimits");
  }

  std::vector<RateLimitWindow> windows;
  std::optional<std::string> plan_type;
  if (limits_json.has_value()) {
    if (!limits_json->is_object()) {
      throw ResponseParseError("rate-limits payload must be an object");
    }
    if (auto primary = parseWindow(*limits_json, "primary")) {
      windows.push_back(*primary);
    }
    if (auto secondary = parseWindow(*limits_json, "secondary")) {
      windows.push_back(*secondary);
    }
    plan_type = optionalString(*limits_json, "planType");
  }

  if (windows.empty()) {
    throw ResponseParseError("response does not contain any rate-limit window");
  }

  auto best = std::max_element(
      windows.begin(), windows.end(),
      [](const RateLimitWindow& lhs, const RateLimitWindow& rhs) {
        int lhs_mins = lhs.window_duration_mins.value_or(0);
        int rhs_mins = rhs.window_duration_mins.value_or(0);
        return lhs_mins < rhs_mins;
      });

  UsageSnapshot snapshot;
  int remaining = 100 - best->used_percent;
  if (remaining < 0) {
    remaining = 0;
  } else if (remaining > 100) {
    remaining = 100;
  }
  snapshot.remaining_percent = remaining;
  if (best->resets_at.has_value()) {
    snapshot.reset_date = static_cast<std::time_t>(best->resets_at.value());
  }
  snapshot.window_minutes = best->window_duration_mins;
  snapshot.available_reset_count = 0;
  if (result.contains("rateLimitResetCredits") &&
      !result.at("rateLimitResetCredits").is_null()) {
    const auto& credits = result.at("rateLimitResetCredits");
    if (!credits.is_object() || !credits.contains("availableCount")) {
      throw ResponseParseError("'rateLimitResetCredits.availableCount' is missing");
    }
    int count = static_cast<int>(coerceInt(credits, "availableCount"));
    snapshot.available_reset_count = count < 0 ? 0 : count;
  }
  snapshot.plan_type = plan_type;
  return snapshot;
}

}  // namespace codex_usage
