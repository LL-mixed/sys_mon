#pragma once
#include "sys_mon/data_types.hpp"
#include <memory>
#include <string>

namespace sys_mon {

class PlatformCollector {
public:
    virtual ~PlatformCollector() = default;
    virtual HardwareStatic  collectHardwareStatic() = 0;
    virtual HardwareStatus  collectHardwareStatus() = 0;
    virtual SystemLive      collectSystemLive() = 0;
};

// Factory: returns platform-appropriate implementation
std::unique_ptr<PlatformCollector> createPlatformCollector();
std::unique_ptr<PlatformCollector> createPlatformCollector(const std::string& fake_sys_path);

} // namespace sys_mon
