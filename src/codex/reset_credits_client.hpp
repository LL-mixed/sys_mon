#pragma once

#include "auth_context.hpp"
#include "proxy_resolver.hpp"
#include "usage_snapshot.hpp"

#include <stdexcept>
#include <string>

namespace codex_usage {

class ResetCreditsClientError final : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

class ResetCreditsClientTimeoutError final : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

// Parses the JSON body returned by the ChatGPT reset-credit endpoint.
// Exposed for testing; production callers should use ResetCreditsClient::fetch.
ResetCreditsSnapshot parse_reset_credits_response(const std::string& body);

// Calls `https://chatgpt.com/backend-api/wham/rate-limit-reset-credits` with
// the local Codex auth bearer token, reusing the resolved ProxySettings so the
// request reaches OpenAI from behind a corporate or local proxy.
class ResetCreditsClient {
 public:
  ResetCreditsSnapshot fetch(const AuthContext& auth, const ProxySettings& proxy,
                             int timeout_seconds) const;
};

}  // namespace codex_usage
