#include <catch2/catch_test_macros.hpp>
#include "platform/linux/linux_collector.hpp"
#include "sys_mon/data_types.hpp"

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
    std::string fixture_path = TEST_FIXTURE_PATH;
    sys_mon::LinuxCollector collector(fixture_path);

    auto hw = collector.collectHardwareStatic();
    REQUIRE(hw.disks.size() == 2);
}

TEST_CASE("LinuxCollector detects SSD and HDD types", "[linux_static]") {
    std::string fixture_path = TEST_FIXTURE_PATH;
    sys_mon::LinuxCollector collector(fixture_path);

    auto hw = collector.collectHardwareStatic();
    REQUIRE(hw.disks.size() == 2);

    // Find sda and sdb
    const DiskInfo* sda = nullptr;
    const DiskInfo* sdb = nullptr;
    for (const auto& d : hw.disks) {
        if (d.device == "sda") sda = &d;
        if (d.device == "sdb") sdb = &d;
    }

    REQUIRE(sda != nullptr);
    REQUIRE(sda->type == "SSD");

    REQUIRE(sdb != nullptr);
    REQUIRE(sdb->type == "HDD");
}

TEST_CASE("LinuxCollector skips loop devices", "[linux_static]") {
    std::string fixture_path = TEST_FIXTURE_PATH;
    sys_mon::LinuxCollector collector(fixture_path);

    auto hw = collector.collectHardwareStatic();
    for (const auto& d : hw.disks) {
        REQUIRE(d.device.find("loop") != 0);
    }
}
