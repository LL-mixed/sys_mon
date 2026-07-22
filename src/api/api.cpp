#include "sys_mon/sys_mon.h"
#include "sys_mon/dashboard_layout.hpp"
#include "sys_mon/monitor.hpp"
#include "platform/platform_collector.hpp"
#include "sys_mon/json_serialize.hpp"
#include "composite_snapshot_source.hpp"
#include "codex_options.hpp"
#include "dashboard_common.hpp"
#include "refresh_scheduler.hpp"
#include "snapshot_source.hpp"
#include "snapshot_store.hpp"
#include "usage_snapshot.hpp"
#include "glm_usage.hpp"
#include "kimi_usage.hpp"
#include <nlohmann/json.hpp>
#include <chrono>
#include <cstring>
#include <cstdlib>
#include <memory>

struct sys_mon_ctx {
    sys_mon::Monitor monitor;
};

static thread_local std::string tl_last_error;

namespace sys_mon {

namespace {

// Maps the codex_usage FetchState enum onto the sys_mon render-facing enum.
CodexFetchState toSysMonState(codex_usage::FetchState state) {
    switch (state) {
        case codex_usage::FetchState::kIdle:      return CodexFetchState::Idle;
        case codex_usage::FetchState::kRefreshing:return CodexFetchState::Refreshing;
        case codex_usage::FetchState::kSuccess:   return CodexFetchState::Success;
        case codex_usage::FetchState::kFailed:    return CodexFetchState::Failed;
    }
    return CodexFetchState::Idle;
}

// Flattens the codex_usage StoreSnapshot into the sys_mon CodexUsage struct.
// Pulls the earliest-expiring *available* banked reset so the compact panel can
// surface a single "expires soon" countdown.
CodexUsage toCodexUsage(const codex_usage::StoreSnapshot& store_state) {
    CodexUsage out;
    out.fetch_state = toSysMonState(store_state.state);
    out.last_error = store_state.last_error.value_or("");

    if (!store_state.last_snapshot.has_value()) {
        return out;
    }
    const auto& snap = *store_state.last_snapshot;
    out.available = true;
    out.remaining_percent = snap.remaining_percent;
    out.window_minutes = snap.window_minutes;
    if (snap.reset_date.has_value()) {
        out.reset_date = *snap.reset_date;
    }
    out.plan_type = snap.plan_type;

    if (snap.reset_credits.has_value()) {
        out.banked_count = snap.reset_credits->available_count;
        // Per-credit details (available only) + earliest expiry for the summary.
        std::optional<std::time_t> earliest;
        for (const auto& credit : snap.reset_credits->credits) {
            if (!credit.is_available) continue;
            CodexBankedReset br;
            br.reset_type = credit.reset_type.value_or("");
            br.title = credit.title.value_or("");
            if (credit.expires_at.has_value()) {
                if (auto parsed = codex_usage::dashboard_common::parse_iso8601(*credit.expires_at)) {
                    std::time_t t = std::chrono::system_clock::to_time_t(*parsed);
                    br.expires_at = t;
                    if (!earliest.has_value() || t < *earliest) earliest = t;
                }
            }
            out.banked_resets.push_back(std::move(br));
        }
        out.banked_next_expiry = earliest;
    }
    return out;
}

GlmFetchState toSysMonState(glm_usage::FetchState state) {
    switch (state) {
        case glm_usage::FetchState::kIdle:       return GlmFetchState::Idle;
        case glm_usage::FetchState::kRefreshing: return GlmFetchState::Refreshing;
        case glm_usage::FetchState::kSuccess:    return GlmFetchState::Success;
        case glm_usage::FetchState::kFailed:     return GlmFetchState::Failed;
    }
    return GlmFetchState::Idle;
}

GlmUsage toGlmUsage(const glm_usage::StoreSnapshot& store_state) {
    GlmUsage out;
    out.fetch_state = toSysMonState(store_state.state);
    out.last_error = store_state.last_error;
    if (!store_state.usage.has_value()) {
        return out;
    }

    const auto& usage = *store_state.usage;
    out.available = true;
    out.five_hour_used_percent = usage.five_hour_used_percent;
    out.reset_date = usage.reset_at;
    out.weekly_used_percent = usage.weekly_used_percent;
    out.accumulated_tokens = usage.accumulated_tokens;
    out.accumulated_calls = usage.accumulated_calls;
    if (!usage.plan_level.empty()) {
        out.plan_level = usage.plan_level;
    }
    if (!usage.platform.empty()) {
        out.platform = usage.platform;
    }
    return out;
}

KimiFetchState toSysMonState(kimi_usage::FetchState state) {
    switch (state) {
        case kimi_usage::FetchState::kIdle:       return KimiFetchState::Idle;
        case kimi_usage::FetchState::kRefreshing: return KimiFetchState::Refreshing;
        case kimi_usage::FetchState::kSuccess:    return KimiFetchState::Success;
        case kimi_usage::FetchState::kFailed:     return KimiFetchState::Failed;
    }
    return KimiFetchState::Idle;
}

KimiUsage toKimiUsage(const kimi_usage::StoreSnapshot& store_state) {
    KimiUsage out;
    out.fetch_state = toSysMonState(store_state.state);
    out.last_error = store_state.last_error;
    if (!store_state.usage.has_value()) {
        return out;
    }

    const auto& usage = *store_state.usage;
    out.available = true;
    out.weekly_used_percent = usage.weekly_used_percent;
    out.weekly_reset_date = usage.weekly_reset_at;
    out.five_hour_used_percent = usage.five_hour_used_percent;
    out.five_hour_reset_date = usage.five_hour_reset_at;
    out.extra_used_cents = usage.extra_used_cents;
    out.monthly_limit_cents = usage.monthly_limit_cents;
    out.balance_cents = usage.balance_cents;
    if (!usage.currency.empty()) {
        out.currency = usage.currency;
    }
    return out;
}

} // namespace

struct Monitor::Impl {
    std::unique_ptr<PlatformCollector> collector;
    HardwareStatic hw_static;
    HardwareStatus hw_status;
    SystemLive system_live;
    CodexUsage codex;
    GlmUsage glm;
    KimiUsage kimi;
    bool static_cached = false;
    std::string last_error;

    // Codex usage background pipeline. Proxy, codex path and timeout are
    // resolved the same way the upstream codex-usage CLI does: from
    // $XDG_CONFIG_HOME/codex-usage/config.json (or ~/.config/...) merged with
    // the process environment (HTTP_PROXY/HTTPS_PROXY/ALL_PROXY). Without this,
    // the codex subprocess can't reach OpenAI from behind a proxy.
    codex_usage::CompositeSnapshotSource codex_source{
        codex_usage::resolve_default_options()};
    codex_usage::SnapshotStore codex_store;
    std::unique_ptr<codex_usage::RefreshScheduler> codex_scheduler;
    glm_usage::Monitor glm_monitor;
    kimi_usage::Monitor kimi_monitor;
};

Monitor::Monitor() : impl_(std::make_unique<Impl>()) {
    impl_->collector = createPlatformCollector();
    // Start the codex-usage background fetcher. 5-minute cadence keeps fork
    // overhead negligible while the panel stays current. The scheduler performs
    // an immediate first fetch on start().
    impl_->codex_scheduler = std::make_unique<codex_usage::RefreshScheduler>(
        impl_->codex_source, impl_->codex_store,
        std::chrono::minutes(5));
    impl_->codex_scheduler->start();
    impl_->glm_monitor.start();
    impl_->kimi_monitor.start();
}

Monitor::~Monitor() {
    if (impl_) {
        impl_->kimi_monitor.stop();
        impl_->glm_monitor.stop();
    }
    if (impl_ && impl_->codex_scheduler) {
        impl_->codex_scheduler->stop();
    }
}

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
    // Refresh the codex snapshot from the background store (non-blocking copy).
    impl_->codex = toCodexUsage(impl_->codex_store.snapshot());
    impl_->glm = toGlmUsage(impl_->glm_monitor.snapshot());
    impl_->kimi = toKimiUsage(impl_->kimi_monitor.snapshot());
    return ok;
}

std::string Monitor::toJson() const {
    nlohmann::json combined = nlohmann::json::object();
    combined["hardware_static"] = sys_mon::toJson(impl_->hw_static);
    combined["hardware_status"] = sys_mon::toJson(impl_->hw_status);
    combined["system_live"] = sys_mon::toJson(impl_->system_live);
    combined["codex"] = sys_mon::toJson(impl_->codex);
    combined["glm_coding_plan"] = sys_mon::toJson(impl_->glm);
    combined["kimi_coding"] = sys_mon::toJson(impl_->kimi);
    return combined.dump(2);
}

HardwareStatic Monitor::staticInfo() const { return impl_->hw_static; }
HardwareStatus Monitor::hwStatus() const { return impl_->hw_status; }
SystemLive     Monitor::systemLive() const { return impl_->system_live; }
CodexUsage     Monitor::codexUsage() const { return impl_->codex; }
GlmUsage       Monitor::glmUsage() const { return impl_->glm; }
KimiUsage      Monitor::kimiUsage() const { return impl_->kimi; }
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

char* sys_mon_get_dashboard_layout_json(void) {
    try {
        tl_last_error.clear();
        const auto config = sys_mon::loadDashboardLayout();
        return strdup(sys_mon::dashboardLayoutToJson(config).c_str());
    } catch (const std::exception& error) {
        tl_last_error = error.what();
        return nullptr;
    }
}

int sys_mon_save_dashboard_layout_json(const char* json) {
    if (json == nullptr) {
        tl_last_error = "dashboard layout JSON is required";
        return -1;
    }
    try {
        tl_last_error.clear();
        const auto config = sys_mon::parseDashboardLayoutJson(json);
        sys_mon::saveDashboardLayout(config);
        return 0;
    } catch (const std::exception& error) {
        tl_last_error = error.what();
        return 1;
    }
}

int sys_mon_reset_dashboard_layout(void) {
    try {
        tl_last_error.clear();
        sys_mon::resetDashboardLayout();
        return 0;
    } catch (const std::exception& error) {
        tl_last_error = error.what();
        return 1;
    }
}

const char* sys_mon_last_error(void) {
    return tl_last_error.c_str();
}
