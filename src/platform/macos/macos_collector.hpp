#pragma once
#include "platform/platform_collector.hpp"
#include <string>
#include <unordered_map>
#include <cstdint>
#include <sys/types.h>

namespace sys_mon {

class MacOSCollector : public PlatformCollector {
public:
    MacOSCollector() = default;
    ~MacOSCollector() override = default;

    HardwareStatic  collectHardwareStatic() override;
    HardwareStatus  collectHardwareStatus() override;
    SystemLive      collectSystemLive() override;

private:
    struct ProcSample {
        uint64_t total_ns;
        uint64_t wall_ns;
    };
    std::unordered_map<pid_t, ProcSample> prev_samples_;
    uint64_t prev_wall_ns_ = 0;
    uint32_t num_cpus_ = 0;

    // Previous CPU ticks for system-wide utilization
    uint64_t prev_cpu_total_ticks_ = 0;
    uint64_t prev_cpu_idle_ticks_ = 0;

    // Cached from collectHardwareStatic() to avoid system_profiler in hot path
    std::string cached_gpu_model_;
    bool is_intel_ = false;

    void loadPrevSamples();
    void savePrevSamples() const;

    std::vector<ProcessInfo> collectTopProcesses(int top_n = 10);
};

} // namespace sys_mon
