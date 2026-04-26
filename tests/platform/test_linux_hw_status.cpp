#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include "platform/linux/linux_collector.hpp"

TEST_CASE("LinuxCollector reads CPU temperature", "[linux_hw_status]") {
    std::string fixture_path = TEST_FIXTURE_PATH;
    sys_mon::LinuxCollector collector(fixture_path);
    auto status = collector.collectHardwareStatus();
    REQUIRE(status.cpu_temp.has_value());
    REQUIRE_THAT(status.cpu_temp->current, Catch::Matchers::WithinAbs(45.0f, 0.01f));
    REQUIRE_THAT(status.cpu_temp->max_threshold, Catch::Matchers::WithinAbs(100.0f, 0.01f));
}

TEST_CASE("LinuxCollector reads battery status", "[linux_hw_status]") {
    std::string fixture_path = TEST_FIXTURE_PATH;
    sys_mon::LinuxCollector collector(fixture_path);
    auto status = collector.collectHardwareStatus();
    REQUIRE(status.battery.has_value());
    REQUIRE_THAT(status.battery->percent, Catch::Matchers::WithinAbs(75.0f, 0.01f));
    REQUIRE(status.battery->state == "Charging");
}

TEST_CASE("LinuxCollector returns empty fans when no fan data", "[linux_hw_status]") {
    std::string fixture_path = TEST_FIXTURE_PATH;
    sys_mon::LinuxCollector collector(fixture_path);
    auto status = collector.collectHardwareStatus();
    REQUIRE(status.fans.empty());
}
