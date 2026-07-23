#include "kimi_usage.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>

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

TEST_CASE("Kimi refresh failure retains the last successful usage", "[kimi]") {
    kimi_usage::UsageSnapshot usage;
    usage.weekly_used_percent = 75.0;
    usage.five_hour_used_percent = 25.0;
    usage.extra_used_cents = 2121;

    kimi_usage::StoreSnapshot current;
    current.state = kimi_usage::FetchState::kRefreshing;
    current.usage = usage;

    const auto failed = kimi_usage::mark_refresh_failed(
        std::move(current), "request timed out");

    REQUIRE(failed.state == kimi_usage::FetchState::kFailed);
    REQUIRE(failed.last_error == "request timed out");
    REQUIRE(failed.usage.has_value());
    REQUIRE(failed.usage->weekly_used_percent == Catch::Approx(75.0));
    REQUIRE(failed.usage->five_hour_used_percent == Catch::Approx(25.0));
    REQUIRE(failed.usage->extra_used_cents == 2121);
}

TEST_CASE("Kimi initial refresh failure remains unavailable", "[kimi]") {
    const auto failed = kimi_usage::mark_refresh_failed(
        kimi_usage::StoreSnapshot{}, "login required");

    REQUIRE(failed.state == kimi_usage::FetchState::kFailed);
    REQUIRE(failed.last_error == "login required");
    REQUIRE_FALSE(failed.usage.has_value());
}

TEST_CASE("Kimi sanitized usage cache survives monitor restart", "[kimi]") {
    const auto suffix =
        std::chrono::steady_clock::now().time_since_epoch().count();
    const auto directory = std::filesystem::temp_directory_path() /
                           ("sys-mon-kimi-cache-" + std::to_string(suffix));
    const auto path = directory / "usage.json";

    kimi_usage::UsageSnapshot usage;
    usage.weekly_used_percent = 80.0;
    usage.weekly_reset_at = static_cast<std::time_t>(1784966400);
    usage.five_hour_used_percent = 30.0;
    usage.extra_used_cents = 2121;
    usage.currency = "CNY";
    kimi_usage::save_cached_usage(usage, path);

    kimi_usage::Monitor monitor(std::chrono::hours(1), path);
    const auto restored = monitor.snapshot();
    REQUIRE(restored.usage.has_value());
    REQUIRE(restored.usage->weekly_used_percent == Catch::Approx(80.0));
    REQUIRE(restored.usage->weekly_reset_at ==
            static_cast<std::time_t>(1784966400));
    REQUIRE(restored.usage->five_hour_used_percent == Catch::Approx(30.0));
    REQUIRE(restored.usage->extra_used_cents == 2121);
    REQUIRE(restored.usage->currency == "CNY");

    std::ifstream input(path, std::ios::binary);
    std::ostringstream contents;
    contents << input.rdbuf();
    REQUIRE(contents.str().find("token") == std::string::npos);
    REQUIRE(contents.str().find("credentials") == std::string::npos);
    std::filesystem::remove_all(directory);
}

TEST_CASE("Kimi malformed usage cache is ignored", "[kimi]") {
    const auto suffix =
        std::chrono::steady_clock::now().time_since_epoch().count();
    const auto directory = std::filesystem::temp_directory_path() /
                           ("sys-mon-kimi-invalid-cache-" +
                            std::to_string(suffix));
    const auto path = directory / "usage.json";
    std::filesystem::create_directories(directory);
    {
        std::ofstream output(path, std::ios::binary | std::ios::trunc);
        output << R"({"version":1,"usage":{"weekly_used_percent":"bad"}})";
    }

    REQUIRE_FALSE(kimi_usage::load_cached_usage(path).has_value());
    std::filesystem::remove_all(directory);
}
