#pragma once
#include "platform/platform_collector.hpp"
#include <string>
#include <memory>
#include <vector>

namespace sys_mon {

class LinuxCollector : public PlatformCollector {
public:
    LinuxCollector();
    explicit LinuxCollector(const std::string& fake_sys_path);
    ~LinuxCollector() override = default;

    HardwareStatic  collectHardwareStatic() override;
    HardwareStatus  collectHardwareStatus() override;
    SystemLive      collectSystemLive() override;

private:
    std::string sys_path_;
    std::vector<ProcessInfo> collectTopProcesses(int top_n = 10);
    std::vector<GPUStatus> collectGPUStatus();
    void collectGPUStatic(std::vector<GPUInfo>& gpus);
};

} // namespace sys_mon
