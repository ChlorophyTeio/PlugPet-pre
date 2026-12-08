# ESP32-S3 桌宠 · SD 配置驱动系统

免编译的 UI / 动画系统：ESP32 上电读取 `/sdcard/config.txt`（索引型配置），
按配置动态加载 `.espimg` 图片与动画帧并显示；改配置/换图片后发送 `sr`
即可热重载，无需重新烧录。

触发方式：串口命令（后续可由 PC 监控软件转发）；已兼容 PC 端
`cn esp` → `bk esp\n` 握手，可被现有上位机扫描绑定。

## SD 卡目录（仓库内 `sdcard/` 原样复制到卡根目录）

```
/config.txt                     索引配置
/anim/neco_idle/neco_idle_0..9.espimg
/anim/neco_fly/neco_fly_0..7.espimg
/anim/neco_look/neco_look_0..6.espimg
```

`.espimg` = 32B 头（magic/版本/RGB565/大端/宽高/CRC32）+ RGB565 大端像素，
由 `utils/img2esp.py` 生成。

## config.txt

INI 风格：`#`/`;` 开头为注释，路径相对 `/sdcard`。

```ini
[system]              ; 旧 [sys] 仍兼容
bg=000000
mirror=               ; x / y / xy；留空不镜像（屏幕硬件镜像）

[always]              ; 常驻：初始化即加载，ul 不可卸载
lab=anim:1, anim:2    ; <class>:<num>，class = anim/img/ui

[anim:0]              ; 指令 sa:0
name=idle
dir=anim/neco_idle
frames=10
x=48
y=38
w=144
h=163
t=100                 ; ms/frame

[anim:1]
name=fly
dir=anim/neco_fly
frames=8
x=13
y=76
w=214
h=88
t=30

[anim:2]
name=look
dir=anim/neco_look
frames=7
x=72
y=41
w=95
h=158
t=110

# 静态图片（LVGL lv_img）
# [img:0]
# name=logo
# dir=images/logo.espimg   ; 也可写目录，自动找 <dir>/<name>.espimg
# x=0
# y=0
# w=240
# h=40

# UI 文本框（LVGL label）
[ui:0]
lab=Neco Arc
x=79
y=2
w=83
h=24
```

- 动画帧路径：`/sdcard/<dir>/<dir最后一级>_<n>.espimg`
- 动画 `x/y` 省略时居中；`w/h` 省略或 0 时使用原始尺寸
- 静态图片最多 8 个（`[img:0..7]`），UI 标签最多 8 个（`[ui:0..7]`）
- 动画索引范围 `0..15`；`[ui:X]` 的 `lab` 即显示文本

## 串口命令（UART0，115200 8N1）

规范见 `document/功能指令表.xlsx`：

| 命令 | 行为 |
|---|---|
| `sa:<idx>[,<x>,<y>,<m>,<times>,<stop>[,<back>]]` | 播放动画（已缓存则零 SD 停顿） |
| `sa:stop` | 停止动画；非常驻缓存释放，常驻缓存保留 |
| `sa:list` | 打印动画索引/帧数/位置/t/缓存状态 |
| `pl:anim,<n>` / `pl:img,<n>` / `pl:ui,<n>` | 预加载资源 |
| `ul:anim,<n>` / `ul:img,<n>` / `ul:ui,<n>` | 卸载资源；常驻的拒绝 |
| `ul:all` | 卸载所有非常驻资源 |
| `cn:ram` | 查询 PSRAM，应答 `bk:ram,<百分比>\n` |
| `cn:esp` | 握手，应答 `bk:esp\n`（旧 `cn esp` → `bk esp\n`） |
| `sr` | 重新读取 `config.txt`、重建控件、重新预加载常驻 |
| `help` / `?` | 命令帮助 |

`sa` 字段：

| 字段 | 说明 |
|---|---|
| `idx` | 动画索引（`[anim:idx]`） |
| `x,y` | 本次播放位置；留空用配置默认值 |
| `m` | 镜像：`x` / `y` / `xy`；留空不镜像 |
| `times` | 播放次数；`0` 或留空 = 无限循环 |
| `stop` | 播完指定次数后：`0` 继续播放，`1` 停在最后一帧 |
| `back` | 非空（如 `b`）= 播完后串口返回 `sa:<idx> over\n` |

示例：

```text
sa:1,0,0,,2,0      在 (0,0) 播放 1 号动画 2 次，完成后继续
sa:1,2,3,x,2,0     在 (2,3) 播放 2 次，沿 x 轴镜像
sa:1,0,0,xy,1,0    在 (0,0) 播放 1 次，xy 都镜像
sa:1,0,0,,2,1      播放 2 次后停止（停在最后一帧）
sa:1,0,0,,2,0,b    播放 2 次后返回 "sa:1 over"，继续播放
```

- 固定命令（`sa:stop`/`sa:list`/`sr`/`help`/`cn:ram`/`cn:esp`/`ul:all`）最后字符到达即执行；
  `sa:`/`pl:`/`ul:`/`cn:` 参数指令在最后一个字节后 **50ms 静默**提交（串口助手不回车也可用），带回车也兼容。
- 兼容全角字符（`ｓａ：１` → `sa:1`）；未知命令打印帮助。

## 资源策略（多动画缓存 + 常驻/预加载）

- 每个 `[anim:X]` 有独立缓存：基础帧（最多 64 帧，PSRAM）+ `x / y / xy` 三种镜像变体。
  播放/切换动画只换 LVGL 描述符，**零 SD I/O、零拷贝停顿**。
- **常驻**：`[always] lab=anim:1, anim:2` 在 `sr`/上电后自动加载并 `pinned`；
  `ul` 与 LRU 都不会卸载它。只有 `sr` 会重建（随后重新预加载）。
- **预加载**：`pl:anim,N` 立即加载但**不 pin**，之后可被 `ul` 或内存不足时的 LRU 淘汰。
- **卸载**：`ul:anim,N` / `ul:img,N` / `ul:ui,N`；`ul:all` 卸载所有非常驻资源。
- **内存上限**：动画缓存共 6MB（按“基础帧 × 4”预留）；超限时按 LRU 淘汰非常驻、
  非当前播放的动画缓存。分配失败时镜像回退为不镜像并告警。
- `sa:stop` 停止播放并释放当前非常驻动画缓存；常驻缓存保留。`stop=1` 播完停在最后一帧并保留缓存。
- **PSRAM 查看**：`cn:ram` 应答 `bk:ram,<百分比>`；串口日志同时打印 used/total/free
  与每个动画缓存的帧数/字节/pin 状态。
- 静态图片在配置加载时读入并作为 LVGL `lv_img` 显示；`ul:img` 可卸载，`pl:img` 重建，
  `sr` 全部释放重载。
- 屏幕镜像 `[system] mirror=` 走 ST7789 MADCTL，和动画资源镜像互不影响。
- 帧缺失/CRC 错误会放弃本次加载并打印具体路径。

## LVGL UI

- 依赖：`main/idf_component.yml` 声明 `lvgl/lvgl: ^8.3.0`，实际拉取 **8.4.0** 到 `managed_components/`。
- 精简配置（`sdkconfig.defaults`）：RGB565、`LV_COLOR_16_SWAP=y`、48KB 内存、Montserrat 14，
  关闭示例/透明屏（16 位色透明屏会变成 3 字节 ARGB8565 缓冲）。
- 渲染结构：
  - 背景色 = `[system] bg`（兼容 `[sys]`）；
  - 每个 `[img:X]` 是一个 LVGL `lv_img`；
  - 动画是一个 LVGL `lv_img`，每帧通过 `lv_img_set_src()` 切换；
  - 每个 `[ui:X]` 是一个 LVGL `lv_label`（深色框、蓝边，文本居中）；
  - LVGL `full_refresh=1`，整屏渲染到 `s_lcd_fb`（面板字节序）后统一刷屏。
- 移动 UI：`lv_obj_set_pos()` / `lv_anim`；动画帧数据坐标/镜像已在加载阶段处理。
- **镜像说明**：LVGL 8.4 的 `lv_img_set_zoom` 是 `uint16_t`，不支持负缩放/翻转；
  因此镜像用 PSRAM 变体缓存实现（x/y/xy 预生成），不依赖 LVGL 变换。
- 启动自检：`ui check[0]: 'Neco Arc' (79,2)-(161,25), nonblack=...`。

## 编译 / 烧录 / 监视

必须在 **cmd.exe**（ESP-IDF 不支持 Git Bash/MSYS）：

```bat
build.bat
flash.bat          :: 默认 COM6
monitor.bat
```

实测（COM6，按功能指令表）：

```
config loaded: 3 anim(s), 0 img(s), 1 ui(s), bg=0x000000, mirror=none, always=2
[always] anim [1] fly pinned ... (1205248 B)
[always] anim [2] look pinned ... (840560 B)
ui check[0]: 'Neco Arc' (79,2)-(161,25), nonblack=1992
cn:ram             -> bk:ram,25   (常驻 fly+look 已加载)
pl:anim,0          -> cached idle (10 frames, 1833 KB), cn:ram -> bk:ram,48
sa:0,0,0,,1,1,b    -> cache=reused, "sa:0 over", stopped
ul:anim,0          -> released 1791 KB, cn:ram -> bk:ram,25
ul:anim,1          -> pinned by [always], refused
sa:1,0,0,x,1,1,b   -> mirror x variant reused, instant, "sa:1 over"
ul:ui,0 / pl:ui,0  -> label released/recreated
ul:all             -> keep pinned anim 1/2, release non-pinned
cn:esp -> bk:esp   ; cn esp -> bk esp (PC_Monitor 兼容)
sr                 -> reload + re-pin always (播放中也可安全重建)
```
