#include "kimi_usage.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

TEST_CASE("Kimi credentials are parsed without exposing token metadata", "[kimi]") {
    const auto credentials = kimi_usage::parse_credentials_json(R"({
        "access_token": "test-access-token",
        "refresh_token": "test-refresh-token",
        "expires_at": 1784700000
    })");

    REQUIRE(credentials.has_value());
    REQUIRE(credentials->access_token == "test-access-token");
    REQUIRE(credentials->expires_at == static_cast<std::time_t>(1784700000));
    REQUIRE_FALSE(kimi_usage::parse_credentials_json("invalid").has_value());
}

TEST_CASE("Kimi managed usage response is parsed", "[kimi]") {
    const auto usage = kimi_usage::parse_usage_json(R"({
        "usage": {
            "name": "Weekly limit",
            "used": 1000,
            "limit": 1000,
            "resetAt": "2026-07-25T08:00:00.123456Z"
        },
        "limits": [{
            "detail": {
                "used": 25,
                "limit": 100,
                "resetIn": 7200
            },
            "window": {"duration": 5, "timeUnit": "HOUR"}
        }],
        "boosterWallet": {
            "balance": {
                "type": "BOOSTER",
                "amount": 5000000000,
                "amountLeft": 2879000000
            },
            "monthlyChargeLimitEnabled": true,
            "monthlyChargeLimit": {"priceInCents": 5000, "currency": "CNY"},
            "monthlyUsed": {"priceInCents": 2121, "currency": "CNY"}
        }
    })", static_cast<std::time_t>(1784700000));

    REQUIRE(usage.weekly_used_percent == Catch::Approx(100.0));
    REQUIRE(usage.weekly_reset_at == static_cast<std::time_t>(1784966400));
    REQUIRE(usage.five_hour_used_percent == Catch::Approx(25.0));
    REQUIRE(usage.five_hour_reset_at == static_cast<std::time_t>(1784707200));
    REQUIRE(usage.extra_used_cents == 2121);
    REQUIRE(usage.monthly_limit_cents == 5000);
    REQUIRE(usage.balance_cents == 2879);
    REQUIRE(usage.currency == "CNY");
}

TEST_CASE("Kimi usage pane fallback is parsed", "[kimi]") {
    const auto usage = kimi_usage::parse_usage_pane(R"(
      │ Plan usage                                                            │
      │   Weekly limit  ████████████████████  100% used  resets in 2d 13h 55m │
      │   5h limit      ░░░░░░░░░░░░░░░░░░░░  0% used    resets in 4h 55m     │
      │ Extra Usage                                                           │
      │   Used this month  ¥21.21                                             │
      │   Monthly limit    ¥50.00                                             │
      │   Balance          ¥28.79                                             │
    )", static_cast<std::time_t>(1000));

    REQUIRE(usage.weekly_used_percent == Catch::Approx(100.0));
    REQUIRE(usage.weekly_reset_at == static_cast<std::time_t>(223900));
    REQUIRE(usage.five_hour_used_percent == Catch::Approx(0.0));
    REQUIRE(usage.five_hour_reset_at == static_cast<std::time_t>(18700));
    REQUIRE(usage.extra_used_cents == 2121);
    REQUIRE(usage.monthly_limit_cents == 5000);
    REQUIRE(usage.balance_cents == 2879);
    REQUIRE(usage.currency == "¥");
}
