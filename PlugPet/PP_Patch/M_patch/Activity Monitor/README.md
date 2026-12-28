# Activity Monitor — M 型（监控）插件

宿主每隔 `analysis_interval_ms`（默认 5s）在独立线程中并行调用一次
`on_analyze()`。本插件统计上一个周期内的按键数并查询前台窗口，通过
`host->report_probability()` 报告：

| 模式 | 条件 | 概率 |
|---|---|---|
| `game` | 前台 exe 在 `game_exe` 列表 | `game_prob`（默认 95） |
| `typing` | 周期内按键数 ≥ `typing_min_keys` | `typing_prob` + 按键数（封顶 100） |
| `watching` | 前台 exe 在 `watch_exe` 列表 | `watch_prob`（默认 40，低于 `min_probability` 50；全屏观影由 Watching 插件负责） |
| `browsing` | 前台 exe 在 `browse_exe` 列表 | `browse_prob`（默认 75） |

可同时报告多个模式，宿主取概率最高者；全屏识别由 `Watching Monitor`
单独负责，二者并行运行。

## 配置（`activity_config.json`）

| 键 | 默认 | 说明 |
|---|---|---|
| `typing_min_keys` | 3 | 最近窗口内触发 typing 的最少按键数 |
| `typing_window_ms` | 5000 | 按键统计窗口（与 5s 分析周期匹配） |
| `typing_prob` | 88 | typing 基础概率（按键越多略增） |
| `game_prob` | 95 | 游戏概率 |
| `watch_prob` | 70 | 观影概率 |
| `browse_prob` | 75 | 浏览概率 |
| `browse_exe` | chrome/edge/firefox/iexplore/brave/opera | 逗号或分号分隔 |
| `watch_exe` | vlc/potplayer/mpc/mpv | 逗号或分号分隔 |
| `game_exe` | 空 | 逗号或分号分隔，例如 `game.exe,steam.exe` |

配置与 `m_activity.dll` 同目录（发布版 `release/PP_Monitor/M_patch/activity/`）。
修改后宿主 2 秒内调用 `reconfigure()`。

## 构建

```bat
cd PlugPet\PP_Patch\M_patch\Activity Monitor
make
```

输出 `m_activity.dll`。
