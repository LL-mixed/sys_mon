#include <catch2/catch_test_macros.hpp>
#include "platform/linux/linux_collector.hpp"

TEST_CASE("LinuxCollector parses cpuinfo", "[linux_static]") {
    std::string fixture_path = TEST_FIXTURE_PATH;
    sys_mon::LinuxCollector collector(fixture_path);

    auto hw = collector.collectHardwareStatic();
    REQUIRE(hw.cpu.vendor == "GenuineIntel");
    REQUIRE(hw.cpu.model.find("i7-8700") != std::string::npos);
    REQUIRE(hw.cpu.cores == 6);
    REQUIRE(hw.cpu.threads == 12);
}

TEST_CASE("LinuxCollector parses meminfo", "[linux_static]") {
    std::string fixture_path = TEST_FIXTURE_PATH;
    sys_mon::LinuxCollector collector(fixture_path);

    auto hw = collector.collectHardwareStatic();
    REQUIRE(hw.memory.total_bytes == 16384000ULL * 1024);
}

TEST_CASE("LinuxCollector lists block devices", "[linux_static]") {
    // This test may not find disks with fake path (no /sys/block fixtures)
    // But should not crash and return empty vector
    std::string fixture_path = TEST_FIXTURE_PATH;
    sys_mon::LinuxCollector collector(fixture_path);

    auto hw = collector.collectHardwareStatic();
    REQUIRE(hw.disks.empty()); // No block device fixtures
}
