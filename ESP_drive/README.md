# ESP32-S3 桌宠 · SD 配置驱动系统

免编译的 UI / 动画系统：ESP32 上电读取 `/sdcard/config.txt`（索引型配置），
按配置动态加载 `.espimg` 图片与动画帧并显示；改配置/换图片后发送 `sr`
即可热重载，无需重新烧录。

触发方式：串口命令（后续可由 PC 监控软件转发）；已兼容 PC 端
`cn:esp` → `bk:esp` 握手，可被现有上位机扫描绑定。

屏幕、触摸电极、TF 卡和串口的引脚见 [根目录接线表](../README.md#1-开发板和接线)。

## 资源目录（TF 卡或板载 Flash）

ESP32-S3 固件优先挂载 FAT32 TF 卡。没有可挂载的卡时，会使用板载 Flash 的
12 MiB `petdata` 分区。两种介质都使用相同的目录和 UART0 同步协议，启动日志会显示实际挂载的介质。

无卡首次使用时，用 PlatformIO 的 **Upload** 烧录固件和分区表，启动后
关闭串口监视器，在仓库根目录运行 `.\utils\DL_SD.bat COM7 -Full`，把 `COM7`
换成实际端口。首次会自动初始化空白的 `petdata` 分区，已写入的资源断电后保留。

串口同步会查询当前介质中的文件大小和 CRC32，因此换板、换卡或清空 Flash 后仍会识别缺失的文件。
固件会先暂存并校验每个文件，再通过备份和事务记录替换旧文件。空间需能同时容纳旧文件和本次暂存的单个文件。
同步结束时，配置可加载才返回 `bk:sdv`。读取失败或未识别到配置段时返回 `bk:sdconfigerr`。

用 TF 卡时，可以把仓库的 `release/sdcard/` 内容复制到卡根目录。两种介质的文件布局如下。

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
| `cn:touch` | 返回三路触摸状态，供 PC_Assistant 的「触摸监控」读取 |
| `sr` | 重新读取 `config.txt`、重建控件、重新预加载常驻 |
| `help` / `?` | 命令帮助 |

触摸应答是 `bk:touch,<按下阈值%>,<松开阈值%>,<方向>,...`。后续按左、中、右顺序
各返回一组 `GPIO,原始计数,中值滤波计数,开机基线,按下状态`。方向为 WROOM-32 的
`-1` 或 S3 的 `1`，按下状态为 `0` 或 `1`，基线为 `0` 表示尚无有效校准。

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

只想烧录现成镜像时，可直接运行发布包的 `release\DL_FW.bat [COM口]`。它使用
`release\ESP_Firmware\` 中的 bootloader、分区表和应用镜像，随包附带 esptool，
无需安装 ESP-IDF 或 PlatformIO（需要 Python 3.7+）。在仓库中运行会先把
`ESP_drive/build` 或 `.pio/build/esp32s3_n16r8` 的最新产物复制到
`release\ESP_Firmware\`。

### VS Code + PlatformIO

安装 **PlatformIO IDE** 扩展，在 VS Code 打开 `ESP_drive/`，选择环境
`esp32s3_n16r8`。按 **Build → Upload → Monitor** 编译、烧录并查看 UART0
日志。首次编译会自动安装工具链和 LVGL 8.4.0。

```sh
pio run -e esp32s3_n16r8                           # 编译
pio device list                        # 查看串口
pio run -e esp32s3_n16r8 -t upload --upload-port COM7  # 把 COM7 换成实际端口
pio device monitor -e esp32s3_n16r8 --port COM7       # 115200
```

- 编译产物位于 `.pio/build/esp32s3_n16r8/`。`firmware.bin` 是应用镜像。首次烧录请使用 **Upload**，它也会写入 bootloader 和分区表。
- `platformio.ini` 固定 espressif32 6.11.0 和 ESP-IDF 5.4.2。`boards/plugpet_n16r8.json` 定义 16 MB Flash，`sdkconfig.defaults` 启用 Octal PSRAM。引脚集中在 `main/board_pins.h`。
- CH340N 板若上传停在 `Connecting…`，先关闭串口监视，再按住 BOOT、按一下 RESET、松开 BOOT 后上传。烧录完成后若未自动重启，再按一下 RESET。

#### Windows 首次配置缺少组件管理器

如果 CMake 报 `No module named 'idf_component_manager'`，在 VS Code 的 PowerShell
终端中，把缺少的依赖装进日志显示的 ESP-IDF 虚拟环境。以下是默认安装路径。

```powershell
$idfPython = "$env:USERPROFILE\.platformio\penv\.espidf-5.4.2\Scripts\python.exe"
& $idfPython -m pip install "idf-component-manager~=1.5.2"
& $idfPython -c "import idf_component_manager.prepare_components; print('IDF component manager OK')"
```

看到 `IDF component manager OK` 后，先在 PlatformIO 点 **Build**，通过后再点 **Upload**。
`Could NOT find Git` 是单独的警告。可在 Windows 终端用 `git --version` 检查
Git 是否在 PATH 中。安装 Git 或改完 PATH 后，完全退出并重开 VS Code。

### 临时使用 ESP32-WROOM-32

按常见的 **4 MB Flash、无 PSRAM** 的 WROOM-32 开发板配置。在 PlatformIO
明确选择 **Project Tasks → esp32_wroom32 → Upload**。命令行也可指定环境，
将 `COM7` 换成实际端口。

```sh
pio run -e esp32_wroom32 -t upload --upload-port COM7
pio device monitor -e esp32_wroom32 --port COM7
```

切换环境后，如果底部工具栏弹出 `Cannot read properties of undefined (reading 'id')`，
可运行上面的命令并显式指定环境和 COM 口。在 VS Code 命令面板执行
**Developer: Reload Window** 可重新加载扩展任务。

UART0 仍用开发板的 USB 串口，115200。可先只接三个电极，开机校准时松手，
串口日志会打印各通道的基线和 `DOWN`/`UP`。接了屏幕也可用随附配置显示触摸状态。
WROOM-32 触摸计数比基线下降至少 5% 时判按下，降幅回到 2% 以下时判松开。

| 外设 | 接线 |
|---|---|
| 左、中、右触摸电极 | GPIO27（T7）、GPIO33（T8）、GPIO32（T9） |
| ST7789 SPI | SCK → GPIO18，MOSI → GPIO23，CS → GPIO21，DC → GPIO22，RST → GPIO25，BL → GPIO26 |
| 屏幕供电 | GND 共地，VCC 接 3V3 |

WROOM-32 环境使用 2.5 MiB 板载资源分区。关闭串口监视后，可在仓库根目录运行下方命令上传 `examples/wroom32_touch` 测试配置。这个配置只用文本，
适合无 PSRAM 的开发板。完整的 S3 示例资源和大动画需要为 WROOM-32 重新裁剪。

```powershell
.\utils\DL_SD.bat COM7 -Source "ESP_drive\examples\wroom32_touch" -Full
```

### 逐路触摸阈值

默认值为 WROOM-32 按下 5%、松开 2%，S3 按下 15%、松开 5%。在资源目录的
`config.txt` 中可按需覆盖某一路。每行依次填写按下百分比和松开百分比，要求
`1 ≤ 松开 < 按下 ≤ 100`。例如，左路沿用 5% / 2%，中路调成 7% / 3%。

```ini
[touch]
left=5,2
middle=7,3
```

省略的通道使用板型默认值。同步配置后，在 Windows 上位机的「触摸监控」查看三路实际阈值。

### 原生 ESP-IDF

在 ESP-IDF 5.4.4 命令提示符进入 `ESP_drive/`。两种构建方式共用
`main/`、`sdkconfig.defaults` 和 `partitions.csv`。

```bat
build.bat
flash.bat COM7
flash.bat COM7 115200
monitor.bat COM7
```

没有 `sdkconfig` 时，`build.bat` 初始化 ESP32-S3 配置。已有配置时按配置
继续增量构建。烧录默认波特率为 `460800`，连接不稳时可用第二个参数调整。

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
