#pragma once
#include "platform/platform_collector.hpp"
#include <memory>

namespace sys_mon::cli {

int runTUI(std::unique_ptr<PlatformCollector> collector, int interval_sec);

} // namespace sys_mon::cli
