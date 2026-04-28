#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include "platform/linux/linux_collector.hpp"

TEST_CASE("LinuxCollector reads load average", "[linux_system]") {
    std::string fixture_path = TEST_FIXTURE_PATH;
    sys_mon::LinuxCollector collector(fixture_path);
    auto live = collector.collectSystemLive();
    REQUIRE_THAT(live.load.avg_1m, Catch::Matchers::WithinAbs(0.52f, 0.01f));
    REQUIRE_THAT(live.load.avg_5m, Catch::Matchers::WithinAbs(0.38f, 0.01f));
    REQUIRE_THAT(live.load.avg_15m, Catch::Matchers::WithinAbs(0.41f, 0.01f));
}

TEST_CASE("LinuxCollector reads network interfaces", "[linux_system]") {
    std::string fixture_path = TEST_FIXTURE_PATH;
    sys_mon::LinuxCollector collector(fixture_path);
    auto live = collector.collectSystemLive();
    REQUIRE(live.net_interfaces.size() == 2);
    // lo
    REQUIRE(live.net_interfaces[0].name == "lo");
    REQUIRE(live.net_interfaces[0].rx_bytes == 12345678);
    REQUIRE(live.net_interfaces[0].tx_bytes == 12345678);
    // eth0
    REQUIRE(live.net_interfaces[1].name == "eth0");
    REQUIRE(live.net_interfaces[1].rx_bytes == 987654321);
    REQUIRE(live.net_interfaces[1].tx_bytes == 123456789);
}

TEST_CASE("LinuxCollector reads listening TCP ports", "[linux_system]") {
    std::string fixture_path = TEST_FIXTURE_PATH;
    sys_mon::LinuxCollector collector(fixture_path);
    auto live = collector.collectSystemLive();
    // Should find port 22 (0x0016) and 53 (0x0035) in LISTEN state
    bool found_22 = false, found_53 = false;
    for (const auto& p : live.ports) {
        if (p.port == 22 && p.protocol == "tcp" && p.state == "LISTEN") found_22 = true;
        if (p.port == 53 && p.protocol == "tcp" && p.state == "LISTEN") found_53 = true;
    }
    REQUIRE(found_22);
    REQUIRE(found_53);
}

TEST_CASE("LinuxCollector collects top processes", "[linux_system]") {
    std::string fixture_path = TEST_FIXTURE_PATH;
    sys_mon::LinuxCollector collector(fixture_path);
    // First sample: cpu_pct is 0 (no previous sample for delta)
    auto live = collector.collectSystemLive();
    REQUIRE(!live.top_processes.empty());
    REQUIRE(live.top_processes.size() >= 2);
    // Verify processes exist (order may vary since cpu_pct is 0 on first call)
    bool found_chrome = false, found_firefox = false;
    for (const auto& p : live.top_processes) {
        if (p.pid == 100 && p.name == "chrome") found_chrome = true;
        if (p.pid == 200 && p.name == "firefox") found_firefox = true;
    }
    REQUIRE(found_chrome);
    REQUIRE(found_firefox);

    // Second sample: cpu_pct should now be delta-based
    live = collector.collectSystemLive();
    REQUIRE(!live.top_processes.empty());
    REQUIRE(live.top_processes[0].cpu_pct >= 0.0f);
}
