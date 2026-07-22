#include "auth_context.hpp"

#include <nlohmann/json.hpp>

#include <cstdlib>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>

namespace codex_usage {

namespace {

constexpr const char* kOpenAiAuthClaim = "https://api.openai.com/auth";
constexpr const char* kChatGptAccountIdClaim = "chatgpt_account_id";

std::optional<std::string> readTextFile(const std::filesystem::path& path) {
  std::ifstream input(path, std::ios::binary);
  if (!input.is_open()) {
    return std::nullopt;
  }
  std::ostringstream buffer;
  buffer << input.rdbuf();
  return buffer.str();
}

}  // namespace

std::optional<std::string> decode_jwt_payload(const std::string& jwt) {
  auto first_dot = jwt.find('.');
  if (first_dot == std::string::npos) {
    return std::nullopt;
  }
  auto second_dot = jwt.find('.', first_dot + 1);
  if (second_dot == std::string::npos) {
    return std::nullopt;
  }
  std::string segment = jwt.substr(first_dot + 1, second_dot - first_dot - 1);
  if (segment.empty()) {
    return std::nullopt;
  }

  // Convert base64url -> base64.
  for (auto& c : segment) {
    if (c == '-') {
      c = '+';
    } else if (c == '_') {
      c = '/';
    }
  }
  switch (segment.size() % 4) {
    case 2:
      segment += "==";
      break;
    case 3:
      segment += "=";
      break;
    default:
      break;
  }

  static const std::string kLookup =
      "ABCDEFGHIJKLMNOP"
      "QRSTUVWXYZabcdef"
      "ghijklmnopqrstuv"
      "wxyz0123456789+/";
  std::string output;
  output.reserve(segment.size() * 3 / 4);
  int bits = 0;
  int value = 0;
  for (char c : segment) {
    if (c == '=') {
      break;
    }
    auto pos = kLookup.find(c);
    if (pos == std::string::npos) {
      return std::nullopt;
    }
    value = (value << 6) | static_cast<int>(pos);
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      output.push_back(static_cast<char>((value >> bits) & 0xFF));
    }
  }
  return output;
}

std::optional<std::string> jwt_string_claim(const std::string& jwt, const std::string& object_key,
                                            const std::string& field_key) {
  auto payload = decode_jwt_payload(jwt);
  if (!payload.has_value()) {
    return std::nullopt;
  }
  nlohmann::json root;
  try {
    root = nlohmann::json::parse(*payload);
  } catch (const nlohmann::json::parse_error&) {
    return std::nullopt;
  }
  if (!root.is_object() || !root.contains(object_key)) {
    return std::nullopt;
  }
  const auto& nested = root.at(object_key);
  if (!nested.is_object() || !nested.contains(field_key)) {
    return std::nullopt;
  }
  const auto& value = nested.at(field_key);
  if (!value.is_string()) {
    return std::nullopt;
  }
  return value.get<std::string>();
}

std::filesystem::path default_auth_path() {
  if (const char* codex_home = ::getenv("CODEX_HOME")) {
    if (codex_home[0] != '\0') {
      return std::filesystem::path(codex_home) / "auth.json";
    }
  }
  if (const char* home = ::getenv("HOME")) {
    if (home[0] != '\0') {
      return std::filesystem::path(home) / ".codex" / "auth.json";
    }
  }
  return std::filesystem::path{};
}

AuthContext load_auth_context(const std::filesystem::path& auth_path) {
  auto text = readTextFile(auth_path);
  if (!text.has_value()) {
    throw AuthContextError("could not read codex auth file at " + auth_path.string() +
                           "; sign in via Codex Desktop first");
  }

  nlohmann::json root;
  try {
    root = nlohmann::json::parse(*text);
  } catch (const nlohmann::json::parse_error& error) {
    throw AuthContextError(std::string("auth.json is not valid JSON: ") + error.what());
  }
  if (!root.is_object()) {
    throw AuthContextError("auth.json root must be an object");
  }

  const auto& tokens = root.contains("tokens") && root.at("tokens").is_object()
                           ? root.at("tokens")
                           : root;

  auto read_string = [&tokens](const char* field) -> std::optional<std::string> {
    if (!tokens.contains(field) || tokens.at(field).is_null()) {
      return std::nullopt;
    }
    const auto& value = tokens.at(field);
    if (!value.is_string()) {
      return std::nullopt;
    }
    return value.get<std::string>();
  };

  auto access_token = read_string("access_token");
  if (!access_token.has_value()) {
    access_token = read_string("accessToken");
  }
  if (!access_token.has_value() || access_token->empty()) {
    throw AuthContextError("auth.json does not include an access token");
  }

  AuthContext context;
  context.access_token = *access_token;

  auto id_token = read_string("id_token");
  if (!id_token.has_value()) {
    id_token = read_string("idToken");
  }
  if (id_token.has_value()) {
    context.account_id =
        jwt_string_claim(*id_token, kOpenAiAuthClaim, kChatGptAccountIdClaim);
  }
  if (!context.account_id.has_value()) {
    context.account_id =
        jwt_string_claim(context.access_token, kOpenAiAuthClaim, kChatGptAccountIdClaim);
  }
  if (!context.account_id.has_value()) {
    context.account_id = read_string("account_id");
  }
  if (!context.account_id.has_value()) {
    context.account_id = read_string("accountId");
  }
  return context;
}

}  // namespace codex_usage
