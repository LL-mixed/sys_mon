#pragma once
#include <string>
#include <vector>
#include <optional>
#include <cstdint>
#include <ctime>
#include <sys/types.h>

// === Hardware Static (collected once, cached) ===

struct CPUInfo {
    std::string vendor;
    std::string model;
    uint32_t    cores;
    uint32_t    threads;
};

struct MemoryInfo {
    uint64_t    total_bytes;
    std::string type;      // DDR4, DDR5, LPDDR5, etc.
    std::string speed;     // e.g. "3200 MHz"
};

struct DiskInfo {
    std::string device;    // e.g. sda, nvme0n1
    std::string model;
    std::string serial;
    uint64_t    capacity_bytes;
    uint64_t    free_bytes;
    std::string type;      // SSD, HDD
};

struct GPUInfo {
    std::string vendor;
    std::string model;
    uint64_t    vram_bytes;
};

struct HardwareStatic {
    CPUInfo                  cpu;
    MemoryInfo               memory;
    std::vector<DiskInfo>    disks;
    std::vector<GPUInfo>     gpus;
};

// === Hardware Status (refreshed each sample) ===

struct CPUTemp {
    float current;
    float max_threshold;
};

struct FanSpeed {
    std::string label;
    uint32_t    rpm;
};

struct DiskHealth {
    std::string device;
    float       temperature;
    std::string smart_status; // OK, WARN, FAIL
};

struct BatteryStatus {
    float       percent;
    std::string state; // charging, discharging, full
};

struct GPUStatus {
    std::string device;
    float       gpu_util_pct;
    float       mem_util_pct;
    uint64_t    vram_used_bytes;
    float       temperature;
};

struct HardwareStatus {
    std::optional<CPUTemp>              cpu_temp;
    std::string                         thermal_pressure; // "Nominal", "Moderate", "Heavy", "Trapping", "Sleeping"
    std::vector<FanSpeed>               fans;
    std::vector<DiskHealth>             disks;
    std::optional<BatteryStatus>        battery;
    std::vector<GPUStatus>              gpus;
};

// === System Live (high-frequency sampling) ===

struct LoadAvg {
    float avg_1m;
    float avg_5m;
    float avg_15m;
};

struct MemoryUsage {
    uint64_t used_bytes;
    uint64_t cached_bytes;
    uint64_t available_bytes;
};

struct ProcessInfo {
    pid_t       pid;
    std::string name;
    float       cpu_pct;
    float       mem_pct;
};

struct NetInterface {
    std::string name;
    uint64_t    rx_bytes;
    uint64_t    tx_bytes;
};

struct PortInfo {
    uint16_t    port;
    std::string protocol; // tcp, udp
    std::string state;    // LISTEN, ESTABLISHED, etc.
    pid_t       pid;
    std::string process_name;
};

struct SystemLive {
    LoadAvg                   load;
    MemoryUsage               memory;
    float                     cpu_util_pct = 0.0f;
    std::vector<ProcessInfo>  top_processes;
    std::vector<NetInterface> net_interfaces;
    std::vector<PortInfo>     ports;
};

// === Codex usage (OpenAI Codex rate-limit snapshot, refreshed on a slow cadence) ===

// State of the background codex-usage fetch, mirrored from codex_usage::FetchState.
enum class CodexFetchState { Idle, Refreshing, Success, Failed };

// One banked reset credit (mirrors codex_usage::ResetCredit, render-facing).
struct CodexBankedReset {
    std::string                reset_type;                // e.g. "weekly"
    std::string                title;                     // human label, may be empty
    std::optional<std::time_t> expires_at;                // when this credit expires
};

struct CodexUsage {
    bool                       available = false;          // false until first successful fetch
    int                        remaining_percent = 0;
    std::optional<int>         window_minutes;            // rolling window (e.g. 10080 = 7d)
    std::optional<std::time_t> reset_date;                // when the window resets
    std::optional<std::string> plan_type;                 // e.g. "proflite"
    int                        banked_count = 0;          // available banked resets
    std::optional<std::time_t> banked_next_expiry;        // earliest expiring banked reset
    std::vector<CodexBankedReset> banked_resets;          // per-credit details (available only)
    CodexFetchState            fetch_state = CodexFetchState::Idle;
    std::string                last_error;                // empty when healthy
};

// === GLM Coding Plan usage (refreshed on a slow cadence) ===

enum class GlmFetchState { Idle, Refreshing, Success, Failed };

struct GlmUsage {
    bool                           available = false;
    double                         five_hour_used_percent = 0.0;
    std::optional<std::time_t>     reset_date;
    std::optional<double>          weekly_used_percent;
    std::optional<std::uint64_t>   accumulated_tokens;
    std::optional<std::uint64_t>   accumulated_calls;
    std::optional<std::string>     plan_level;
    std::optional<std::string>     platform;
    GlmFetchState                  fetch_state = GlmFetchState::Idle;
    std::string                    last_error;
};

// === Kimi Coding usage (refreshed on a slow cadence) ===

enum class KimiFetchState { Idle, Refreshing, Success, Failed };

struct KimiUsage {
    bool                         available = false;
    double                       weekly_used_percent = 0.0;
    std::optional<std::time_t>   weekly_reset_date;
    std::optional<double>        five_hour_used_percent;
    std::optional<std::time_t>   five_hour_reset_date;
    std::optional<std::int64_t>  extra_used_cents;
    std::optional<std::int64_t>  monthly_limit_cents;
    std::optional<std::int64_t>  balance_cents;
    std::optional<std::string>   currency;
    KimiFetchState               fetch_state = KimiFetchState::Idle;
    std::string                  last_error;
};
