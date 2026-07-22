#include "sys_mon/dashboard_layout.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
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
    REQUIRE(config.layouts.at(3).at(1) ==
            std::vector<std::string>{"codex", "glm", "kimi"});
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
    sys_mon::saveDashboardLayout(config, path);

    const auto loaded = sys_mon::loadDashboardLayout(path);
    REQUIRE(loaded.column_count == 3);
    REQUIRE(loaded.layouts.at(3).at(0).front() == "kimi");

    {
        std::ofstream invalid(path, std::ios::trunc);
        invalid << "not-json";
    }
    REQUIRE(sys_mon::loadDashboardLayout(path).column_count == 2);

    sys_mon::resetDashboardLayout(path);
    REQUIRE(sys_mon::loadDashboardLayout(path).column_count == 2);
    std::filesystem::remove_all(directory);
}
