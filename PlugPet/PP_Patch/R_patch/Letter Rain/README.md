# Letter Rain — R 型（执行）插件

把键盘输入的字母/数字变成 ESP32 屏幕上的下落标签。宿主每个分析周期
（默认 5s）并行评估所有 M 插件，`Activity Monitor` 的 typing 概率最高时
启用本插件（见 `bindings.typing`），之后进入该 M 插件的冷却（默认 10s）。
冷却结束后的分析若没有再识别到 typing，宿主调用 `disable()`，插件补发
`ml:k` 清除屏幕。

## 行为

1. 处于启用状态时，每输入一个 `a-z` / `A-Z` / `0-9`：
   - 分配一个槽位（0–31，与固件 `SYS_ML_MAX` 对齐）；
   - 随机 x、颜色、字号、下落时长、缓动曲线；
   - 发送：
     `ml:c,<slot>,label,(x=..,y=..,text=..,font=..,color=..),(line,0,320,ms,delay,path),<lv>,none`
2. `on_tick`（50ms）检查槽位到期时间，到期发送 `ml:k,<slot>` 显式销毁；
3. `disable()`（禁用/重载/退出）会对自己仍存活的槽位补发 `ml:k`，
   不留残影。

槽位全忙时复用最早到期的一个；同标号 `ml:c` 在固件侧即“修改”。

## 配置

优先读取 **`letter_rain.dll` 同目录**的 `letter_rain_config.json`，找不到时
再读 `PP_Monitor.exe` 同目录；都没有时使用 `config.json` 中该 executors 条目的
内联 `config`。

| 键 | 默认 | 说明 |
|---|---|---|
| `slot_count` | 32 | 并发字母数，1..32 |
| `fall_min_ms` | 1800 | 最短下落时长 |
| `fall_max_ms` | 3200 | 最长下落时长 |
| `fall_distance` | 320 | 下落像素（从屏幕上方直到屏幕外） |
| `margin_ms` | 120 | 落地后延迟销毁的余量 |
| `layer` | 1 | 0=动图下面，1=动图上面 |

修改外部配置后宿主 2 秒内调用 `reconfigure()`；已落下的字母保持原参数。

## 构建

```bat
cd PlugPet\PP_Patch\R_patch\Letter Rain
make
```

输出 `letter_rain.dll`。

## 资源占用

- 固定数组：32 个槽位 + 192 字节命令缓冲，无堆分配；
- `on_key` 只做一次查槽位 + `snprintf` + 入队；
- `on_tick` 为 50ms（20Hz），只遍历 32 个槽位检查到期。
