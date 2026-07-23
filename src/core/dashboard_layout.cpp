#include "sys_mon/dashboard_layout.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <set>
#include <sstream>
#include <stdexcept>

namespace sys_mon {

namespace {

constexpr int kLayoutVersion = 2;

const std::vector<std::string> kCardIds = {
    "cpu", "memory", "gpu", "temperature", "disks", "battery", "fans",
    "codex", "glm", "kimi", "load", "processes", "network", "ports",
};

DashboardColumns defaultColumns(int column_count) {
    if (column_count == 2) {
        return {
            {"cpu", "memory", "gpu", "temperature", "disks", "battery",
             "fans", "codex", "glm", "kimi"},
            {"load", "processes", "network", "ports"},
        };
    }
    if (column_count == 3) {
        return {
            {"cpu", "memory", "gpu", "temperature", "disks", "battery",
             "fans"},
            {"codex", "glm", "kimi"},
            {"load", "processes", "network", "ports"},
        };
    }
    throw std::invalid_argument("dashboard column count must be 2 or 3");
}

bool isKnownCard(const std::string& card_id) {
    return std::find(kCardIds.begin(), kCardIds.end(), card_id) != kCardIds.end();
}

DashboardColumns normalizeColumns(const DashboardColumns& input,
                                  int column_count) {
    DashboardColumns output(static_cast<std::size_t>(column_count));
    std::set<std::string> seen;
    const std::size_t input_count = std::min(
        input.size(), static_cast<std::size_t>(column_count));
    for (std::size_t column = 0; column < input_count; ++column) {
        for (const auto& card_id : input[column]) {
            if (isKnownCard(card_id) && seen.insert(card_id).second) {
                output[column].push_back(card_id);
            }
        }
    }

    if (seen.count("temperature") == 0) {
        for (auto& column : output) {
            const auto gpu = std::find(column.begin(), column.end(), "gpu");
            if (gpu != column.end()) {
                column.insert(std::next(gpu), "temperature");
                seen.insert("temperature");
                break;
            }
        }
    }

    const auto defaults = defaultColumns(column_count);
    for (std::size_t column = 0; column < defaults.size(); ++column) {
        for (const auto& card_id : defaults[column]) {
            if (seen.insert(card_id).second) {
                output[column].push_back(card_id);
            }
        }
    }
    return output;
}

DashboardHeights normalizeHeights(const DashboardHeights& input) {
    DashboardHeights output;
    for (const auto& [card_id, height] : input) {
        if (isKnownCard(card_id)) {
            output[card_id] = std::clamp(
                height, kDashboardCardMinHeight, kDashboardCardMaxHeight);
        }
    }
    return output;
}

DashboardHiddenCards normalizeHiddenCards(const DashboardHiddenCards& input) {
    DashboardHiddenCards output;
    for (const auto& card_id : input) {
        if (isKnownCard(card_id)) {
            output.insert(card_id);
        }
    }
    return output;
}

std::filesystem::path resolvePath(
    const std::optional<std::filesystem::path>& path) {
    return path.value_or(defaultDashboardLayoutPath());
}

}  // namespace

const std::vector<std::string>& dashboardCardIds() {
    return kCardIds;
}

DashboardLayoutConfig defaultDashboardLayout() {
    DashboardLayoutConfig config;
    config.version = kLayoutVersion;
    config.column_count = 2;
    config.layouts.emplace(2, defaultColumns(2));
    config.layouts.emplace(3, defaultColumns(3));
    config.heights.emplace(2, DashboardHeights{});
    config.heights.emplace(3, DashboardHeights{});
    return config;
}

DashboardLayoutConfig normalizeDashboardLayout(
    const DashboardLayoutConfig& config) {
    DashboardLayoutConfig output = defaultDashboardLayout();
    output.column_count = config.column_count == 3 ? 3 : 2;
    for (const int count : {2, 3}) {
        const auto found = config.layouts.find(count);
        if (found != config.layouts.end()) {
            output.layouts[count] = normalizeColumns(found->second, count);
        }
        const auto heights = config.heights.find(count);
        if (heights != config.heights.end()) {
            output.heights[count] = normalizeHeights(heights->second);
        }
    }
    output.hidden_cards = normalizeHiddenCards(config.hidden_cards);
    return output;
}

DashboardLayoutConfig parseDashboardLayoutJson(const std::string& body) {
    const auto root = nlohmann::json::parse(body);
    if (!root.is_object()) {
        throw std::runtime_error("dashboard layout must be a JSON object");
    }

    DashboardLayoutConfig config;
    if (root.contains("column_count") && root.at("column_count").is_number_integer()) {
        config.column_count = root.at("column_count").get<int>();
    }
    if (root.contains("layouts") && root.at("layouts").is_object()) {
        for (const int count : {2, 3}) {
            const std::string key = std::to_string(count);
            if (!root.at("layouts").contains(key) ||
                !root.at("layouts").at(key).is_array()) {
                continue;
            }
            DashboardColumns columns;
            for (const auto& column : root.at("layouts").at(key)) {
                std::vector<std::string> cards;
                if (column.is_array()) {
                    for (const auto& card : column) {
                        if (card.is_string()) {
                            cards.push_back(card.get<std::string>());
                        }
                    }
                }
                columns.push_back(std::move(cards));
            }
            config.layouts.emplace(count, std::move(columns));
        }
    }
    if (root.contains("heights") && root.at("heights").is_object()) {
        for (const int count : {2, 3}) {
            const std::string key = std::to_string(count);
            if (!root.at("heights").contains(key) ||
                !root.at("heights").at(key).is_object()) {
                continue;
            }
            DashboardHeights heights;
            for (const auto& [card_id, height] :
                 root.at("heights").at(key).items()) {
                if (height.is_number_integer()) {
                    heights[card_id] = height.get<int>();
                }
            }
            config.heights.emplace(count, std::move(heights));
        }
    }
    if (root.contains("hidden_cards") && root.at("hidden_cards").is_array()) {
        for (const auto& card : root.at("hidden_cards")) {
            if (card.is_string()) {
                config.hidden_cards.insert(card.get<std::string>());
            }
        }
    }
    return normalizeDashboardLayout(config);
}

std::string dashboardLayoutToJson(const DashboardLayoutConfig& config,
                                  int indent) {
    const auto normalized = normalizeDashboardLayout(config);
    nlohmann::json root;
    root["version"] = kLayoutVersion;
    root["column_count"] = normalized.column_count;
    root["layouts"] = nlohmann::json::object();
    root["heights"] = nlohmann::json::object();
    root["hidden_cards"] = normalized.hidden_cards;
    for (const int count : {2, 3}) {
        root["layouts"][std::to_string(count)] = normalized.layouts.at(count);
        root["heights"][std::to_string(count)] = normalized.heights.at(count);
    }
    return root.dump(indent);
}

std::filesystem::path defaultDashboardLayoutPath() {
    if (const char* xdg = std::getenv("XDG_CONFIG_HOME");
        xdg != nullptr && xdg[0] != '\0') {
        return std::filesystem::path(xdg) / "sys_mon" / "layout.json";
    }
    if (const char* home = std::getenv("HOME");
        home != nullptr && home[0] != '\0') {
        return std::filesystem::path(home) / ".config" / "sys_mon" /
               "layout.json";
    }
    throw std::runtime_error("cannot resolve dashboard layout config directory");
}

DashboardLayoutConfig loadDashboardLayout(
    std::optional<std::filesystem::path> path) {
    std::filesystem::path resolved;
    try {
        resolved = resolvePath(path);
    } catch (const std::exception&) {
        return defaultDashboardLayout();
    }
    std::ifstream input(resolved, std::ios::binary);
    if (!input.is_open()) {
        return defaultDashboardLayout();
    }
    std::ostringstream buffer;
    buffer << input.rdbuf();
    try {
        return parseDashboardLayoutJson(buffer.str());
    } catch (const std::exception&) {
        return defaultDashboardLayout();
    }
}

void saveDashboardLayout(const DashboardLayoutConfig& config,
                         std::optional<std::filesystem::path> path) {
    const auto resolved = resolvePath(path);
    std::error_code error;
    std::filesystem::create_directories(resolved.parent_path(), error);
    if (error) {
        throw std::runtime_error("failed to create dashboard layout directory");
    }

    const auto suffix = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto temporary = resolved.string() + ".tmp." + std::to_string(suffix);
    try {
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        if (!output.is_open()) {
            throw std::runtime_error("failed to write dashboard layout");
        }
        output << dashboardLayoutToJson(config) << '\n';
        if (!output.good()) {
            throw std::runtime_error("failed to write dashboard layout");
        }
    } catch (const std::exception&) {
        std::filesystem::remove(temporary);
        throw;
    }

    std::filesystem::rename(temporary, resolved, error);
    if (error) {
        std::filesystem::remove(temporary);
        throw std::runtime_error("failed to replace dashboard layout");
    }
}

void resetDashboardLayout(std::optional<std::filesystem::path> path) {
    saveDashboardLayout(defaultDashboardLayout(), std::move(path));
}

void setDashboardColumnCount(DashboardLayoutConfig& config, int column_count) {
    if (column_count != 2 && column_count != 3) {
        throw std::invalid_argument("dashboard column count must be 2 or 3");
    }
    config = normalizeDashboardLayout(config);
    config.column_count = column_count;
}

void moveDashboardCard(DashboardLayoutConfig& config,
                       const std::string& card_id,
                       std::size_t target_column,
                       std::size_t target_index) {
    if (!isKnownCard(card_id)) {
        throw std::invalid_argument("unknown dashboard card: " + card_id);
    }
    config = normalizeDashboardLayout(config);
    auto& columns = config.layouts.at(config.column_count);
    if (target_column >= columns.size()) {
        throw std::invalid_argument("dashboard target column is out of range");
    }

    for (auto& column : columns) {
        column.erase(std::remove(column.begin(), column.end(), card_id),
                     column.end());
    }
    auto& destination = columns[target_column];
    const auto offset = std::min(target_index, destination.size());
    destination.insert(destination.begin() + static_cast<std::ptrdiff_t>(offset),
                       card_id);
}

void setDashboardCardHeight(DashboardLayoutConfig& config,
                            const std::string& card_id,
                            int height) {
    if (!isKnownCard(card_id)) {
        throw std::invalid_argument("unknown dashboard card: " + card_id);
    }
    if (height < kDashboardCardMinHeight ||
        height > kDashboardCardMaxHeight) {
        throw std::invalid_argument("dashboard card height must be between " +
                                    std::to_string(kDashboardCardMinHeight) +
                                    " and " +
                                    std::to_string(kDashboardCardMaxHeight));
    }
    config = normalizeDashboardLayout(config);
    config.heights.at(config.column_count)[card_id] = height;
}

void clearDashboardCardHeight(DashboardLayoutConfig& config,
                              const std::string& card_id) {
    if (!isKnownCard(card_id)) {
        throw std::invalid_argument("unknown dashboard card: " + card_id);
    }
    config = normalizeDashboardLayout(config);
    config.heights.at(config.column_count).erase(card_id);
}

void setDashboardCardVisible(DashboardLayoutConfig& config,
                             const std::string& card_id,
                             bool visible) {
    if (!isKnownCard(card_id)) {
        throw std::invalid_argument("unknown dashboard card: " + card_id);
    }
    config = normalizeDashboardLayout(config);
    if (visible) {
        config.hidden_cards.erase(card_id);
    } else {
        config.hidden_cards.insert(card_id);
    }
}

}  // namespace sys_mon
