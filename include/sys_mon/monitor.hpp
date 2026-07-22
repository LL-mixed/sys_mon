#pragma once
#include "sys_mon/data_types.hpp"
#include <memory>
#include <string>

namespace sys_mon {

class Monitor {
public:
    Monitor();
    ~Monitor();

    bool collectStatic();
    bool collectHardwareStatus();
    bool collectSystemLive();
    bool collectAll();

    std::string    toJson() const;
    HardwareStatic staticInfo() const;
    HardwareStatus hwStatus() const;
    SystemLive     systemLive() const;
    CodexUsage     codexUsage() const;
    GlmUsage       glmUsage() const;
    KimiUsage      kimiUsage() const;

    std::string lastError() const;

    Monitor(const Monitor&) = delete;
    Monitor& operator=(const Monitor&) = delete;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace sys_mon
