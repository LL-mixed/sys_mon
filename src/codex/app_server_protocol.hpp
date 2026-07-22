#pragma once

#include <string>

namespace codex_usage {

namespace app_server_protocol {

constexpr long long kInitializeId = 0;
constexpr long long kRateLimitsId = 1;

// Each builder returns one complete JSON-RPC line (including trailing newline)
// exactly as expected by `codex app-server --stdio`.
std::string initialize_request();
std::string initialized_notification();
std::string rate_limits_request();

}  // namespace app_server_protocol

}  // namespace codex_usage
