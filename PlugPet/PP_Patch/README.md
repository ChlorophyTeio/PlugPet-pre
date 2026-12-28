# PP_Patch — PP_Monitor 插件开发目录

插件分两类：

| 类型 | 作用 | 发布目录 | 生命周期 |
|---|---|---|---|
| **M** 监控型 | 每 5s（可配）并行分析用户行为，报告 `typing` / `browsing` / `game` / `watching` 的概率 | `release/PP_Monitor/M_patch/` | 加载后常驻启用 |
| **R** 执行型 | 执行串口命令调控 ESP32 | `release/PP_Monitor/R_patch/` | 概率最高的模式命中的 `bindings` 才启用 |

```
PP_Patch/
  include/plugin_api.h                 共用 ABI（PLUGIN_API_VERSION = 4）
  devkit/                             可编译的 M/R 最小示例
  M_patch/Activity Monitor/            m_activity.dll  行为概率
  M_patch/Watching Monitor/            m_watching.dll  全屏观影
  R_patch/Typewriter/                  typewriter.dll  打字机（三行滚动）
  R_patch/Letter Rain/                 letter_rain.dll 打字字母雨
  R_patch/Coin Rain/                   coin_rain.dll   金币字母雨
  R_patch/Response/                    response.dll    通用响应
```

## 通用响应

`response.dll` 是 ABI v4 的 R 插件。发布包默认注册该插件，默认打字绑定[打字机](R_patch/Typewriter/README.md)，观影绑定金币雨。保留旧版宿主配置的用户可将 [发布包配置](../../release/PP_Monitor/config.json) 中名为 `response` 的条目合并到 `executors`，再重载宿主。

在上位机「监控助手」选中「通用响应」，可编辑 [response_config.json](R_patch/Response/response_config.json)。每个动作是一条 UTF-8 串口命令，最多 255 字节。

| 字段 | 执行时机 | 示例 |
|---|---|---|
| `enter` | 插件启用且设备连接时，必填 | `sa:1` |
| `after` | 从激活或最近一次按键起等待指定时长，执行一次。留空可关闭 | `sa:0` |
| `delay_ms` | 等待时间，范围 0–3600000 毫秒 | `5000` |
| `exit` | 停用时执行，留空可关闭 | `sa:0` |

延时动作执行后，再次按键会触发激活动作。处于激活状态时，宿主热重载有效配置会先执行旧退出动作，再执行新激活动作。配置解析失败时继续使用原配置。上位机本地节点测试可停止后重新运行。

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
  `kind`（M/R）、`inputs`/`outputs`（`plugin_port_desc` 数组）。PP_Assistant
  用它绘制 M/R 节点与输入/输出端口。ABI v4 插件可省略 manifest。此时
  助手会提示端口描述缺失。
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
- `dll` 相对 `PP_Monitor.exe`；`enabled:false` 不加载；
- `always` 中的 R 启动即启用；修改 `config.json` 2 秒内热重载；
- 旧格式 `"plugins": [...]` 仍兼容。

## 插件独立配置 `<name>_config.json`

发布结构是“每个插件一个目录”，DLL 与配置放在一起：

```
M_patch/activity/{m_activity.dll, activity_config.json}
M_patch/watching/{m_watching.dll, watching_config.json}
R_patch/typewriter/{typewriter.dll, typewriter_config.json}
R_patch/letter_rain/{letter_rain.dll, letter_rain_config.json}
R_patch/coin_rain/{coin_rain.dll, coin_rain_config.json}
```

宿主优先读取 **DLL 同目录**的 `<name>_config.json`，找不到再读
`PP_Monitor.exe` 同目录（兼容旧结构）。

- 文件存在时**覆盖** config.json 里的内联 `config`；
- 文件修改后 2 秒内调用插件的 `reconfigure()`，无需重启；
- 文件删除后保持最后一次配置（日志提示）。

## 构建

```bat
cd PlugPet\PP_Patch\M_patch\Activity Monitor
make
cd ..\..\M_patch\Watching Monitor
make
cd ..\..\R_patch\Letter Rain
make
cd ..\..\R_patch\Coin Rain
make
```

发布版由根目录 `build_release.bat` 统一编译并复制到 `release\PP_Monitor`。

## 编写与调试

[devkit](devkit) 提供两个 Windows x64 的 C 示例。M 用 `is_fullscreen()`
报告 `demo_fullscreen` 概率，R 在启用并连接后发送一次 `cn:ram`。
修改示例时，M manifest 的输出 ID、R manifest 的输入 ID 和 `bindings`
中的模式名应一致。

在 Windows 下准备 CMake 和 64 位 MinGW-w64。从项目根目录运行：

```bat
cmake -S PlugPet/PP_Patch/devkit -B build/plugpet-plugins -G "MinGW Makefiles"
cmake --build build/plugpet-plugins
```

把两个生成的 DLL 复制到测试副本的 `PP_Monitor/plugins/`，将下述条目
合并到同一副本的 `PP_Monitor/config.json`。测试副本里可以临时停用
其他 M，确保 `demo_fullscreen` 是全屏场景中的最高概率。

```json
{
  "version": 3,
  "min_probability": 50,
  "monitors": [
    {"name": "fullscreen_demo", "dll": "plugins/m_fullscreen_demo.dll", "enabled": true}
  ],
  "executors": [
    {"name": "ram_demo", "dll": "plugins/r_ram_demo.dll", "enabled": true}
  ],
  "bindings": {"demo_fullscreen": ["ram_demo"]}
}
```

- 在监控助手点「重新读取」，选择 M 节点后用「离线测试 → 全屏观影」，
  预期 `demo_fullscreen = 85%`。选「浏览网页」或「空闲 30 秒」时输出 0%。
- 选择 R 节点单测，或在画布空白处选「场景联调 → 全屏观影」，
  预期捕获一条 `cn:ram`。离线日志可按串口、插件和问题筛选。
- 测试会模拟前台、空闲时间、按键和 2.5 秒的 tick。联调按最高概率和
  `always` 绑定启用 R。箭头上的延时、等待串口回复等自定义步骤可用节点的
  `>` 做实时测试。
- 修改插件或独立配置后，可直接重测。更新端口或版本显示时点「重新读取」。
  如果 `PP_Monitor.exe` 仍在运行，先关闭该宿主以释放它持有的 DLL。
- Win32 126 且插件 DLL 存在时，检查同目录的运行库。使用 MinGW C++ 时常见
  依赖包括 `libgcc_s_seh-1.dll`、`libstdc++-6.dll` 和
  `libwinpthread-1.dll`，应由构建插件时使用的工具链提供。Win32 193
  通常需要检查插件及其依赖是否为 x64。

## 框架自检

```bat
cd release\PP_Monitor
PP_Monitor.exe --plugin-selftest
```

流程：3 个按键 → 分析出 typing → 启用 typewriter → 冷却后无 typing 停用 →
模拟全屏 → watching → 启用 coin_rain（生成金币）→ 销毁。
期望 `letter>0 coin>0 kill>0` / `PASS`。

## 向插件管理页提供参数

内置插件在构建时用 windres 将源码目录的默认参数 JSON 作为名为 `PP_CONFIG` 的 RCDATA 资源链接到 DLL，示例见 `R_patch/Response/config.rc`。模板只放可公开的默认值，不要嵌入用户配置。自定义 DLL 也可使用同名资源，参数以顶层整数、布尔或单行字符串表示。WebUI 宿主按数据文件读取资源，不执行 DLL 代码。ABI v4 和 Monitor 的运行时配置优先级不变。
