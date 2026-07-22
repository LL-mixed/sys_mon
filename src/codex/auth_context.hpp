#pragma once

#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>

namespace codex_usage {

struct AuthContext {
  std::string access_token;
  std::optional<std::string> account_id;
};

class AuthContextError final : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

// Decodes the payload segment of a JWT using base64url without external padding.
// Returns std::nullopt when the input is malformed.
std::optional<std::string> decode_jwt_payload(const std::string& jwt);

// Extracts a nested claim such as "https://api.openai.com/auth" -> "chatgpt_account_id".
// Returns std::nullopt when the claim path cannot be resolved.
std::optional<std::string> jwt_string_claim(const std::string& jwt, const std::string& object_key,
                                            const std::string& field_key);

// Resolves the auth.json path. Honours $CODEX_HOME and falls back to $HOME/.codex.
std::filesystem::path default_auth_path();

// Loads Codex auth.json and derives (access_token, account_id).
// account_id precedence matches the codex-reset-expiry plugin:
//   id_token claim > access_token claim > tokens.account_id > tokens.accountId.
AuthContext load_auth_context(const std::filesystem::path& auth_path);

}  // namespace codex_usage
