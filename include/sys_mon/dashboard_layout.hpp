#pragma once

#include <cstddef>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace sys_mon {

using DashboardColumns = std::vector<std::vector<std::string>>;
using DashboardHeights = std::map<std::string, int>;
using DashboardHiddenCards = std::set<std::string>;

inline constexpr int kDashboardCardMinHeight = 52;
inline constexpr int kDashboardCardMaxHeight = 1600;

struct DashboardLayoutConfig {
    int version = 2;
    int column_count = 2;
    std::map<int, DashboardColumns> layouts;
    std::map<int, DashboardHeights> heights;
    DashboardHiddenCards hidden_cards;
};

const std::vector<std::string>& dashboardCardIds();
DashboardLayoutConfig defaultDashboardLayout();
DashboardLayoutConfig normalizeDashboardLayout(
    const DashboardLayoutConfig& config);

DashboardLayoutConfig parseDashboardLayoutJson(const std::string& body);
std::string dashboardLayoutToJson(const DashboardLayoutConfig& config,
                                  int indent = 2);

std::filesystem::path defaultDashboardLayoutPath();
DashboardLayoutConfig loadDashboardLayout(
    std::optional<std::filesystem::path> path = std::nullopt);
void saveDashboardLayout(
    const DashboardLayoutConfig& config,
    std::optional<std::filesystem::path> path = std::nullopt);
void resetDashboardLayout(
    std::optional<std::filesystem::path> path = std::nullopt);

void setDashboardColumnCount(DashboardLayoutConfig& config, int column_count);
void moveDashboardCard(DashboardLayoutConfig& config,
                       const std::string& card_id,
                       std::size_t target_column,
                       std::size_t target_index);
void setDashboardCardHeight(DashboardLayoutConfig& config,
                            const std::string& card_id,
                            int height);
void clearDashboardCardHeight(DashboardLayoutConfig& config,
                              const std::string& card_id);
void setDashboardCardVisible(DashboardLayoutConfig& config,
                             const std::string& card_id,
                             bool visible);

}  // namespace sys_mon
