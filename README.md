# sys\_mon

跨平台系统监控工具 —— 硬件状态、系统负载、网络端口，以及 OpenAI Codex / GLM / Kimi 用量，一个面板全览。

支持 **CLI 快照**、**终端 TUI 仪表盘**、**macOS 桌面 GUI（含系统托盘）** 三种使用方式，底层共享同一套 C++ 数据采集核心。

## 功能

### 系统监控
- **CPU** — 型号、核心/线程数、温度、利用率
- **内存** — 已用/总量、缓存
- **GPU** — 利用率、显存、温度（Apple Silicon / NVIDIA）
- **磁盘** — 容量、健康状态
- **电池 / 风扇** — 电量、充放电状态、转速
- **负载均衡** — 1/5/15 分钟平均负载
- **进程** — Top N 进程（CPU/内存）
- **网络** — 接口流量（RX/TX）
- **端口** — 监听端口及对应进程

### AI 用量监控
- **codex-gpt** — OpenAI Codex 剩余配额、重置窗口、banked reset credits（圆环展示）
- **zcode-glm** — GLM Coding Plan 5 小时 / 周用量配额
- **kimi-k** — Kimi Coding 周用量 / 5 小时配额

### GUI 布局编辑
- 拖拽重排卡片，切换 2 / 3 列布局
- 布局持久化（CLI / TUI / GUI 共享）
- 通过系统菜单 **Layout** 操作（macOS）

## 快速开始

克隆后先初始化依赖子模块：

```bash
git submodule update --init --recursive
```

### 构建（C++ 核心 + CLI + TUI）

```bash
cmake --preset debug          # 配置
cmake --build build           # 构建

./build/src/cli/sys_mon               # 快照输出
./build/src/cli/sys_mon --json        # JSON 输出
./build/src/cli/sys_mon --watch       # TUI 实时仪表盘
```

### 构建桌面 GUI（macOS）

```bash
cd src/tauri-app
npm ci                       # 安装锁定的前端依赖
npm exec tauri build         # 打包 .app + .dmg
```

产物：`src/tauri-app/src-tauri/target/release/bundle/macos/sys-mon-gui.app`

开发模式（热加载）：

```bash
cd src/tauri-app
npm exec tauri dev
```

## CLI 用法

```
Usage: sys_mon [OPTIONS] [CATEGORY]

Categories:
  hardware        仅硬件信息
  system          仅系统实时状态
  glm             查询 GLM Coding Plan 用量
  kimi            查询 Kimi Coding 用量
  layout          查看/编辑共享布局

Options:
  --json          JSON 格式输出
  --watch         交互式 TUI 模式
  --gui           启动桌面 GUI（含系统托盘）
  --interval N    刷新间隔秒数（TUI，默认 1）
  --top N         显示 Top N 进程（默认 10）
  --list-ports    仅列出监听端口
  -h, --help      帮助
```

### 示例

```bash
sys_mon                          # 全量快照
sys_mon --json                   # JSON 输出
sys_mon --watch                  # TUI 仪表盘
sys_mon --gui                    # 桌面 GUI
sys_mon hardware                 # 仅硬件
sys_mon system --json            # 系统状态 JSON
sys_mon glm --json               # GLM 用量 JSON
sys_mon kimi --json              # Kimi 用量 JSON
sys_mon layout show              # 当前布局
```

## 配置

### Codex 代理

建议首先确保通过 Codex CLI 或 Codex App 正常登录，从而在
`~/.codex` 目录下生成认证信息。

若当前网络环境需要代理访问 OpenAI，可以使用配置文件：

```
~/.config/codex-usage/config.json
```

```json
{
  "proxy": {
    "http": "http://127.0.0.1:4080",
    "https": "http://127.0.0.1:4080",
    "all": "http://127.0.0.1:4080"
  }
}
```

配置代理，也支持环境变量 `HTTP_PROXY` / `HTTPS_PROXY` / `ALL_PROXY`。

### GLM / Kimi 认证

GLM 和 Kimi 用量查询类似，需要先在 Zcode/OpenCode 或 Kimi 中完成
API Key 配置或登录。本项目随后从相应的本地认证文件读取凭据。

### 隐私与网络访问

- 凭据仅用于向对应服务商的接口发起用量查询。
- Token、认证文件路径不会写入 JSON 输出、界面或用量缓存。
- 用量缓存只保存经过清理的配额快照，供刷新失败时展示历史数据。
- 本项目不实现遥测或用户行为上报。

## 架构

四层严格向下依赖：

```
┌─────────────────────────────────────────────┐
│  Frontend                                    │
│  ├─ CLI / TUI (FTXUI, C++)                   │
│  └─ Desktop GUI (Tauri + Vanilla JS)         │
├─────────────────────────────────────────────┤
│  C API (sys_mon.h)  ←  FFI 边界              │
├─────────────────────────────────────────────┤
│  Core Collectors + Usage Modules             │
│  ├─ Hardware/System (platform-specific)      │
│  ├─ codex_usage_core (vendored)              │
│  ├─ glm_usage_core                           │
│  └─ kimi_usage_core                          │
├─────────────────────────────────────────────┤
│  Platform Abstraction                        │
│  ├─ macOS (sysctl / IOKit)                   │
│  └─ Linux (/proc / /sys / lm-sensors)        │
└─────────────────────────────────────────────┘
```

- **平台层** (`src/platform/`) — `PlatformCollector` 接口，macOS 用 `sysctl`/`IOKit`，Linux 读 `/proc`/`/sys`
- **核心层** (`src/core/`) — 数据结构 (`data_types.hpp`) + JSON 序列化
- **用量模块** (`src/codex/`, `src/glm/`, `src/kimi/`) — AI 配额数据获取
- **API 层** (`src/api/`) — C ABI (`sys_mon_*`) + C++ API (`sys_mon::Monitor`)
- **前端** (`src/cli/`, `src/tauri-app/`) — CLI/TUI 和桌面 GUI

### 关键目录

| 目录 | 说明 |
|------|------|
| `include/sys_mon/` | 公共头文件（数据结构、C API、C++ API） |
| `src/core/` | 数据类型、JSON 序列化 |
| `src/platform/{macos,linux}/` | 平台特定采集实现 |
| `src/codex/` | Codex 用量核心（vendored from codex-usage-cpp） |
| `src/glm/` | GLM Coding Plan 用量 |
| `src/kimi/` | Kimi Coding 用量 |
| `src/api/` | C/C++ 公共 API 实现 |
| `src/cli/` | CLI + TUI（FTXUI） |
| `src/tauri-app/` | Tauri 桌面 GUI（Rust + JS） |
| `tests/` | Catch2 单元测试 |

## C API

```c
#include <sys_mon/sys_mon.h>

sys_mon_ctx* ctx = sys_mon_create();
sys_mon_collect_all(ctx);
char* json = sys_mon_get_json(ctx);   // 完整 JSON
printf("%s\n", json);
free(json);
sys_mon_destroy(ctx);
```

## C++ API

```cpp
#include <sys_mon/monitor.hpp>

sys_mon::Monitor monitor;
monitor.collectAll();
std::cout << monitor.toJson() << std::endl;

auto hw = monitor.staticInfo();       // HardwareStatic
auto live = monitor.systemLive();     // SystemLive
auto codex = monitor.codexUsage();    // CodexUsage
```

## 测试

```bash
cmake --build build --target sys_mon_tests
ctest --test-dir build                          # 全部测试
./build/tests/sys_mon_tests "[json]"            # 按标签运行
```

| Tag | 说明 |
|-----|------|
| `[json]` | JSON 序列化 |
| `[linux_static]` | Linux 硬件信息解析 |
| `[linux_hw_status]` | Linux 硬件状态 |
| `[linux_system]` | Linux 系统实时数据 |
| `[integration]` | 真实硬件采集 |
| `[c_api]` | C API |
| `[cli_args]` | CLI 参数解析 |

## 依赖

- **C++17** + CMake ≥ 3.16
- **FTXUI** — TUI 渲染（git submodule）
- **nlohmann/json** — JSON 序列化（git submodule）
- **Catch2** — 测试框架（FetchContent）
- **libcurl** — Codex banked-reset HTTPS 请求（系统自带）
- **Tauri 2** + **Rust** — 桌面 GUI（仅 GUI 构建需要）
- macOS: IOKit / CoreFoundation
- Linux: lm-sensors / libudev / NVML（可选，优雅降级）

## 平台支持

| 平台 | 状态 |
|------|------|
| macOS (Apple Silicon / Intel) | ✅ 完整支持（CLI / TUI / GUI） |
| Linux | ✅ CLI / TUI |

## 许可证

[木兰宽松许可证 v2](LICENSE)

作者：liliang
