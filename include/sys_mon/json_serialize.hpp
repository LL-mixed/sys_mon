#pragma once
#include <sys_mon/data_types.hpp>
#include <nlohmann/json.hpp>

namespace sys_mon {

nlohmann::json toJson(const HardwareStatic& hw);
nlohmann::json toJson(const HardwareStatus& status);
nlohmann::json toJson(const SystemLive& live);
nlohmann::json toJson(const CodexUsage& codex);
nlohmann::json toJson(const GlmUsage& glm);
nlohmann::json toJson(const KimiUsage& kimi);

} // namespace sys_mon
