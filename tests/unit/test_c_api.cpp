#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <nlohmann/json.hpp>

extern "C" {
#include <sys_mon/sys_mon.h>
}

TEST_CASE("C API create and destroy", "[c_api]") {
    auto* ctx = sys_mon_create();
    REQUIRE(ctx != nullptr);
    sys_mon_destroy(ctx);
}

TEST_CASE("C API destroy nullptr is safe", "[c_api]") {
    sys_mon_destroy(nullptr);
    // Should not crash
}

TEST_CASE("C API collect_all returns success", "[c_api]") {
    auto* ctx = sys_mon_create();
    REQUIRE(ctx != nullptr);

    int result = sys_mon_collect_all(ctx);
    REQUIRE(result == 0);

    sys_mon_destroy(ctx);
}

TEST_CASE("C API get_json returns valid JSON", "[c_api]") {
    auto* ctx = sys_mon_create();
    sys_mon_collect_all(ctx);

    char* json = sys_mon_get_json(ctx);
    REQUIRE(json != nullptr);

    // Parse as JSON to verify validity
    nlohmann::json j = nlohmann::json::parse(json);
    REQUIRE(j.is_object());
    REQUIRE(j.contains("glm_coding_plan"));
    REQUIRE_FALSE(j["glm_coding_plan"].contains("token"));
    REQUIRE_FALSE(j["glm_coding_plan"].contains("auth_path"));
    REQUIRE(j.contains("kimi_coding"));
    REQUIRE_FALSE(j["kimi_coding"].contains("access_token"));
    REQUIRE_FALSE(j["kimi_coding"].contains("refresh_token"));
    REQUIRE_FALSE(j["kimi_coding"].contains("credentials_path"));

    std::free(json);
    sys_mon_destroy(ctx);
}

TEST_CASE("C API last_error empty after success", "[c_api]") {
    auto* ctx = sys_mon_create();
    sys_mon_collect_all(ctx);

    const char* err = sys_mon_last_error();
    REQUIRE(err != nullptr);
    REQUIRE(std::strlen(err) == 0);

    sys_mon_destroy(ctx);
}

TEST_CASE("C API individual collection", "[c_api]") {
    auto* ctx = sys_mon_create();

    REQUIRE(sys_mon_collect_static(ctx) == 0);
    char* json_static = sys_mon_get_static_json(ctx);
    REQUIRE(json_static != nullptr);
    REQUIRE(nlohmann::json::parse(json_static).is_object());
    std::free(json_static);

    REQUIRE(sys_mon_collect_hw_status(ctx) == 0);
    char* json_hw = sys_mon_get_hw_status_json(ctx);
    REQUIRE(json_hw != nullptr);
    REQUIRE(nlohmann::json::parse(json_hw).is_object());
    std::free(json_hw);

    REQUIRE(sys_mon_collect_system_live(ctx) == 0);
    char* json_sys = sys_mon_get_system_live_json(ctx);
    REQUIRE(json_sys != nullptr);
    REQUIRE(nlohmann::json::parse(json_sys).is_object());
    std::free(json_sys);

    sys_mon_destroy(ctx);
}

TEST_CASE("C API dashboard layout uses shared persisted config", "[c_api][layout]") {
    const auto stamp =
        std::chrono::steady_clock::now().time_since_epoch().count();
    const auto config_home = std::filesystem::temp_directory_path() /
        ("sys-mon-c-api-layout-" + std::to_string(stamp));
    const char* previous = std::getenv("XDG_CONFIG_HOME");
    const std::string previous_value = previous == nullptr ? "" : previous;
    REQUIRE(setenv("XDG_CONFIG_HOME", config_home.c_str(), 1) == 0);

    char* initial = sys_mon_get_dashboard_layout_json();
    REQUIRE(initial != nullptr);
    auto layout = nlohmann::json::parse(initial);
    std::free(initial);
    REQUIRE(layout["column_count"] == 2);

    layout["column_count"] = 3;
    const std::string body = layout.dump();
    REQUIRE(sys_mon_save_dashboard_layout_json(body.c_str()) == 0);
    char* saved = sys_mon_get_dashboard_layout_json();
    REQUIRE(saved != nullptr);
    REQUIRE(nlohmann::json::parse(saved)["column_count"] == 3);
    std::free(saved);

    REQUIRE(sys_mon_reset_dashboard_layout() == 0);
    char* reset = sys_mon_get_dashboard_layout_json();
    REQUIRE(reset != nullptr);
    REQUIRE(nlohmann::json::parse(reset)["column_count"] == 2);
    std::free(reset);
    REQUIRE(sys_mon_save_dashboard_layout_json(nullptr) == -1);

    if (previous == nullptr) {
        unsetenv("XDG_CONFIG_HOME");
    } else {
        setenv("XDG_CONFIG_HOME", previous_value.c_str(), 1);
    }
    std::filesystem::remove_all(config_home);
}
