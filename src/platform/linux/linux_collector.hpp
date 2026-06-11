#pragma once
#include "platform/platform_collector.hpp"
#include <string>
#include <memory>
#include <vector>
#include <unordered_map>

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

    // Previous sample for delta-based CPU% calculation
    struct ProcSample {
        uint64_t total_ticks;   // utime + stime
        uint64_t system_ticks;  // total from /proc/stat
    };
    std::unordered_map<pid_t, ProcSample> prev_samples_;
    uint64_t prev_system_ticks_ = 0;

    // Previous CPU ticks for system-wide utilization
    uint64_t prev_cpu_total_ = 0;
    uint64_t prev_cpu_idle_ = 0;

    void loadPrevSamples();
    void savePrevSamples() const;

    std::vector<ProcessInfo> collectTopProcesses(int top_n = 10);
    std::vector<GPUStatus> collectGPUStatus();
    void collectGPUStatic(std::vector<GPUInfo>& gpus);
};

} // namespace sys_mon
