#include "snapshot_store.hpp"

#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>

TEST_CASE("Codex refresh failure retains the last successful usage", "[codex]") {
    const auto suffix =
        std::chrono::steady_clock::now().time_since_epoch().count();
    const auto directory = std::filesystem::temp_directory_path() /
        ("sys-mon-codex-store-" + std::to_string(suffix));
    const auto path = directory / "usage.json";
    codex_usage::SnapshotStore store(path);

    codex_usage::UsageSnapshot usage;
    usage.remaining_percent = 82;
    usage.window_minutes = 10080;
    codex_usage::SnapshotFetchResult success;
    success.snapshot = usage;
    success.fetched_at = std::chrono::system_clock::now();
    store.apply(std::move(success), std::chrono::system_clock::now());

    codex_usage::SnapshotFetchResult failure;
    failure.error = "handshake timed out";
    failure.fetched_at = std::chrono::system_clock::now();
    store.apply(std::move(failure), std::chrono::system_clock::now());

    const auto failed = store.snapshot();
    REQUIRE(failed.state == codex_usage::FetchState::kFailed);
    REQUIRE(failed.last_error == "handshake timed out");
    REQUIRE(failed.last_snapshot.has_value());
    REQUIRE(failed.last_snapshot->remaining_percent == 82);
    REQUIRE(failed.last_snapshot->window_minutes == 10080);
    std::filesystem::remove_all(directory);
}

TEST_CASE("Codex sanitized cache survives restart and rejects malformed data",
          "[codex]") {
    const auto suffix =
        std::chrono::steady_clock::now().time_since_epoch().count();
    const auto directory = std::filesystem::temp_directory_path() /
        ("sys-mon-codex-cache-" + std::to_string(suffix));
    const auto path = directory / "usage.json";

    codex_usage::UsageSnapshot usage;
    usage.remaining_percent = 68;
    usage.reset_date = static_cast<std::time_t>(1784966400);
    usage.plan_type = "prolite";
    codex_usage::save_cached_usage(usage, path);

    codex_usage::SnapshotStore restored_store(path);
    const auto restored = restored_store.snapshot();
    REQUIRE(restored.last_snapshot.has_value());
    REQUIRE(restored.last_snapshot->remaining_percent == 68);
    REQUIRE(restored.last_snapshot->reset_date ==
            static_cast<std::time_t>(1784966400));
    REQUIRE(restored.last_snapshot->plan_type == "prolite");

    std::ifstream input(path, std::ios::binary);
    std::ostringstream contents;
    contents << input.rdbuf();
    REQUIRE(contents.str().find("token") == std::string::npos);
    REQUIRE(contents.str().find("credentials") == std::string::npos);

    {
        std::ofstream output(path, std::ios::binary | std::ios::trunc);
        output << R"({"version":1,"usage":{"remaining_percent":200}})";
    }
    REQUIRE_FALSE(codex_usage::load_cached_usage(path).has_value());
    std::filesystem::remove_all(directory);
}
