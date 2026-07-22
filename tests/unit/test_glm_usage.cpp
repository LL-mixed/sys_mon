#include "glm_usage.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

TEST_CASE("GLM credentials are parsed without exposing provider details", "[glm]") {
    SECTION("Z.AI object credential") {
        auto credentials = glm_usage::parse_credentials_json(R"({
            "zai-coding-plan": {"apiKey": "test-zai-token"}
        })");

        REQUIRE(credentials.has_value());
        REQUIRE(credentials->token == "test-zai-token");
        REQUIRE(credentials->platform == glm_usage::Platform::kZai);
    }

    SECTION("ZHIPU string credential") {
        auto credentials = glm_usage::parse_credentials_json(R"({
            "zhipu": "test-zhipu-token"
        })");

        REQUIRE(credentials.has_value());
        REQUIRE(credentials->token == "test-zhipu-token");
        REQUIRE(credentials->platform == glm_usage::Platform::kZhipu);
    }

    SECTION("OpenCode provider configuration") {
        auto credentials = glm_usage::parse_credentials_json(R"({
            // OpenCode accepts comments in opencode.jsonc.
            "provider": {
                "zai-coding-plan": {
                    "options": {"apiKey": "test-config-token"}
                }
            }
        })");

        REQUIRE(credentials.has_value());
        REQUIRE(credentials->token == "test-config-token");
        REQUIRE(credentials->platform == glm_usage::Platform::kZai);
    }

    SECTION("malformed credential file") {
        REQUIRE_FALSE(glm_usage::parse_credentials_json("not-json").has_value());
    }
}

TEST_CASE("GLM quota and accumulated usage responses are parsed", "[glm]") {
    const std::string quota = R"({
        "data": {
            "level": "pro",
            "limits": [
                {
                    "type": "TOKENS_LIMIT",
                    "unit": 3,
                    "number": 5,
                    "percentage": 40.5,
                    "nextResetTime": 1784700000000
                },
                {
                    "type": "TOKENS_LIMIT",
                    "unit": 6,
                    "number": 1,
                    "percentage": 52.0
                }
            ]
        }
    })";
    const std::string model_usage = R"({
        "data": {
            "totalUsage": {
                "totalModelCallCount": 1234,
                "totalTokensUsage": 12500000
            }
        }
    })";

    const auto snapshot = glm_usage::parse_usage_responses(
        quota, model_usage, glm_usage::Platform::kZai);

    REQUIRE(snapshot.five_hour_used_percent == Catch::Approx(40.5));
    REQUIRE(snapshot.reset_at == static_cast<std::time_t>(1784700000));
    REQUIRE(snapshot.weekly_used_percent == Catch::Approx(52.0));
    REQUIRE(snapshot.accumulated_tokens == 12500000);
    REQUIRE(snapshot.accumulated_calls == 1234);
    REQUIRE(snapshot.plan_level == "pro");
    REQUIRE(snapshot.platform == "Z.AI");
}

TEST_CASE("GLM quota remains available when cumulative response is invalid", "[glm]") {
    const std::string quota = R"({
        "limits": [{
            "type": "TOKENS_LIMIT",
            "unit": 3,
            "number": 5,
            "percentage": 110
        }]
    })";

    const auto snapshot = glm_usage::parse_usage_responses(
        quota, std::string("invalid"), glm_usage::Platform::kZhipu);

    REQUIRE(snapshot.five_hour_used_percent == Catch::Approx(100.0));
    REQUIRE_FALSE(snapshot.accumulated_tokens.has_value());
    REQUIRE_FALSE(snapshot.accumulated_calls.has_value());
    REQUIRE(snapshot.platform == "ZHIPU");
}
