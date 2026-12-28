# Coin Rain — R 型（执行）插件：金币字母雨

不需要键盘输入。启用后按 `spawn_interval_ms` 持续向 ESP32 发送金币：

- **金色圆形背景**：`ml` 的 `button` 控件，`w=h=size`、`radius=size/2`、`bg=FFD700`；
- **白色字母**：统一 `font`（默认 24）、`color=FFFFFF`、随机 A–Z；
- 从屏幕上方随机 x 落下；
- **每颗金币的 lv 图层随机 0/1**；
- 到期由插件发 `ml:k` 显式销毁；`disable()` 清理仍存活的槽位。

由 Watching Monitor 识别到全屏观影后启用（`bindings.watching`）。

## 配置（与 `coin_rain.dll` 同目录的 `coin_rain_config.json`）

| 键 | 默认 | 说明 |
|---|---|---|
| `slot_count` | 16 | 并发金币数（1..32，卡顿时调小） |
| `spawn_interval_ms` | 500 | 生成间隔（卡顿时调大） |
| `fall_min_ms` / `fall_max_ms` | 2200 / 3600 | 下落时长范围 |
| `fall_distance` | 320 | 下落像素 |
| `size` | 42 | 金币直径 |
| `font` | 24 | 字母字号（统一） |
| `margin_ms` | 120 | 落地后延迟销毁 |

修改外部配置文件后宿主 2 秒内调用 `reconfigure()`；已生成的金币保持原参数。

## 生成的指令示例

```
ml:c,0,button,(x=121,y=-56,w=42,h=42,radius=21,bg=FFD700,border_w=0,text=N,font=24,color=FFFFFF),(line,0,320,2504,0,linear),1,none
ml:k,0
```

## 构建

```bat
cd PlugPet\PP_Patch\R_patch\Coin Rain
make
```

输出 `coin_rain.dll`。
