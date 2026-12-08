# PC_Patch — PC_Monitor 插件开发目录

插件分两类：

| 类型 | 作用 | 发布目录 | 生命周期 |
|---|---|---|---|
| **M** 监控型 | 每 5s（可配）并行分析用户行为，报告 `typing` / `browsing` / `game` / `watching` 的概率 | `test/E_Mon/M_patch/` | 加载后常驻启用 |
| **R** 执行型 | 执行串口命令调控 ESP32 | `test/E_Mon/R_patch/` | 概率最高的模式命中的 `bindings` 才启用 |

```
PC_Patch/
  include/plugin_api.h                 共用 ABI（PLUGIN_API_VERSION = 4）
  M_patch/Activity Monitor/            m_activity.dll  行为概率
  M_patch/Watching Monitor/            m_watching.dll  全屏观影
  R_patch/Letter Rain/                 letter_rain.dll 打字字母雨
  R_patch/Coin Rain/                   coin_rain.dll   金币字母雨
```

## 分析/切换流程

```
每 analysis_interval_ms（默认 5s）：
  M 插件并行 on_analyze() -> report_probability("typing", 90) ...
        │
        ▼ 宿主取概率最高者（>= min_probability）
  启用 bindings[模式] 绑定的 R；进入该 M 的 cooldown_ms（默认 10s）
        │  冷却期间：不分析、不切换，已启用 R 继续 on_key/on_tick
        ▼
  冷却后的下一次分析：新模式 -> 停旧 R、启用新 R；
                     无行为 >= min_probability -> 停掉当前 R
```

不同 M 插件的 `on_analyze` 在不同线程**并行**；同一插件的
`on_key`/`on_analyze`/`on_tick`/`reconfigure` 由宿主串行化。

## 插件 ABI 要点（v4）

见 `include/plugin_api.h`：

- DLL 只导出 `plugin_get_api()`，返回静态 `plugin_api` 表；
- **v4 新增 `manifest`**（`plugin_manifest`）：`display_name`、`description`、
  `kind`（M/R）、`inputs`/`outputs`（`plugin_port_desc` 数组）。PC_Assistant
  用它绘制 M/R 节点与输入/输出端口，并选择仿真场景；不提供 manifest 的旧
  DLL 仍可被宿主加载，但助手无法自动绘制端口。
- M 的 `outputs` 列出可能 `report_probability()` 的模式；物理上仍是一个
  “模式输出”口。R 的 `inputs` 列出接受的绑定模式（例如 letter_rain: typing，
  coin_rain: watching/game），`always` 由助手额外提供。
- 宿主服务：
  - `send_line` / `is_connected` / `now_ms` / `log`；
  - `report_probability(mode, prob)` — M 专用，在 `on_analyze` 里报告概率；
  - `get_foreground` — 前台窗口小写 exe 名 / 标题；
  - `is_fullscreen` — 前台窗口是否全屏；
  - `get_idle_ms` — 系统空闲时间；
  - `set_mode` — 旧接口，等价概率 100（新插件用 probability）；
- 生命周期：`init` → `enable` → `on_key` / `on_tick` / `on_analyze` →
  `disable` → `shutdown`；`reconfigure` 用于外部配置热更新。

## config.json（exe 同目录）

```json
{
  "version": 3,
  "analysis_interval_ms": 5000,
  "min_probability": 50,
  "monitors": [
    { "name": "activity", "dll": "M_patch\\activity\\m_activity.dll",
      "enabled": true, "cooldown_ms": 10000, "config": {} },
    { "name": "watching", "dll": "M_patch\\watching\\m_watching.dll",
      "enabled": true, "cooldown_ms": 10000, "config": {} }
  ],
  "executors": [
    { "name": "letter_rain", "dll": "R_patch\\letter_rain\\letter_rain.dll",
      "enabled": true, "config": {} },
    { "name": "coin_rain", "dll": "R_patch\\coin_rain\\coin_rain.dll",
      "enabled": true, "config": {} }
  ],
  "bindings": {
    "typing":   [ "letter_rain" ],
    "watching": [ "coin_rain" ],
    "browsing": [], "game": [], "always": []
  }
}
```

- `cooldown_ms` 是**每个 M 插件**的冷却，命中后按赢家的值进入冷却；
- `min_probability` 低于此值不切换；
- `dll` 相对 `main.exe`；`enabled:false` 不加载；
- `always` 中的 R 启动即启用；修改 `config.json` 2 秒内热重载；
- 旧格式 `"plugins": [...]` 仍兼容。

## 插件独立配置 `<name>_config.json`

发布结构是“每个插件一个目录”，DLL 与配置放在一起：

```
M_patch/activity/{m_activity.dll, activity_config.json}
M_patch/watching/{m_watching.dll, watching_config.json}
R_patch/letter_rain/{letter_rain.dll, letter_rain_config.json}
R_patch/coin_rain/{coin_rain.dll, coin_rain_config.json}
```

宿主优先读取 **DLL 同目录**的 `<name>_config.json`，找不到再读
`main.exe` 同目录（兼容旧结构）。

- 文件存在时**覆盖** config.json 里的内联 `config`；
- 文件修改后 2 秒内调用插件的 `reconfigure()`，无需重启；
- 文件删除后保持最后一次配置（日志提示）。

## 构建

```bat
cd PC_Patch\M_patch\Activity Monitor
make
cd ..\..\M_patch\Watching Monitor
make
cd ..\..\R_patch\Letter Rain
make
cd ..\..\R_patch\Coin Rain
make
```

发布版由根目录 `build_release.bat` 统一编译并复制到 `test\E_Mon`。

## 框架自检

```bat
cd test\E_Mon
main.exe --plugin-selftest
```

流程：3 个按键 → 分析出 typing → 启用 letter_rain → 冷却后无 typing 停用 →
模拟全屏 → watching → 启用 coin_rain（生成金币）→ 销毁。
期望 `letter>0 coin>0 kill>0` / `PASS`。
