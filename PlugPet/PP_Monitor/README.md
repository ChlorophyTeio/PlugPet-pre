# PP_Monitor — ESP32 上位机（常驻 M/R 插件宿主）

右键托盘图标，勾选「开机自启」即可随当前 Windows 用户登录启动，再次点击取消。默认关闭。移动发布目录前先取消勾选，再从新位置启用。升级前请退出旧监视器，保留配置和插件。
推荐从发布目录的 `PlugPet.exe` 启动。统一托盘运行时，Monitor 隐藏独立图标，由「行为监控」子菜单管理。直接运行 Monitor 时仍可独立使用。

Win32 托盘程序：全局键盘监听 + 串口绑定 + **M/R 插件宿主**。
双击启动后不显示控制台，只在通知区域（任务栏隐藏区）留一个小图标；
**右键**图标可重载、设置开机自启或退出，**双击**图标会显示黑底等宽字体的
日志窗口（仅保留近期日志）。插件由 `PP_Monitor.exe` 同目录的
`config.json` 加载，支持每个插件独立的 `<name>_config.json` 动态配置。

在同一 Windows 会话和账户下，以相同权限启动 WebUI 与 Monitor。在 WebUI 选择「共享连接」共用串口。烧录前请断开 WebUI 并从托盘退出 Monitor。

共享实现位于 `shared/serial_bus.h`。两个进程各持有同一串口对象的句柄引用，写入按批互斥，读取使用 32 KiB 循环缓冲及独立游标。落后超过容量的读者会跳过残缺行。回复按广播方式分发，没有请求编号，两个程序同时发起同类请求时无法区分回复来源。避免同时运行同一插件的真机仿真与常驻响应。Monitor 不记录 cfg: 配置数据。托盘隐藏时只缓存近期文本，串口发送队列空闲时等待事件。

回归测试可在仓库根目录运行 `gcc shared/serial_bus_test.c -o bus-test.exe` 后执行测试程序。它使用 Windows 双进程和本地字节管道，覆盖两种启动顺序、分段写入、接收广播和关闭后的通信。真实 USB 驱动行为需另行实测。

- **M（监控型）**：每隔 `analysis_interval_ms`（默认 5s）在独立线程中
  **并行**分析用户行为，报告 `typing` / `browsing` / `game` / `watching`
  的概率；
- **R（执行型）**：宿主取概率最高（≥ `min_probability`）的模式，启用
  `bindings` 绑定的 R 插件；然后进入该 M 插件的 `cooldown_ms`（默认 10s）
  冷却。冷却期间不分析、不切换，已启用的 R 继续执行。

发布版位于 `../../release/PP_Monitor/`，由根目录 `build_release.bat` 装配。

## 结构

```
PP_Monitor/
  main.cpp                 托盘图标/日志窗口/生命周期/自检入口
  app.rc / resource.h      托盘图标（独立的 monitor.ico，右下角带摄像机标记）
  inc/                     def.h / plugin_host.h / serial.h
  src/
    keyboard.cpp           全局键盘钩子
    plugin_host.cpp        M/R 加载、并行分析、冷却切换、配置热更新
    serial_win.cpp         COM 扫描 + 握手 + 事件驱动发送队列
  config.json              插件与模式绑定
  PP_Monitor.exe
```

开发时各插件配置放在插件源码目录（与 DLL 同目录），例如
`../PP_Patch/M_patch/Activity Monitor/activity_config.json`。

## 分析/切换时序

```
t=0     启动，M 立即分析一次
每 5s   M 插件并行 on_analyze -> 概率
        最高者 >= 50 -> 启用其 bindings 的 R，进入赢家 cooldown_ms 冷却
冷却中  R 继续 on_key/on_tick；不分析/不切换
冷却后  新模式 -> 停旧 R、启用新 R
        无行为 >= 50 -> 停掉当前 R（always 绑定除外）
```

## 构建 / 运行

在 `PlugPet/PP_Monitor` 目录（cmd.exe），需要 MinGW-w64 的 `g++` 和 `windres`
（后者把 `monitor.ico` 编进 exe）：

```bat
make                        :: 生成 PP_Monitor.exe（GUI 子系统，内嵌托盘图标）
PP_Monitor.exe                    :: 静默常驻：托盘图标；右键 重载/开机自启/退出，双击显示日志窗口
PP_Monitor.exe --console          :: 常驻并保持控制台可见（调试用，Ctrl+C 退出）
PP_Monitor.exe --selftest         :: 只测按键翻译
PP_Monitor.exe --plugin-selftest  :: 并行分析/冷却/切换/金币雨 全链路自检
PP_Monitor.exe --demo [WORD]      :: 真机联调：注入按键（M→R→串口）
PP_Monitor.exe --demo-watch       :: 真机联调：强制全屏观影 → Coin Rain
```

## 托盘模式

- 双击 `PP_Monitor.exe`：不出现控制台，进程在通知区域添加一个小图标；同一时间
  只允许一个常驻实例，重复启动会直接退出（`hidden_start=true` 时改为
  “关旧留新”，见下）。
- 启动时创建隐藏的日志窗口（黑底、等宽字体），所以**双击图标**显示的内容
  包含从启动开始的完整日志。
- **点 X 或 Alt+F4 只隐藏日志窗口**，程序继续在托盘运行；窗口的 `-` 按钮
  仍可正常最小化到任务栏（双击托盘图标会恢复）。**退出程序必须使用右键
  托盘图标 →「退出」**。
- 真实控制台在点击 X 时由 Windows 直接终止整个进程，无法拦截，所以托盘
  模式使用独立日志窗口；`--console` 调试模式仍使用真实控制台。
- **右键图标**菜单只有「重载」和「退出」。重载会重新读取 `config.json`
  和所有插件配置，相当于一次完整的手动热重载。
- 命令行模式（`--console`、`--selftest`、`--plugin-selftest`、`--demo`）的
  输出被重定向到文件/管道时（例如 `PP_Monitor.exe --plugin-selftest > log.txt`），
  会保留重定向，不会弹出控制台窗口。

### 全隐藏启动（`hidden_start`）

把 `config.json` 顶层的 `"hidden_start"` 设为 `true` 后，无参数双击启动
进入完全隐藏模式（只在启动时读取，改完需重启）：

- **不添加通知区域图标，也不创建日志窗口**：任务栏和隐藏区都看不到，
  只能从任务管理器找到 `PP_Monitor.exe` 并结束进程。`--console` 调试参数不受影响。
- 启动时先扫描是否已有同一路径的旧实例。找到后向旧的隐藏窗口发
  `WM_CLOSE`，让它走完整退出流程（脚本/插件正常 disable），5 秒未退出才强杀；
  旧实例结束后新实例继续运行（“关旧留新”）。不会结束其它目录里的 `PP_Monitor.exe`。
- 隐藏模式仍保留一个不可见的顶层窗口用于接收系统广播和退出请求；
  插件热重载、串口、键盘监听等行为与托盘模式一致。
- 没有托盘菜单，因此隐藏运行期间不能手动「重载/退出」；需要在任务管理器
  结束 `PP_Monitor.exe`。结束进程时插件来不及 disable，设备上残留的 `ml` 动态
  组件可在下次启动或 `ul:all` 时清理。

发布版：

```bat
cd ..
build_release.bat           :: 装配助手、宿主和 6 个插件到 release\
```

## config.json

```json
{
  "version": 3,
  "hidden_start": false,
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
  },
  "links": [
    { "monitor": "activity", "mode": "typing",   "exec": "letter_rain" },
    { "monitor": "watching", "mode": "watching", "exec": "coin_rain" }
  ],
  "behaviors": {
    "activity": [
      { "type": "serial", "cmd": "cn:esp" },
      { "type": "wait_serial", "match": "bk:esp", "timeout_ms": 2000 },
      { "type": "delay", "ms": 100 }
    ]
  }
}
```

- **`monitors[].persist`**（PP_Assistant 的“分析失败沿用”开关）：
  - `true`：该 M 上次激活、本次分析失败，且没有其他 M 达到阈值时，
    **继续启用它上次的 R**，并持续按分析周期检查其他 M。`behaviors`
    不受影响，仍在该 M **模式激活时**执行。
  - `false`（默认）：分析失败按原逻辑停掉 R。
- **`links`**（PP_Assistant 写入）：按 `(monitor, mode) -> exec` 精确启用 R。
  存在该字段时宿主优先使用它，而不是全局 `bindings`（`always` 仍生效）。
  这样一个 M 只连一个 R、一个 R 可被多个 M 连接；旧配置没有 `links`
  时继续用 `bindings`。
- **`behaviors`**（PP_Assistant 写入）：M 触发其链接模式后，先按顺序执行：
  - `serial`：发送 ESP32 串口指令（`cmd`）；
  - `delay`：等待 `ms`；
  - `wait_serial`：等待 ESP32 返回包含 `match` 的行（`timeout_ms` 超时后继续）；
  - `log`：只写宿主日志。
  全部执行完才启用链接的 R。`wait_serial` 会读取串口 RX（宿主新增
  `esp32_serial_read_line`），匹配行会打印 `[esp] ...`。

| 字段 | 说明 |
|---|---|
| `hidden_start` | true = 全隐藏启动：无托盘图标/日志窗口，启动时替换同一路径的旧实例（仅启动时读取） |
| `analysis_interval_ms` | M 分析周期（默认 5000，最小 1000） |
| `min_probability` | 低于该概率不切换（默认 50） |
| `monitors[].cooldown_ms` | 该 M 命中后的冷却（默认 10000） |
| `name` | 日志名；R 的 `name` 是 `bindings` 的键 |
| `dll` | 相对 `PP_Monitor.exe` 的 DLL 路径 |
| `enabled` | false = 不加载 |
| `config` | 内联配置；若存在 `<name>_config.json` 则后者优先 |
| `persist` | `monitors[]` 可选：分析失败沿用（见下） |
| `links` | 可选：`[{monitor,mode,exec}]`，按获胜 M+模式精确启用 R；存在时优先于 `bindings` |
| `exitBehaviors` | 与 `behaviors` 相同的按 M 分组动作数组。切换或返回空闲时，在停用非常驻 R 后执行，完成再进入下一状态。重复命中或 persist 保留原状态时不执行。 |
| `behaviors` | 可选：每个 M 的箭头行为（serial/delay/wait_serial/log），在启用 R 前顺序执行 |

- 支持 UTF-8 BOM；标准 JSON，不支持注释。
- 修改 `config.json` 或任一 `<name>_config.json`，2 秒内热重载。
- 插件配置热更新调用 `reconfigure()`，不重建串口/插件。

## 插件 ABI（v4）

见 `../PP_Patch/include/plugin_api.h`。

v4 在 `plugin_api` 末尾增加 `manifest`（`display_name` / `description` /
`kind` / `inputs` / `outputs`），供 PP_Assistant 图形化配置读取端口并仿真；
宿主本身不强制使用 manifest。

宿主服务：`send_line` / `is_connected` / `now_ms` / `log` /
`report_probability` / `set_mode`（旧接口）/ `get_foreground` /
`is_fullscreen` / `get_idle_ms`。

不同 M 的 `on_analyze` 并行（每个 M 一个分析线程/周期）；同一插件的
`on_key`/`on_analyze`/`on_tick`/`reconfigure` 由宿主串行化。

## 插件独立配置

每个插件一个目录，配置与 DLL 放在一起：

```
M_patch/activity/activity_config.json
M_patch/watching/watching_config.json
R_patch/letter_rain/letter_rain_config.json
R_patch/coin_rain/coin_rain_config.json
```

宿主优先读取 **DLL 同目录**的 `<name>_config.json`，找不到再读
`PP_Monitor.exe` 同目录（兼容旧结构）。文件存在时覆盖 `config.json` 内联
`config`；文件变化 2 秒内调用 `reconfigure()`；删除后保持最后配置。

## 常驻资源占用

实测（Windows 10，4 个插件，空闲 6 秒）：

| 指标 | 数值 |
|---|---|
| CPU 时间 | ~0（分析周期 5s / R tick 100ms） |
| 工作集 | ~4.7 MB |
| 私有内存 | ~1.29 MB |
| 线程 | 6（主/串口写/服务/日志读取 + 分析线程临时创建） |

低占用设计：

- 串口写线程事件驱动，固定 96×192B 队列；
- 服务线程按最近事件等待：R tick、下一次分析、2s 配置检查；
- M 分析线程只在 5s 周期内短暂创建/销毁；
- 插件固定数组，无运行期堆分配；线程优先级 `BELOW_NORMAL`。

## 键盘输出规则

| 输入 | 输出 |
|---|---|
| 字母 / 数字 / 符号 | 原样打印（同时交给 M/R 插件） |
| 空格 | 一个空格 |
| 回车 | 换行 |
| 退格 / Tab / Esc | `[Backspace]` / `[Tab]` / `[Esc]` |
| 方向键、Home、End、F1–F24 等 | `[Up]`、`[Home]`、`[F5]` 等 |
| Ctrl / Alt / Win 组合键 | `[Ctrl+C]`、`[Alt+Tab]`、`[Win+R]` |
| 单独按 Shift / Ctrl / Alt / Win | 不显示 |

## 串口协议

| 方向 | 报文 | 说明 |
|---|---|---|
| PC → ESP | `cn:esp\n` | 握手探测（每 250ms，最多 1.5s） |
| ESP → PC | `bk:esp\n` | 绑定成功 |
| PC → ESP | `ml:c,...\n` / `ml:k,<n>\n` | 由 R 插件生成 |

## 已知限制

- **中文输入法**：低级键盘钩子只看到物理按键，拼音字母会被当作打字；
- **管理员窗口**：普通权限收不到管理员程序窗口的按键；
- 全屏游戏若未配置 `game_exe`，可能被 Watching 的通用全屏概率 60 命中；
  建议在 `activity_config.json` 配置游戏 exe（game_prob 95）；
- 控制台会显示输入内容（包括密码），用完关闭。
