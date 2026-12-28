# Watching Monitor — M 型（监控）插件：全屏观影识别

每个分析周期（宿主按 `analysis_interval_ms` 驱动）检查前台窗口是否**全屏**
（窗口矩形覆盖整个显示器，容差 2px），若是则报告 `watching` 概率：

| 前台 exe | 概率 |
|---|---|
| `watch_exe`（VLC / PotPlayer / MPC / MPV…） | `prob_player`（默认 95） |
| `browser_exe`（Chrome / Edge / Firefox…） | `prob_browser`（默认 80） |
| 其它全屏窗口 | `prob_fullscreen`（默认 60） |

与 Activity Monitor 并行分析，宿主取概率最高者。全屏游戏如果配置在
`activity_config.json` 的 `game_exe` 里（`game_prob` 默认 95），会胜过这里的
全屏通用概率。

## 配置（`watching_config.json`）

| 键 | 默认 | 说明 |
|---|---|---|
| `prob_player` | 95 | 播放器全屏 |
| `prob_browser` | 80 | 浏览器全屏（网页视频） |
| `prob_fullscreen` | 60 | 其它全屏窗口 |
| `watch_exe` | vlc/potplayer/mpc/mpv | 逗号或分号分隔 |
| `browser_exe` | chrome/edge/firefox/iexplore/brave/opera | 逗号或分号分隔 |

修改 **`m_watching.dll` 同目录**的 `watching_config.json`
（发布版 `release/PP_Monitor/M_patch/watching/`，开发版 `PlugPet/PP_Patch/M_patch/Watching Monitor/`）
后宿主 2 秒内热重载（调用插件的 `reconfigure`）。

## 绑定

```json
"bindings": {
  "watching": [ "coin_rain" ]
}
```

识别到全屏观影 → 启用 Coin Rain（金币字母雨）；离开全屏后，冷却结束的
下一次分析若没有新行为，宿主会停掉 Coin Rain。

## 构建

```bat
cd PlugPet\PP_Patch\M_patch\Watching Monitor
make
```

输出 `m_watching.dll`。
