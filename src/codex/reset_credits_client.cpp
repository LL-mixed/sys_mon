#include "reset_credits_client.hpp"

#include <nlohmann/json.hpp>

#include <curl/curl.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <string>

namespace codex_usage {

namespace {

constexpr const char* kResetCreditsEndpoint =
    "https://chatgpt.com/backend-api/wham/rate-limit-reset-credits";

class CurlGlobalInit {
 public:
  CurlGlobalInit() { ::curl_global_init(CURL_GLOBAL_DEFAULT); }
  ~CurlGlobalInit() { ::curl_global_cleanup(); }
};

void ensureCurlGlobalInit() {
  static CurlGlobalInit instance;
  (void)instance;
}

size_t writeCallback(char* ptr, size_t size, size_t nmemb, void* userdata) {
  auto* buffer = static_cast<std::string*>(userdata);
  buffer->append(ptr, size * nmemb);
  return size * nmemb;
}

std::optional<std::string> firstAvailableProxy(const ProxySettings& proxy) {
  if (proxy.https_proxy.has_value() && !proxy.https_proxy->empty()) {
    return proxy.https_proxy;
  }
  if (proxy.all_proxy.has_value() && !proxy.all_proxy->empty()) {
    return proxy.all_proxy;
  }
  if (proxy.http_proxy.has_value() && !proxy.http_proxy->empty()) {
    return proxy.http_proxy;
  }
  return std::nullopt;
}

std::optional<std::string> optionalString(const nlohmann::json& parent, const char* field) {
  if (!parent.contains(field) || parent.at(field).is_null()) {
    return std::nullopt;
  }
  const auto& value = parent.at(field);
  if (!value.is_string()) {
    return std::nullopt;
  }
  return value.get<std::string>();
}

std::optional<std::string> optionalStringMulti(const nlohmann::json& parent, const char* primary,
                                               const char* fallback) {
  if (auto value = optionalString(parent, primary)) {
    return value;
  }
  return optionalString(parent, fallback);
}

std::string toLower(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(),
                 [](unsigned char c) { return std::tolower(c); });
  return value;
}

ResetCredit normalizeCredit(const nlohmann::json& raw) {
  ResetCredit credit;
  credit.status = optionalString(raw, "status").value_or("unknown");
  credit.reset_type = optionalStringMulti(raw, "reset_type", "resetType");
  credit.title = optionalString(raw, "title");
  credit.granted_at = optionalStringMulti(raw, "granted_at", "grantedAt");
  credit.expires_at = optionalStringMulti(raw, "expires_at", "expiresAt");
  credit.is_available = toLower(credit.status) == "available";
  return credit;
}

std::optional<int> extractAvailableCount(const nlohmann::json& root) {
  if (root.contains("available_count") && root.at("available_count").is_number_integer()) {
    return root.at("available_count").get<int>();
  }
  if (root.contains("availableCount") && root.at("availableCount").is_number_integer()) {
    return root.at("availableCount").get<int>();
  }
  return std::nullopt;
}

}  // namespace

ResetCreditsSnapshot parse_reset_credits_response(const std::string& body) {
  nlohmann::json root;
  try {
    root = nlohmann::json::parse(body);
  } catch (const nlohmann::json::parse_error& error) {
    throw ResetCreditsClientError(std::string("reset-credits response is not valid JSON: ") +
                                  error.what());
  }
  if (!root.is_object()) {
    throw ResetCreditsClientError("reset-credits response root must be an object");
  }

  ResetCreditsSnapshot snapshot;
  if (auto count = extractAvailableCount(root)) {
    snapshot.available_count = *count;
  }

  if (root.contains("credits") && root.at("credits").is_array()) {
    for (const auto& raw : root.at("credits")) {
      if (!raw.is_object()) {
        continue;
      }
      snapshot.credits.push_back(normalizeCredit(raw));
    }
    if (!extractAvailableCount(root).has_value()) {
      snapshot.available_count = static_cast<int>(
          std::count_if(snapshot.credits.begin(), snapshot.credits.end(),
                        [](const ResetCredit& credit) { return credit.is_available; }));
    }
  }

  return snapshot;
}

ResetCreditsSnapshot ResetCreditsClient::fetch(const AuthContext& auth,
                                               const ProxySettings& proxy,
                                               int timeout_seconds) const {
  ensureCurlGlobalInit();

  std::string body;
  long response_code = 0;

  CURL* curl = ::curl_easy_init();
  if (curl == nullptr) {
    throw ResetCreditsClientError("failed to initialise libcurl");
  }

  struct HeaderList {
    struct curl_slist* list = nullptr;
    ~HeaderList() { ::curl_slist_free_all(list); }
  } headers;

  headers.list = ::curl_slist_append(headers.list, "Accept: application/json");
  headers.list = ::curl_slist_append(headers.list, "OAI-Product-Sku: CODEX");
  headers.list = ::curl_slist_append(headers.list, "originator: Codex Desktop");
  {
    std::string auth_header = "Authorization: Bearer " + auth.access_token;
    headers.list = ::curl_slist_append(headers.list, auth_header.c_str());
  }
  if (auth.account_id.has_value()) {
    std::string account_header = "ChatGPT-Account-Id: " + *auth.account_id;
    headers.list = ::curl_slist_append(headers.list, account_header.c_str());
  }

  ::curl_easy_setopt(curl, CURLOPT_URL, kResetCreditsEndpoint);
  ::curl_easy_setopt(curl, CURLOPT_HTTPGET, 1L);
  ::curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers.list);
  ::curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writeCallback);
  ::curl_easy_setopt(curl, CURLOPT_WRITEDATA, &body);
  ::curl_easy_setopt(curl, CURLOPT_USERAGENT, "codex-usage-cpp/0.1.0");
  ::curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS,
                     static_cast<long>(timeout_seconds) * 1000L);
  ::curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS,
                     static_cast<long>(timeout_seconds) * 1000L);
  if (auto proxy_url = firstAvailableProxy(proxy)) {
    ::curl_easy_setopt(curl, CURLOPT_PROXY, proxy_url->c_str());
  } else {
    ::curl_easy_setopt(curl, CURLOPT_PROXY, "");
  }

  CURLcode result = ::curl_easy_perform(curl);
  if (result == CURLE_OPERATION_TIMEDOUT) {
    ::curl_easy_cleanup(curl);
    throw ResetCreditsClientTimeoutError("reset-credits request timed out");
  }
  if (result != CURLE_OK) {
    std::string message = "reset-credits request failed: ";
    message += ::curl_easy_strerror(result);
    ::curl_easy_cleanup(curl);
    throw ResetCreditsClientError(message);
  }

  ::curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &response_code);
  ::curl_easy_cleanup(curl);

  if (response_code == 401 || response_code == 403) {
    throw ResetCreditsClientError(
        "Codex rejected the saved login (HTTP " +
        std::to_string(response_code) +
        "); sign in again via Codex Desktop");
  }
  if (response_code == 429) {
    throw ResetCreditsClientError(
        "reset-credits endpoint is rate-limiting (HTTP 429); retry later");
  }
  if (response_code < 200 || response_code >= 300) {
    std::string snippet = body;
    if (snippet.size() > 200) {
      snippet.resize(200);
    }
    throw ResetCreditsClientError("reset-credits endpoint returned HTTP " +
                                  std::to_string(response_code) + ": " + snippet);
  }

  return parse_reset_credits_response(body);
}

}  // namespace codex_usage
