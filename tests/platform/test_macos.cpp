#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <sys_mon/data_types.hpp>
#include <platform/platform_collector.hpp>

#include <cmath>
#include <string>

// === HardwareStatic tests ===

TEST_CASE("macOS HardwareStatic: CPU info collected", "[macos_static]") {
    auto collector = sys_mon::createPlatformCollector();
    auto hw = collector->collectHardwareStatic();

    REQUIRE(!hw.cpu.model.empty());
    REQUIRE(hw.cpu.cores > 0);
    REQUIRE(hw.cpu.threads > 0);
    REQUIRE(hw.cpu.threads >= hw.cpu.cores);

    // Apple Silicon or Intel
    bool is_valid_vendor = (hw.cpu.vendor == "Apple" || hw.cpu.vendor == "Intel");
    REQUIRE(is_valid_vendor);
}

TEST_CASE("macOS HardwareStatic: Memory info collected", "[macos_static]") {
    auto collector = sys_mon::createPlatformCollector();
    auto hw = collector->collectHardwareStatic();

    REQUIRE(hw.memory.total_bytes > 0);
    // At least 4 GB
    REQUIRE(hw.memory.total_bytes >= 4ULL * 1024 * 1024 * 1024);
}

TEST_CASE("macOS HardwareStatic: Disk info collected", "[macos_static]") {
    auto collector = sys_mon::createPlatformCollector();
    auto hw = collector->collectHardwareStatic();

    REQUIRE(!hw.disks.empty());
    for (const auto& disk : hw.disks) {
        REQUIRE(!disk.model.empty());
        REQUIRE(disk.capacity_bytes > 0);
        REQUIRE(!disk.type.empty());
    }
}

TEST_CASE("macOS HardwareStatic: GPU info collected", "[macos_static]") {
    auto collector = sys_mon::createPlatformCollector();
    auto hw = collector->collectHardwareStatic();

    REQUIRE(!hw.gpus.empty());
    for (const auto& gpu : hw.gpus) {
        REQUIRE(!gpu.model.empty());
        REQUIRE(!gpu.vendor.empty());
    }
}

// === HardwareStatus tests ===

TEST_CASE("macOS HardwareStatus: battery collected", "[macos_hw_status]") {
    auto collector = sys_mon::createPlatformCollector();
    auto status = collector->collectHardwareStatus();

    // Battery should be present on laptops (MacBook)
    if (status.battery.has_value()) {
        auto& bat = status.battery.value();
        REQUIRE(bat.percent >= 0.0f);
        REQUIRE(bat.percent <= 100.0f);
        REQUIRE(!bat.state.empty());
        bool valid_state = (bat.state == "charging" || bat.state == "discharging" || bat.state == "full");
        REQUIRE(valid_state);
    }
}

TEST_CASE("macOS HardwareStatus: GPU status collected", "[macos_hw_status]") {
    auto collector = sys_mon::createPlatformCollector();
    auto status = collector->collectHardwareStatus();

    // GPU status entries should exist (even if utilization is zero)
    REQUIRE(!status.gpus.empty());
    for (const auto& gs : status.gpus) {
        REQUIRE(!gs.device.empty());
        REQUIRE(gs.gpu_util_pct >= 0.0f);
        REQUIRE(gs.gpu_util_pct <= 100.0f);
    }
}

// === SystemLive tests ===

TEST_CASE("macOS SystemLive: load average collected", "[macos_system]") {
    auto collector = sys_mon::createPlatformCollector();
    auto live = collector->collectSystemLive();

    REQUIRE(live.load.avg_1m >= 0.0f);
    REQUIRE(live.load.avg_5m >= 0.0f);
    REQUIRE(live.load.avg_15m >= 0.0f);
}

TEST_CASE("macOS SystemLive: memory usage collected", "[macos_system]") {
    auto collector = sys_mon::createPlatformCollector();
    auto live = collector->collectSystemLive();

    REQUIRE(live.memory.used_bytes > 0);
    REQUIRE(live.memory.available_bytes > 0);
}

TEST_CASE("macOS SystemLive: network interfaces collected", "[macos_system]") {
    auto collector = sys_mon::createPlatformCollector();
    auto live = collector->collectSystemLive();

    REQUIRE(!live.net_interfaces.empty());
    for (const auto& ni : live.net_interfaces) {
        REQUIRE(!ni.name.empty());
    }
}

TEST_CASE("macOS SystemLive: processes collected", "[macos_system]") {
    auto collector = sys_mon::createPlatformCollector();
    auto live = collector->collectSystemLive();

    REQUIRE(!live.top_processes.empty());
    for (const auto& proc : live.top_processes) {
        REQUIRE(proc.pid > 0);
        REQUIRE(!proc.name.empty());
        REQUIRE(proc.cpu_pct >= 0.0f);
        REQUIRE(proc.mem_pct >= 0.0f);
    }
}

// === Integration ===

TEST_CASE("macOS integration: full collection works", "[integration]") {
    auto collector = sys_mon::createPlatformCollector();

    auto hw = collector->collectHardwareStatic();
    auto status = collector->collectHardwareStatus();
    auto live = collector->collectSystemLive();

    REQUIRE(!hw.cpu.model.empty());
    REQUIRE(hw.memory.total_bytes > 0);
    REQUIRE(!hw.disks.empty());
    REQUIRE(live.load.avg_1m >= 0.0f);
    REQUIRE(live.memory.used_bytes > 0);
}

TEST_CASE("macOS integration: factory with path arg", "[integration]") {
    auto collector = sys_mon::createPlatformCollector("/some/fake/path");
    REQUIRE(collector != nullptr);
    auto hw = collector->collectHardwareStatic();
    // Should still work — macOS doesn't use file-based data sources
    REQUIRE(!hw.cpu.model.empty());
}
