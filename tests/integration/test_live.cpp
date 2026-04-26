#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>
#include "platform/platform_collector.hpp"
#include "sys_mon/json_serialize.hpp"

TEST_CASE("Real hardware collection does not crash", "[integration]") {
    auto collector = sys_mon::createPlatformCollector();
    REQUIRE(collector != nullptr);

    auto hw_static = collector->collectHardwareStatic();
    auto hw_status = collector->collectHardwareStatus();
    auto live = collector->collectSystemLive();
    // Just verify no crash — no value assertions
    (void)hw_static;
    (void)hw_status;
    (void)live;
}

TEST_CASE("JSON output is valid", "[integration]") {
    auto collector = sys_mon::createPlatformCollector();
    REQUIRE(collector != nullptr);

    auto hw_static = collector->collectHardwareStatic();
    auto j = sys_mon::toJson(hw_static);

    // Round-trip through string to validate serialization
    std::string json_str = j.dump();
    nlohmann::json parsed = nlohmann::json::parse(json_str);

    REQUIRE(parsed.is_object());
    REQUIRE(parsed.contains("cpu"));
    REQUIRE(parsed["cpu"].contains("model"));
    REQUIRE(parsed["cpu"]["model"].is_string());
    REQUIRE(!parsed["cpu"]["model"].get<std::string>().empty());
}

TEST_CASE("Load values are non-negative", "[integration]") {
    auto collector = sys_mon::createPlatformCollector();
    auto live = collector->collectSystemLive();
    REQUIRE(live.load.avg_1m >= 0.0f);
    REQUIRE(live.load.avg_5m >= 0.0f);
    REQUIRE(live.load.avg_15m >= 0.0f);
}
