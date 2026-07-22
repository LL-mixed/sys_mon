#pragma once

#include "usage_snapshot.hpp"

#include <nlohmann/json.hpp>

#include <optional>
#include <stdexcept>
#include <string>

namespace codex_usage {

class ResponseParseError final : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

struct Envelope {
  std::optional<long long> id;
  bool has_result = false;
  nlohmann::json result = nullptr;
  bool has_error = false;
  std::string error_message;
};

Envelope parse_envelope(const std::string& line);

// Builds a UsageSnapshot from the response of `account/rateLimits/read`.
// Throws ResponseParseError when the envelope carries an error or when the
// payload does not contain a usable rate-limit window.
UsageSnapshot build_usage_snapshot(const Envelope& envelope);

}  // namespace codex_usage
