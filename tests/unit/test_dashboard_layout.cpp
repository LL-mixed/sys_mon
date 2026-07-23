#include "sys_mon/dashboard_layout.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>

namespace {

void requireComplete(const sys_mon::DashboardColumns& columns,
                     std::size_t expected_columns) {
    REQUIRE(columns.size() == expected_columns);
    std::set<std::string> cards;
    for (const auto& column : columns) {
        cards.insert(column.begin(), column.end());
    }
    REQUIRE(cards.size() == sys_mon::dashboardCardIds().size());
    for (const auto& card : sys_mon::dashboardCardIds()) {
        REQUIRE(cards.count(card) == 1);
    }
}

}  // namespace

TEST_CASE("Dashboard defaults provide complete two and three column layouts",
          "[layout]") {
    const auto config = sys_mon::defaultDashboardLayout();

    REQUIRE(config.column_count == 2);
    requireComplete(config.layouts.at(2), 2);
    requireComplete(config.layouts.at(3), 3);
    REQUIRE(config.heights.at(2).empty());
    REQUIRE(config.heights.at(3).empty());
    REQUIRE(config.hidden_cards.empty());
    REQUIRE(std::find(config.layouts.at(2).at(0).begin(),
                      config.layouts.at(2).at(0).end(),
                      "temperature") != config.layouts.at(2).at(0).end());
    REQUIRE(config.layouts.at(3).at(1) ==
            std::vector<std::string>{"codex", "glm", "kimi"});
}

TEST_CASE("Dashboard card visibility is global and normalized", "[layout]") {
    auto config = sys_mon::parseDashboardLayoutJson(R"({
        "version": 1,
        "column_count": 2,
        "layouts": {"2": [["cpu", "gpu", "disks"], []]},
        "hidden_cards": ["gpu", "unknown", "gpu"]
    })");

    REQUIRE(config.version == 2);
    REQUIRE(config.hidden_cards == sys_mon::DashboardHiddenCards{"gpu"});
    const auto& migrated = config.layouts.at(2).at(0);
    const auto gpu = std::find(migrated.begin(), migrated.end(), "gpu");
    REQUIRE(gpu != migrated.end());
    REQUIRE(std::next(gpu) != migrated.end());
    REQUIRE(*std::next(gpu) == "temperature");

    sys_mon::setDashboardColumnCount(config, 3);
    REQUIRE(config.hidden_cards.count("gpu") == 1);
    sys_mon::setDashboardCardVisible(config, "gpu", true);
    REQUIRE(config.hidden_cards.empty());
    sys_mon::setDashboardCardVisible(config, "temperature", false);
    REQUIRE(config.hidden_cards.count("temperature") == 1);
    REQUIRE_THROWS_AS(
        sys_mon::setDashboardCardVisible(config, "unknown", false),
        std::invalid_argument);
}

TEST_CASE("Dashboard card heights normalize known cards and safe bounds",
          "[layout]") {
    const auto config = sys_mon::parseDashboardLayoutJson(R"({
        "column_count": 3,
        "heights": {
            "2": {"kimi": 20, "unknown": 400},
            "3": {"kimi": 320, "codex": 5000, "glm": "tall"}
        }
    })");

    REQUIRE(config.heights.at(2).at("kimi") ==
            sys_mon::kDashboardCardMinHeight);
    REQUIRE(config.heights.at(2).count("unknown") == 0);
    REQUIRE(config.heights.at(3).at("kimi") == 320);
    REQUIRE(config.heights.at(3).at("codex") ==
            sys_mon::kDashboardCardMaxHeight);
    REQUIRE(config.heights.at(3).count("glm") == 0);
}

TEST_CASE("Dashboard layout parsing removes invalid and duplicate cards",
          "[layout]") {
    const auto config = sys_mon::parseDashboardLayoutJson(R"({
        "version": 1,
        "column_count": 3,
        "layouts": {
            "3": [["kimi", "unknown", "kimi"], ["cpu"], []]
        }
    })");

    REQUIRE(config.column_count == 3);
    REQUIRE(config.layouts.at(3).at(0).front() == "kimi");
    REQUIRE(config.layouts.at(3).at(1).front() == "cpu");
    requireComplete(config.layouts.at(3), 3);
    requireComplete(config.layouts.at(2), 2);
}

TEST_CASE("Dashboard column switching preserves independent arrangements",
          "[layout]") {
    auto config = sys_mon::defaultDashboardLayout();
    sys_mon::moveDashboardCard(config, "kimi", 1, 0);
    REQUIRE(config.layouts.at(2).at(1).front() == "kimi");

    sys_mon::setDashboardColumnCount(config, 3);
    sys_mon::moveDashboardCard(config, "cpu", 2, 1);
    REQUIRE(config.layouts.at(3).at(2).at(1) == "cpu");

    sys_mon::setDashboardColumnCount(config, 2);
    REQUIRE(config.layouts.at(2).at(1).front() == "kimi");
    REQUIRE_THROWS_AS(sys_mon::setDashboardColumnCount(config, 4),
                      std::invalid_argument);
}

TEST_CASE("Dashboard card heights remain independent by column mode",
          "[layout]") {
    auto config = sys_mon::defaultDashboardLayout();
    sys_mon::setDashboardCardHeight(config, "kimi", 280);
    REQUIRE(config.heights.at(2).at("kimi") == 280);

    sys_mon::setDashboardColumnCount(config, 3);
    sys_mon::setDashboardCardHeight(config, "kimi", 360);
    REQUIRE(config.heights.at(3).at("kimi") == 360);

    sys_mon::clearDashboardCardHeight(config, "kimi");
    REQUIRE(config.heights.at(3).count("kimi") == 0);
    REQUIRE(config.heights.at(2).at("kimi") == 280);
    REQUIRE_THROWS_AS(
        sys_mon::setDashboardCardHeight(config, "unknown", 300),
        std::invalid_argument);
    REQUIRE_THROWS_AS(sys_mon::setDashboardCardHeight(config, "kimi", 20),
                      std::invalid_argument);
}

TEST_CASE("Dashboard layout persists and missing config uses defaults",
          "[layout]") {
    const auto stamp =
        std::chrono::steady_clock::now().time_since_epoch().count();
    const auto directory = std::filesystem::temp_directory_path() /
        ("sys-mon-layout-test-" + std::to_string(stamp));
    const auto path = directory / "layout.json";

    const auto missing = sys_mon::loadDashboardLayout(path);
    REQUIRE(missing.column_count == 2);

    auto config = sys_mon::defaultDashboardLayout();
    sys_mon::setDashboardColumnCount(config, 3);
    sys_mon::moveDashboardCard(config, "kimi", 0, 0);
    sys_mon::setDashboardCardHeight(config, "kimi", 340);
    sys_mon::setDashboardCardVisible(config, "gpu", false);
    sys_mon::saveDashboardLayout(config, path);

    const auto loaded = sys_mon::loadDashboardLayout(path);
    REQUIRE(loaded.column_count == 3);
    REQUIRE(loaded.layouts.at(3).at(0).front() == "kimi");
    REQUIRE(loaded.heights.at(3).at("kimi") == 340);
    REQUIRE(loaded.hidden_cards.count("gpu") == 1);

    {
        std::ofstream invalid(path, std::ios::trunc);
        invalid << "not-json";
    }
    REQUIRE(sys_mon::loadDashboardLayout(path).column_count == 2);

    sys_mon::resetDashboardLayout(path);
    REQUIRE(sys_mon::loadDashboardLayout(path).column_count == 2);
    std::filesystem::remove_all(directory);
}
