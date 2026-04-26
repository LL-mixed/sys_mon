#include "sys_mon/sys_mon.h"
#include "sys_mon/monitor.hpp"
#include "platform/platform_collector.hpp"
#include "sys_mon/json_serialize.hpp"
#include <nlohmann/json.hpp>
#include <cstring>
#include <cstdlib>

struct sys_mon_ctx {
    sys_mon::Monitor monitor;
};

static thread_local std::string tl_last_error;

namespace sys_mon {

struct Monitor::Impl {
    std::unique_ptr<PlatformCollector> collector;
    HardwareStatic hw_static;
    HardwareStatus hw_status;
    SystemLive system_live;
    bool static_cached = false;
    std::string last_error;
};

Monitor::Monitor() : impl_(std::make_unique<Impl>()) {
    impl_->collector = createPlatformCollector();
}

Monitor::~Monitor() = default;

bool Monitor::collectStatic() {
    try {
        impl_->hw_static = impl_->collector->collectHardwareStatic();
        impl_->static_cached = true;
        impl_->last_error.clear();
        return true;
    } catch (const std::exception& e) {
        impl_->last_error = e.what();
        return false;
    }
}

bool Monitor::collectHardwareStatus() {
    try {
        impl_->hw_status = impl_->collector->collectHardwareStatus();
        impl_->last_error.clear();
        return true;
    } catch (const std::exception& e) {
        impl_->last_error = e.what();
        return false;
    }
}

bool Monitor::collectSystemLive() {
    try {
        impl_->system_live = impl_->collector->collectSystemLive();
        impl_->last_error.clear();
        return true;
    } catch (const std::exception& e) {
        impl_->last_error = e.what();
        return false;
    }
}

bool Monitor::collectAll() {
    bool ok = true;
    if (!collectStatic()) ok = false;
    if (!collectHardwareStatus()) ok = false;
    if (!collectSystemLive()) ok = false;
    return ok;
}

std::string Monitor::toJson() const {
    nlohmann::json combined = nlohmann::json::object();
    combined["hardware_static"] = sys_mon::toJson(impl_->hw_static);
    combined["hardware_status"] = sys_mon::toJson(impl_->hw_status);
    combined["system_live"] = sys_mon::toJson(impl_->system_live);
    return combined.dump(2);
}

HardwareStatic Monitor::staticInfo() const { return impl_->hw_static; }
HardwareStatus Monitor::hwStatus() const { return impl_->hw_status; }
SystemLive     Monitor::systemLive() const { return impl_->system_live; }
std::string    Monitor::lastError() const { return impl_->last_error; }

} // namespace sys_mon

// === C API implementation ===

sys_mon_ctx* sys_mon_create(void) {
    try {
        return new sys_mon_ctx();
    } catch (...) {
        return nullptr;
    }
}

void sys_mon_destroy(sys_mon_ctx* ctx) {
    delete ctx;
}

int sys_mon_collect_static(sys_mon_ctx* ctx) {
    if (!ctx) return -1;
    return ctx->monitor.collectStatic() ? 0 : 1;
}

int sys_mon_collect_hw_status(sys_mon_ctx* ctx) {
    if (!ctx) return -1;
    return ctx->monitor.collectHardwareStatus() ? 0 : 1;
}

int sys_mon_collect_system_live(sys_mon_ctx* ctx) {
    if (!ctx) return -1;
    return ctx->monitor.collectSystemLive() ? 0 : 1;
}

int sys_mon_collect_all(sys_mon_ctx* ctx) {
    if (!ctx) return -1;
    return ctx->monitor.collectAll() ? 0 : 1;
}

char* sys_mon_get_json(sys_mon_ctx* ctx) {
    if (!ctx) return nullptr;
    std::string json = ctx->monitor.toJson();
    return strdup(json.c_str());
}

char* sys_mon_get_static_json(sys_mon_ctx* ctx) {
    if (!ctx) return nullptr;
    std::string json = sys_mon::toJson(ctx->monitor.staticInfo()).dump();
    return strdup(json.c_str());
}

char* sys_mon_get_hw_status_json(sys_mon_ctx* ctx) {
    if (!ctx) return nullptr;
    std::string json = sys_mon::toJson(ctx->monitor.hwStatus()).dump();
    return strdup(json.c_str());
}

char* sys_mon_get_system_live_json(sys_mon_ctx* ctx) {
    if (!ctx) return nullptr;
    std::string json = sys_mon::toJson(ctx->monitor.systemLive()).dump();
    return strdup(json.c_str());
}

const char* sys_mon_last_error(void) {
    return tl_last_error.c_str();
}
