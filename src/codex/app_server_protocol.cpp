#include "app_server_protocol.hpp"

#include <nlohmann/json.hpp>

namespace codex_usage {

namespace app_server_protocol {

namespace {

nlohmann::json baseEnvelope(long long id) {
  nlohmann::json envelope;
  envelope["id"] = id;
  return envelope;
}

std::string emit(const nlohmann::json& value) {
  std::string payload = value.dump();
  payload.push_back('\n');
  return payload;
}

}  // namespace

std::string initialize_request() {
  auto envelope = baseEnvelope(kInitializeId);
  envelope["method"] = "initialize";
  envelope["params"] = {
      {"clientInfo",
       {
           {"name", "codex_usage_cpp"},
           {"title", "Codex Usage CLI"},
           {"version", "0.1.0"},
       }},
      {"capabilities", {{"experimentalApi", true}}},
  };
  return emit(envelope);
}

std::string initialized_notification() {
  nlohmann::json envelope;
  envelope["method"] = "initialized";
  envelope["params"] = nlohmann::json::object();
  return emit(envelope);
}

std::string rate_limits_request() {
  auto envelope = baseEnvelope(kRateLimitsId);
  envelope["method"] = "account/rateLimits/read";
  envelope["params"] = nullptr;
  return emit(envelope);
}

}  // namespace app_server_protocol

}  // namespace codex_usage
