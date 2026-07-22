#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <cstring>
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
