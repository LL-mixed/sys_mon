#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <nlohmann/json.hpp>
#include <sys_mon/json_serialize.hpp>

using json = nlohmann::json;

// === HardwareStatic serialization ===

TEST_CASE("HardwareStatic serialization", "[json]")
{
    HardwareStatic hw;
    hw.cpu = CPUInfo{"GenuineIntel", "Intel(R) Core(TM) i7-12700K", 12, 20};
    hw.memory = MemoryInfo{34359738368ULL, "DDR5", "4800 MHz"};
    hw.disks = {
        DiskInfo{"nvme0n1", "Samsung 980 PRO", "S5GFNA0R123456", 1000204886016ULL, 0ULL, "SSD"},
    };
    hw.gpus = {
        GPUInfo{"NVIDIA", "GeForce RTX 3080", 10737418240ULL},
    };

    json j = sys_mon::toJson(hw);

    // CPU
    REQUIRE(j["cpu"]["vendor"] == "GenuineIntel");
    REQUIRE(j["cpu"]["model"] == "Intel(R) Core(TM) i7-12700K");
    REQUIRE(j["cpu"]["cores"] == 12);
    REQUIRE(j["cpu"]["threads"] == 20);

    // Memory
    REQUIRE(j["memory"]["total_bytes"] == 34359738368ULL);
    REQUIRE(j["memory"]["type"] == "DDR5");
    REQUIRE(j["memory"]["speed"] == "4800 MHz");

    // Disks
    REQUIRE(j["disks"].is_array());
    REQUIRE(j["disks"].size() == 1);
    REQUIRE(j["disks"][0]["device"] == "nvme0n1");
    REQUIRE(j["disks"][0]["model"] == "Samsung 980 PRO");
    REQUIRE(j["disks"][0]["serial"] == "S5GFNA0R123456");
    REQUIRE(j["disks"][0]["capacity_bytes"] == 1000204886016ULL);
    REQUIRE(j["disks"][0]["type"] == "SSD");

    // GPUs
    REQUIRE(j["gpus"].is_array());
    REQUIRE(j["gpus"].size() == 1);
    REQUIRE(j["gpus"][0]["vendor"] == "NVIDIA");
    REQUIRE(j["gpus"][0]["model"] == "GeForce RTX 3080");
    REQUIRE(j["gpus"][0]["vram_bytes"] == 10737418240ULL);
}

// === HardwareStatus with optionals ===

TEST_CASE("HardwareStatus with optionals", "[json]")
{
    SECTION("with cpu_temp and battery set")
    {
        HardwareStatus status;
        status.cpu_temp = CPUTemp{55.5f, 100.0f};
        status.fans = {FanSpeed{"cpu-fan", 1200}};
        status.disks = {DiskHealth{"sda", 35.0f, "OK"}};
        status.battery = BatteryStatus{85.0f, "charging"};
        status.gpus = {GPUStatus{"card0", 60.0f, 45.0f, 5368709120ULL, 70.0f}};

        json j = sys_mon::toJson(status);

        REQUIRE(j.contains("cpu_temp"));
        REQUIRE(j["cpu_temp"]["current"].get<float>() == Catch::Approx(55.5f));
        REQUIRE(j["cpu_temp"]["max_threshold"].get<float>() == Catch::Approx(100.0f));

        REQUIRE(j["fans"].size() == 1);
        REQUIRE(j["fans"][0]["label"] == "cpu-fan");
        REQUIRE(j["fans"][0]["rpm"] == 1200);

        REQUIRE(j["disks"].size() == 1);
        REQUIRE(j["disks"][0]["device"] == "sda");

        REQUIRE(j.contains("battery"));
        REQUIRE(j["battery"]["percent"].get<float>() == Catch::Approx(85.0f));
        REQUIRE(j["battery"]["state"] == "charging");

        REQUIRE(j["gpus"].size() == 1);
        REQUIRE(j["gpus"][0]["device"] == "card0");
    }

    SECTION("without cpu_temp and battery")
    {
        HardwareStatus status;
        // cpu_temp and battery left as std::nullopt

        json j = sys_mon::toJson(status);

        REQUIRE_FALSE(j.contains("cpu_temp"));
        REQUIRE_FALSE(j.contains("battery"));
    }
}

// === SystemLive serialization ===

TEST_CASE("SystemLive serialization", "[json]")
{
    SystemLive live;
    live.load = LoadAvg{1.5f, 2.0f, 2.5f};
    live.memory = MemoryUsage{8589934592ULL, 2147483648ULL, 25769803776ULL};
    live.cpu_util_pct = 42.0f;
    live.top_processes = {
        ProcessInfo{1001, "chrome", 12.5f, 8.3f},
        ProcessInfo{2048, "firefox", 9.1f, 6.7f},
    };
    live.net_interfaces = {
        NetInterface{"eth0", 1234567890ULL, 987654321ULL},
    };
    live.ports = {
        PortInfo{80, "tcp", "LISTEN", 0, "nginx"},
        PortInfo{443, "tcp", "LISTEN", 0, "nginx"},
    };

    json j = sys_mon::toJson(live);

    // Load
    REQUIRE(j["load"]["avg_1m"].get<float>() == Catch::Approx(1.5f));
    REQUIRE(j["load"]["avg_5m"].get<float>() == Catch::Approx(2.0f));
    REQUIRE(j["load"]["avg_15m"].get<float>() == Catch::Approx(2.5f));

    // Memory
    REQUIRE(j["memory"]["used_bytes"] == 8589934592ULL);
    REQUIRE(j["memory"]["cached_bytes"] == 2147483648ULL);
    REQUIRE(j["memory"]["available_bytes"] == 25769803776ULL);

    // CPU utilization
    REQUIRE(j["cpu_util_pct"].get<float>() == Catch::Approx(42.0f));

    // Top processes
    REQUIRE(j["top_processes"].is_array());
    REQUIRE(j["top_processes"].size() == 2);
    REQUIRE(j["top_processes"][0]["pid"] == 1001);
    REQUIRE(j["top_processes"][0]["name"] == "chrome");
    REQUIRE(j["top_processes"][0]["cpu_pct"].get<float>() == Catch::Approx(12.5f));
    REQUIRE(j["top_processes"][0]["mem_pct"].get<float>() == Catch::Approx(8.3f));
    REQUIRE(j["top_processes"][1]["name"] == "firefox");

    // Network interfaces
    REQUIRE(j["net_interfaces"].is_array());
    REQUIRE(j["net_interfaces"].size() == 1);
    REQUIRE(j["net_interfaces"][0]["name"] == "eth0");
    REQUIRE(j["net_interfaces"][0]["rx_bytes"] == 1234567890ULL);
    REQUIRE(j["net_interfaces"][0]["tx_bytes"] == 987654321ULL);

    // Ports
    REQUIRE(j["ports"].is_array());
    REQUIRE(j["ports"].size() == 2);
    REQUIRE(j["ports"][0]["port"] == 80);
    REQUIRE(j["ports"][0]["protocol"] == "tcp");
    REQUIRE(j["ports"][0]["state"] == "LISTEN");
    REQUIRE(j["ports"][0]["process_name"] == "nginx");
    REQUIRE(j["ports"][1]["port"] == 443);
    REQUIRE(j["ports"][1]["process_name"] == "nginx");
}

// === Empty collections ===

TEST_CASE("Empty collections", "[json]")
{
    SECTION("HardwareStatic with empty disks and gpus")
    {
        HardwareStatic hw;
        hw.cpu = CPUInfo{"Vendor", "Model", 4, 8};
        hw.memory = MemoryInfo{0, "DDR4", "2400 MHz"};
        hw.disks = {};
        hw.gpus = {};

        json j = sys_mon::toJson(hw);

        REQUIRE(j["disks"].is_array());
        REQUIRE(j["disks"].empty());
        REQUIRE(j["gpus"].is_array());
        REQUIRE(j["gpus"].empty());
    }

    SECTION("SystemLive with empty vectors")
    {
        SystemLive live;
        live.load = LoadAvg{0.0f, 0.0f, 0.0f};
        live.memory = MemoryUsage{0, 0, 0};
        live.top_processes = {};
        live.net_interfaces = {};
        live.ports = {};

        json j = sys_mon::toJson(live);

        REQUIRE(j["top_processes"].is_array());
        REQUIRE(j["top_processes"].empty());
        REQUIRE(j["net_interfaces"].is_array());
        REQUIRE(j["net_interfaces"].empty());
        REQUIRE(j["ports"].is_array());
        REQUIRE(j["ports"].empty());
    }
}

TEST_CASE("GLM Coding Plan usage serialization", "[json][glm]")
{
    GlmUsage glm;
    glm.available = true;
    glm.five_hour_used_percent = 40.5;
    glm.reset_date = static_cast<std::time_t>(1784700000);
    glm.weekly_used_percent = 52.0;
    glm.accumulated_tokens = 12500000;
    glm.accumulated_calls = 1234;
    glm.plan_level = "pro";
    glm.platform = "Z.AI";
    glm.fetch_state = GlmFetchState::Success;

    const json j = sys_mon::toJson(glm);

    REQUIRE(j["available"] == true);
    REQUIRE(j["five_hour_used_percent"].get<double>() == Catch::Approx(40.5));
    REQUIRE(j["reset_date"] == "2026-07-22T06:00:00Z");
    REQUIRE(j["weekly_used_percent"].get<double>() == Catch::Approx(52.0));
    REQUIRE(j["accumulated_tokens"] == 12500000);
    REQUIRE(j["accumulated_calls"] == 1234);
    REQUIRE(j["plan_level"] == "pro");
    REQUIRE(j["platform"] == "Z.AI");
    REQUIRE(j["fetch_state"] == "success");
    REQUIRE_FALSE(j.contains("token"));
    REQUIRE_FALSE(j.contains("auth_path"));
}

TEST_CASE("Kimi Coding usage serialization", "[json][kimi]")
{
    KimiUsage kimi;
    kimi.available = true;
    kimi.weekly_used_percent = 100.0;
    kimi.weekly_reset_date = static_cast<std::time_t>(1784700000);
    kimi.five_hour_used_percent = 25.0;
    kimi.five_hour_reset_date = static_cast<std::time_t>(1784707200);
    kimi.extra_used_cents = 2121;
    kimi.monthly_limit_cents = 5000;
    kimi.balance_cents = 2879;
    kimi.currency = "CNY";
    kimi.fetch_state = KimiFetchState::Success;

    const json j = sys_mon::toJson(kimi);

    REQUIRE(j["available"] == true);
    REQUIRE(j["weekly_used_percent"].get<double>() == Catch::Approx(100.0));
    REQUIRE(j["weekly_reset_date"] == "2026-07-22T06:00:00Z");
    REQUIRE(j["five_hour_used_percent"].get<double>() == Catch::Approx(25.0));
    REQUIRE(j["extra_used_cents"] == 2121);
    REQUIRE(j["monthly_limit_cents"] == 5000);
    REQUIRE(j["balance_cents"] == 2879);
    REQUIRE(j["currency"] == "CNY");
    REQUIRE(j["fetch_state"] == "success");
    REQUIRE_FALSE(j.contains("access_token"));
    REQUIRE_FALSE(j.contains("refresh_token"));
    REQUIRE_FALSE(j.contains("credentials_path"));
}
