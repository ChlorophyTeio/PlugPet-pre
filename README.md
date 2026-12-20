# PlugPet — 插件化 ESP32-S3 电子桌宠

> **声明**
>
> - 本项目在开发与 README 编写过程中使用了 AI 辅助。
> - WebUI 使用 Vue 和 TypeScript。旧版 Windows 上位机基于 [LCUI](https://github.com/lc-soft/LCUI) 开发。

PlugPet 是一款基于 ESP32-S3 的插件化桌宠。Windows 端的 **M 插件**识别打字、观影等行为，**R 插件**决定如何响应。宿主通过 UART 发送文本指令，ESP32 从 TF 卡读取动画和 UI，在 240 × 240 屏幕上显示。

换外观时，在上位机编辑资源并复制到 TF 卡，无需重新编译。改行为时，调整插件绑定或替换 Windows DLL，无需重新烧录 ESP32。

| 我想做什么 | 从哪里开始 |
|---|---|
| 第一次组装 ESP32-S3 N16R8 和 ST7789 屏幕 | [接线与烧录](#快速上手) |
| 已有固件，播放自己的 GIF | [WebUI 素材制作](PC_Assistant_WebUI/README.md#制作素材并在设备播放) |
| 直接使用 Windows 发布包 | [发布目录使用说明](release/README.md) |
| 为桌宠添加新行为 | [M/R 插件开发](PC_Patch/README.md) · [宿主配置](PC_Monitor/README.md) |

---

[接线与烧录](#快速上手) · [WebUI 使用说明](PC_Assistant_WebUI/README.md) · [固件与串口指令](ESP_drive/README.md) · [更新日志](CHANGELOG.md)

构建验证和实机验收见[项目检查](document/项目检查.md)。

## 快速上手

### 1. 开发板和接线

使用 ESP32-S3 N16R8（16 MB Flash / 8 MB PSRAM）和 PlatformIO 环境
`esp32s3_n16r8`。准备一张 FAT32 TF 卡和读卡器，用于更新动画、界面、字体和配置。

断电接线。开发板可用 USB 供电，屏幕和卡座按下表取 3.3 V，所有 GND 共地。
表中的数字是开发板丝印上的 **GPIO 号**。第一次可以只接 USB 验证烧录和串口，再接屏幕、触摸电极和 TF 卡。

#### ST7789 屏幕

适用 **WLK1501SPI-8P、240×240、SPI** 屏幕模块。按模块的丝印逐根接线。

| 屏幕引脚 | ESP32-S3 N16R8 | 用途 |
|---|---|---|
| GND | GND | 电源地 |
| VCC | 3V3 | 模块供电 |
| SCL / SCK | GPIO12 | SPI 时钟 |
| SDA / MOSI | GPIO11 | SPI 数据 |
| RES / RST | GPIO8 | 屏幕复位 |
| DC | GPIO9 | 指令与数据选择 |
| CS | GPIO10 | SPI 片选，低电平有效 |
| BL / BLK | GPIO3 | 背光使能，高电平点亮 |

WLK1501 的接口资料标注为 3.3 V 供电时 U3 不装、J1 短接。J1 是**屏幕模块上的供电选择焊盘**，请先核对手上模块版本和已装的器件，再选供电方式。CS 由表中 GPIO 控制。

#### 触摸电极和 TF 卡

| 触摸电极 | ESP32-S3 N16R8 |
|---|---|
| 左 | GPIO4（T4） |
| 中 | GPIO5（T5） |
| 右 | GPIO6（T6） |

每个输入接一片独立的电极，例如外壳内侧的铜箔。开机校准时先松手。飞线尽量短，并避开屏幕时钟、SD 时钟与天线。

ESP32-S3 的 TF 卡使用 **4 位 SDMMC**。卡座应引出 CMD 与四条 DAT 信号。

| TF 卡信号 | ESP32-S3 N16R8 |
|---|---|
| CLK | GPIO15 |
| CMD | GPIO16 |
| DAT0 | GPIO17 |
| DAT1 | GPIO18 |
| DAT2 | GPIO21 |
| DAT3 | GPIO14 |
| VDD / GND | 3V3 / GND |

CMD 和 DAT0–DAT3 各用约 10 kΩ 上拉到 3V3。卡座已经带上拉时可沿用。
[Espressif SD 卡上拉说明](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/api-reference/peripherals/sd_pullup_requirements.html)

完整的 GPIO 定义见 [board_pins.h](ESP_drive/main/board_pins.h)。

#### USB 转串口

板上有 CH340N、CP210x 等 USB 转串口芯片时，直接用数据线接它对应的 USB 口。DevKitC-1 有两个 USB 口时，使用标注 **UART** 的口。固件运行时通过 **UART0、115200 8N1** 与 PC 通信。
[ESP32-S3 DevKitC-1 指南](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32s3/esp32-s3-devkitc-1/user_guide_v1.1.html)

使用外置 USB 转 TTL 时，选择 **3.3 V 逻辑电平**。开发板单独供电时，适配器只接下表三根线。

| USB 转 TTL | ESP32-S3 N16R8 |
|---|---|
| TXD | RX / GPIO44 |
| RXD | TX / GPIO43 |
| GND | GND |

### 2. Windows 烧录

#### 免安装烧录（使用发布包）

只烧录现成固件时，不需要安装 PlatformIO 或 ESP-IDF。发布包的
`release\DL_FW.bat` 会用随包的 esptool 烧录 `release\ESP_Firmware\` 中的
bootloader、分区表和应用镜像；本机需要 Python 3.7 或更新版本。

```bat
release\DL_FW.bat COM7
release\DL_FW.bat COM7 115200
release\DL_FW.bat --stage    :: 只从 ESP_drive 构建目录刷新 ESP_Firmware
```

默认烧录随包镜像。需要使用本地编译结果时先运行 `release\DL_FW.bat --stage`。

[网络与系统](release/NETWORK.md) 支持 2.4 GHz Wi-Fi 配网、自动重连、网络校时和 OTA。旧单分区设备须先通过 USB 刷入完整发布包，后续无线升级只选 `release/ESP_Firmware/firmware.bin`。

烧录前关闭占用
串口的串口助手、监视器或上位机连接。详见 `release/README.md`。

#### 从源码编译并烧录（PlatformIO）

1. 安装 VS Code 的 **PlatformIO IDE** 扩展，打开仓库里的 `ESP_drive/` 文件夹。
2. 用数据线连接开发板。在 PlatformIO 终端执行 `pio device list`，记下新增的 COM 口。烧录前关闭占用该端口的监视器、上位机连接或插件宿主。
3. 在 **Project Tasks** 里展开 `esp32s3_n16r8`，依次点 **Build → Upload → Monitor**。首次烧录使用 **Upload**，一并写入引导程序和分区表。

也可在 `ESP_drive/` 的 PlatformIO 终端执行以下命令，将 `COM7` 替换为实际串口。

```powershell
pio device list
pio run -e esp32s3_n16r8
pio run -e esp32s3_n16r8 -t upload --upload-port COM7
pio device monitor -e esp32s3_n16r8 --port COM7 --echo --eol LF
```

- **停在 `Connecting…`**：CH340N 手动下载版可按住 **BOOT**，轻按并松开 **RESET/EN**，再松开 **BOOT**，然后重试 Upload。ESP32-S3 下载时 GPIO46 应悬空或保持低电平。烧完若还停在下载模式，松开 BOOT 后单按 RESET 重启。
  [Espressif 下载模式说明](https://docs.espressif.com/projects/esptool/en/latest/esp32s3/advanced-topics/boot-mode-selection.html)
- **没有 COM 口**：在设备管理器确认插拔时是否出现新串口，再排查数据线、USB 口和板载转串口驱动。
- **编译报 `No module named 'idf_component_manager'`**：按构建日志确认虚拟环境路径，见 [PlatformIO 常见错误](ESP_drive/README.md#windows-首次配置缺少组件管理器)。原生 ESP-IDF 用户可用 [固件目录里的批处理](ESP_drive/README.md#原生-esp-idf)。

### 3. 准备资源并验证设备

将 `release/sdcard/` 里的内容复制到 FAT32 TF 卡根目录。确认卡上路径为 `config.txt`、`anim/`、`ui/` 和 `fonts/`。安全弹出卡，断电插卡后再开机。

在上位机 **设备** 页可直接发送下列指令。使用独立串口终端时，先在上位机断开连接，再以 115200 8N1、行尾 LF 发送。

| 发送 | 预期结果 |
|---|---|
| `cn:esp` | 回复 `bk:esp`，确认运行串口可用 |
| `cn:touch` | 回复 `bk:touch`，可核对三路基线和按下状态 |
| `sa:list` | 列出设备已加载的动画，核对编号和帧数 |
| `sa:0` | 播放示例动画 0。自定义工作区请换成上一步列出的编号 |

如果串口可用、S3 已加载动画且屏幕仍黑，先查 3V3、GND、BL 和 CS 的接线。使用长杜邦线时，可缩短 SPI 走线，或将 `board_pins.h` 的 S3 屏幕时钟从 80 MHz 降到 40 MHz 后重新编译测试。

### 4. 打开 Windows 上位机

双击 [Start_WebUI.bat](release/Start_WebUI.bat)，在本机打开 http://127.0.0.1:8765/ 。默认监听所有网卡，仅在可信网络使用。局域网页面可编辑和导出，本机页面还可控制串口和 Monitor。

1. 在「连接设备」选择 COM 口并点击「共享连接」，等待 ESP32 应答。旧版上位机请先断开，Monitor 可以保留。
2. 在「工作区」打开 TF 卡目录或读取设备配置。UART 只传文本。新增动画和图片请通过读卡器复制到卡上。
3. 在「插件管理」启动 Monitor，设置识别插件、响应插件、参数和连线。关闭 WebUI 后，Monitor 仍可独立运行。

### 旧版 Windows 上位机兼容说明

**换电脑恢复配置**：先连接 ESP32，在「设备」或「触摸事件」点击「读取设备配置」。没有本地工作区时可直接从「设备」进入。校验通过后确认替换，程序会备份已有文件到 `sdcard/config.txt.*.bak` 并重新加载。未保存的编辑会丢失，请提前保存。只读取设备当前挂载的 `config.txt`（最多 64 KiB），不会写卡。预览用的图片、动画帧、字体及独立界面文件请另从 TF 卡复制。需要支持 `cfg:read` 的固件，旧版可用读卡器将卡根目录的配置复制回本地。

**只改触摸事件、开机动作或播放参数时**，保存后点击「设备 → 发送配置」，通过 UART 更新 TF 卡上的 `config.txt`。需要支持 [配置传输协议](ESP_drive/README.md#更新-tf-卡配置) 的固件。新增素材仍需复制到卡上。

1. 打开 [PC_Assistant.exe](release/PC_Assistant.exe)，进入 **工作区 → 加载配置**。应用使用同级的 `sdcard/` 和 `PC_Monitor/`，使用发布包时请保留这两个目录。
2. 点击顶栏的 ESP32 连接状态进入 **设备** 页。COM 口留空可自动查找，也可填写实际端口后点 **连接**。如果独立的插件宿主正在使用串口，从托盘菜单退出宿主后再连接。
3. 在动画制作页导入 GIF 并导出到工作区。将资源复制到 TF 卡，断电插卡后开机，在动画预览页选中动画并点击「播放到设备」。

### 共享 ESP32 串口

同时更新 `PC_Assistant.exe` 和 `PC_Monitor/PC_Monitor.exe`，在同一 Windows 会话、同一账户和相同权限下运行。先启动任意一方并连接 ESP32，再启动另一方，自动扫描优先尝试已共享的端口。上位机「设备」页显示「与 Monitor 共享」。任一方退出，另一方仍可通信。烧录或使用第三方串口工具前，请断开上位机并从托盘退出 Monitor。

需要长期运行 M/R 插件时，在 `release/PC_Monitor/` 下运行：

```bat
PC_Monitor.exe
PC_Monitor.exe --console
PC_Monitor.exe --plugin-selftest
PC_Monitor.exe --demo HELLO
PC_Monitor.exe --demo-watch
```

双击 `PC_Monitor.exe` 后不会弹出控制台，只在通知区域（任务栏隐藏区）留一个与
PC_Assistant 相同的小图标：**右键**只有「重载」和「退出」，**双击**显示
黑底等宽字体的日志窗口（包含启动日志）。**点 X 只隐藏窗口，程序继续在
托盘运行**，退出必须使用右键菜单。`--console` 用于保持真实控制台可见的
调试模式。`PC_Monitor.exe` 默认自动扫描 COM 口并握手；`--plugin-selftest`
可离线检查插件；`--demo HELLO` 和 `--demo-watch` 用于有设备连接时测试
字母雨和金币雨。

---

## 插件化架构

```
┌──────────────────── Windows（PC）────────────────────┐
│  全局键盘钩子 / 前台窗口 / 全屏检测 / 空闲时间          │
│                        │                              │
│                PC_Monitor 宿主 PC_Monitor.exe          │
│   ┌────────────────────┴────────────────────┐         │
│   │ M 插件（监控型，并行分析）               │         │
│   │   activity → typing / browsing / game   │         │
│   │   watching → watching（全屏播放）        │         │
│   └────────────────────┬────────────────────┘         │
│            概率仲裁（最高且 ≥ 阈值）+ 冷却              │
│   ┌────────────────────┴────────────────────┐         │
│   │ R 插件（执行型）                         │         │
│   │   letter_rain → 打字字母雨               │         │
│   │   coin_rain   → 金币字母雨               │         │
│   └────────────────────┬────────────────────┘         │
│                        │ 串口 115200 8N1（cn:esp 握手）│
└────────────────────────┼──────────────────────────────┘
                         ▼
┌──────────────── ESP32-S3（设备）──────────────────────┐
│  ESP_drive 固件                                        │
│  指令：sa 动画 / su 界面 / ml 动态组件 / ev 用户事件    │
│  SD：config.txt + anim/*.espimg + ui/*.txt             │
│  LVGL + ST7789 240×240                                 │
└────────────────────────────────────────────────────────┘
```

### M / R 两类插件

| 类型 | 职责 | 生命周期 | 内置插件 |
|---|---|---|---|
| **M**（Monitor） | 周期分析用户行为，用 `report_probability()` 报告各模式概率 | 加载后常驻，按 `analysis_interval_ms` 并行分析 | `activity`、`watching` |
| **R**（Executor） | 被模式激活后执行动作（串口指令、动态组件等） | 仅当绑定模式胜出时启用，冷却后可能被停用 | `letter_rain`、`coin_rain`、`response` |

宿主每 `analysis_interval_ms`（默认 5 s）让所有 M 在独立线程中**并行分析**，
取概率最高且 ≥ `min_probability`（默认 50）的模式，启用该模式绑定的 R，
然后进入赢家 M 的 `cooldown_ms` 冷却。冷却期间 R 继续执行；冷却后若没有
新的高概率行为，则停掉当前 R（`always` 绑定除外）。

### 插件 ABI v4

插件是导出 `plugin_get_api()` 的 DLL，通过 `PC_Patch/include/plugin_api.h`
与宿主交互：

- `manifest`：`display_name` / `description` / `kind` / `inputs` / `outputs`，
  供 PC_Assistant 自动绘制 M/R 节点与端口
- 生命周期：`init → enable → on_key / on_tick / on_analyze → disable → shutdown`
- 宿主服务：`send_line`（发串口）、`is_connected`、`now_ms`、`log`、
  `report_probability`、`get_foreground`、`is_fullscreen`、`get_idle_ms`
- 插件独立配置 `<name>_config.json` 与 DLL 同目录，修改后 **2 秒内热重载**

M 的一个模式输出口只连接一个 R，一个 R 可被多个 M 连接；连线可附带
“行为激活设置”（先发串口指令 / 延时 / 等待串口返回，再启用 R）。

---

## 目录结构

```
PlugPet/
├─ ESP_drive/                 ESP32-S3 固件（在 VS Code 中打开此目录）
│  ├─ platformio.ini          PlatformIO 开发板、工具链与串口设置
│  ├─ boards/plugpet_n16r8.json  N16R8 板型定义
│  ├─ sdkconfig.defaults      Flash、PSRAM、LVGL 等 ESP-IDF 配置
│  ├─ partitions.csv          Flash 分区表
│  ├─ main/main.c             显示 / 配置 / 动画缓存 / LVGL / 串口 / 事件
│  ├─ main/board_pins.h       屏幕、SD 卡和触摸引脚
│  ├─ main/idf_component.yml  LVGL 依赖
│  └─ README.md               固件详细文档
│
├─ PC_Monitor/                M/R 插件宿主（托盘静默 + 日志窗口）
│  ├─ main.cpp                生命周期与自检入口
│  ├─ inc/ src/               键盘钩子 / 插件宿主 / 串口
│  ├─ config.json             M/R 列表、绑定、冷却、行为
│  └─ README.md               宿主与配置说明
│
├─ PC_Patch/                  插件源码
│  ├─ include/plugin_api.h    插件 ABI v4
│  ├─ M_patch/Activity Monitor/
│  ├─ M_patch/Watching Monitor/
│  ├─ R_patch/Letter Rain/
│  ├─ R_patch/Coin Rain/
│  └─ R_patch/Response/        可配置的通用响应 DLL
│
├─ PC_Assistant/              LCUI 图形化开发助手
│  ├─ app/                    界面、配置读写、动画/UI 预览、串口联调
│  ├─ include/ lib/ src/      LCUI 可编译子集
│  ├─ style/                  界面参考样式
│  ├─ build.bat               编译并复制 exe
│  └─ README.md               助手使用说明
│
├─ utils/                     资源与测试工具
│  ├─ img2esp.py              图片/帧序列 → .espimg
│  ├─ gif2img.py              GIF → 逐帧 PNG
│  ├─ sprite2img.py           精灵表切帧
│  ├─ DL_SD.bat / .ps1        旧固件的串口传输工具，当前固件已停用该协议
│  └─ UI_scan.bat / .ps1      UI 界面内存扫描
│
├─ assets/                    动画素材工程（GIF / 拆帧）
├─ document/功能指令表.xlsx   串口指令规范
├─ release/                   已装配的免编译运行包
│  ├─ PC_Assistant.exe
│  ├─ PC_Monitor/             PC_Monitor.exe + M/R 插件 + 配置
│  └─ sdcard/                 SD 卡内容 + 助手工作副本（单一来源）
│     ├─ config.txt           索引配置（动画 / 图片 / UI / 事件 / 常驻）
│     ├─ anim/                7 组 .espimg 动画
│     ├─ ui/                  7 个描述型界面（clock / sysinfo / 测试页）
│     └─ img/  fonts/  sys/   预留图片、LVGL 字体盘、系统文件
├─ build_release.bat          构建上位机、宿主和 5 个插件并装配
├─ LICENSE                    Apache-2.0
└─ README.md
```

---

## Windows 从源码构建

```bat
:: 编译上位机、宿主及 5 个插件，输出到 release\
build_release.bat
build_release.bat "D:\PlugPet 发布"

:: 单独构建 PC_Monitor（从 Git Bash 调用时需显式指定 SHELL）
cd PC_Monitor
make SHELL=cmd.exe

:: PC_Assistant
cd PC_Assistant
build.bat
```

发布脚本先构建上位机、宿主和插件，再更新输出目录。已有的插件配置、
监控配置和 `sdcard` 会保留。各批处理入口用 `--help` 查看参数。

---

## 设备端：SD 配置驱动的显示系统

### config.txt

INI 风格，`#` / `;` 开头为注释，路径相对 SD 卡根目录：

```ini
[system]
bg=000000
mirror=              ; 屏幕硬件镜像：x / y / xy，留空不镜像

[always]
lab=anim:1           ; 常驻资源：上电预加载，ul 不可卸载

[anim:0]             ; 对应串口 sa:0
name=idle
dir=anim/neco_idle
frames=10
w=144
h=163
t=100                ; ms/帧

[ui:0]               ; 描述型界面，su:0 显示
name=clock
dir=ui/clock.txt
lv=1                 ; 1=在动图上面，0=在动图下面

[event]              ; 触摸事件绑定串口指令
touchLD=[sa:1,6,70,x,2,,,b],[ul:all]
```

- 动画最多 16 个（`[anim:0..15]`），静态图 8 个，UI 界面 8 个
- 动画帧缓存全放 PSRAM，切换动画零 SD I/O；缓存上限 6 MB，LRU 淘汰
- `.espimg` = 32 B 头（`ESPI` magic / 尺寸 / CRC32 / 格式）+ 像素；
  `format=0` 为 RGB565，`format=1` 为 RGB565 + alpha8（透明背景）

### 常用串口指令

| 指令 | 作用 |
|---|---|
| `sa:<idx>[,x,y,m,times,stop,clean[,back]]` | 播放动画：位置 / 镜像 / 次数 / 暂停帧 / 清除帧 / 播完回包 |
| `sa:stop` / `sa:list` | 停止播放 / 列出动画与缓存状态 |
| `pl:anim,<n>` / `ul:anim,<n>` | 预加载 / 卸载动画（`anim` 可分片后台加载） |
| `ul:all` / `ul:n,<class>,<num>` | 清空非常驻资源 / 只保留指定资源 |
| `su:<idx>[,<lv>]` | 显示描述型 UI，可临时覆盖图层 |
| `ml:c,<num>,<kind>,<属性>,<mov>,<lv>,<ak>` | 创建/修改动态 LVGL 组件（字母雨、金币雨） |
| `ml:k,<num>` / `ml:k,all` | 销毁动态组件 |
| `ev:<0..12>` | 触发用户事件（L/M/R 的 U/D/B/O、upSD） |
| `cn:ram` / `cn:esp` | 查询 PSRAM / 握手（回 `bk:esp`） |
| `sr` | 重读 `config.txt` 并重建控件 |

固定命令最后字符到达即执行；参数命令在最后字节后 **50 ms 静默**提交，
无需回车。完整规范见 `document/功能指令表.xlsx`。

### 描述型 UI

`release/sdcard/ui/*.txt` 用 `key=value` 描述整屏 240×240 界面，支持
`[rect]` `[label]` `[image]` `[bar]` `[arc]` `[line]` `[button]`，
颜色、透明度、圆角、字体（Montserrat 14–32）、对齐、长文本模式、RTC
时间等。上电和 `sr` 不会创建这些界面，只有 `su:X` 时才按需加载，
`ul:ui,X` 可完全卸载。

### 资源流水线

```bat
:: 逐帧 PNG → .espimg
.venv\Scripts\python.exe utils\img2esp.py assets\Neco_Arc\neco_idle release\sdcard\anim\neco_idle -q

:: GIF → 逐帧 PNG
.venv\Scripts\python.exe utils\gif2img.py assets\Neco_Arc\gif\xxx.gif assets\Neco_Arc\gif\xxx

:: 精灵表按帧宽高切片
.venv\Scripts\python.exe utils\sprite2img.py sheet.png temp\sprite test --frame 72x81 --interval 100
```

命令行脚本使用项目 `.venv` 和 Pillow。PC_Assistant 的动画制作页可独立
导入 GIF、PNG/JPEG/BMP 等格式，生成 `.espimg` 并写入 `config.txt`。

---

## PC_Assistant 功能

| 页面 | 能力 |
|---|---|
| **工作区** | 加载 `release/sdcard/config.txt`，查看动画、界面与触摸事件的数量，打开工作目录 |
| **设备** | 连接或断开串口、打开资源目录、查询动画、停止播放、手动发送命令和复制日志 |
| **动画助手** | 按 240×240 等比预览、悬停首帧、改间隔保存、删除动画；GIF / 图片序列导出 `.espimg` 并追加 `[anim:X]` |
| **UI 预览** | 预览 `ui/*.txt`，编辑仪表范围及当前值，切换图层 |
| **触摸事件** | 编辑 13 个事件的 D/U/B/O 指令，通过预览框按钮模拟触摸 |
| **监控助手** | M/R 节点图形化连线、插件配置和运行、行为激活设置、ESP32 自动连接与 `ml` 真机测试 |
| **联调检查** | 检查配置文件和资源引用，查看监控配置与当前串口连接 |

此外侧栏底部有常驻 **指令编辑器**，可按协议生成 `sa` / `ml` / `su` /
`pl` / `ul` / `cn` 等指令，复制或绑定到用户事件。

---

## 用插件配置打字动画

先把待机动画和打字动画复制到 TF 卡。在 **监控助手** 选中 **通用响应** 节点，分别设置激活、停止输入和退出时的动作。点击「动画」或「界面」可轮换工作区资源，也可以粘贴指令编辑器生成的命令。将等待时间设为 `5000` 毫秒，点击 **保存响应**。

点击活动监控的输出口，再点击通用响应的 **打字** 输入口，即可将这条连接从字母雨改为通用响应。运行插件宿主后，识别到打字模式时播放激活动画。停止按键 5 秒后执行延时动作，再次输入时重新激活。宿主切换模式并停用插件时执行退出动作。详见 [通用响应配置](PC_Patch/README.md#通用响应)。

## PC_Monitor 配置要点

`config.json`（与 `PC_Monitor.exe` 同目录）：

```json
{
  "analysis_interval_ms": 5000,
  "min_probability": 50,
  "monitors": [
    { "name": "activity", "dll": "M_patch\\activity\\m_activity.dll",
      "enabled": true, "cooldown_ms": 10000, "persist": false }
  ],
  "executors": [
    { "name": "letter_rain", "dll": "R_patch\\letter_rain\\letter_rain.dll",
      "enabled": true }
  ],
  "bindings": { "typing": ["letter_rain"] },
  "links": [
    { "monitor": "activity", "mode": "typing", "exec": "letter_rain" }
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

- **`bindings`**：模式 → R 列表；存在 `links` 时优先按 `(monitor, mode)` 精确匹配
- **`behaviors`**：M 命中后、启用 R 前顺序执行 `serial` / `delay` / `wait_serial` / `log`
- **`persist`**：分析失败时是否沿用上次 R（PC_Assistant 的“分析失败沿用”开关）
- 任一 `config.json` 或 `<name>_config.json` 改动后 **2 秒内热重载**
- 常驻空闲实测：CPU ≈ 0，工作集 ≈ 4.7 MB，私有内存 ≈ 1.29 MB，6 线程

---

## 硬件

主控 **ESP32-S3 N16R8**（16 MB flash / 8 MB Octal PSRAM）。

| GPIO | 信号 | 外设 |
|---|---|---|
| 12 / 11 / 10 / 9 / 8 / 3 | SCLK / MOSI / CS / DC / RST / BL | ST7789 240×240 SPI 屏（SPI2_HOST） |
| 15 / 16 | CLK / CMD | SD 卡 SDIO 4-bit |
| 17 / 18 / 21 / 14 | D0 / D1 / D2 / D3 | SD 卡 SDIO 4-bit |
| 4 / 5 / 6 | TOUCH1 / 2 / 3 | 电容触摸（左 / 中 / 右） |

- 固件环境：PlatformIO 使用 ESP-IDF v5.4.2，原生构建使用 v5.4.4。CPU 240 MHz，应用分区 4032 KiB，Flash 资源分区 12 MiB。
- SDIO 使用 FAT32（不支持 exFAT），挂载失败不会自动格式化
- 串口 UART0 115200 8N1；烧录时注意关闭占用 COM 口的串口助手

---

## 已知限制

- **中文显示**：固件不编译中文字库，`font=` 仅 Montserrat ASCII；
  个别汉字/图标建议转成 `.espimg` 用 `[image]` 显示
- **RTC**：使用 ESP32 内部 RTC，无电池，掉电后需主机用 `cn:rtc` 重设时间
- **输入法**：PC 端低级键盘钩子看到的是物理按键，拼音输入会被当作打字
- **权限**：普通权限收不到管理员程序窗口的按键
- **全屏游戏**：建议在 `activity_config.json` 的 `game_exe` 中显式配置，
  否则可能被 Watching 的通用全屏概率命中

---

## 相关文档

- [固件配置、串口指令与 LVGL 显示](ESP_drive/README.md)
- [插件宿主时序与配置](PC_Monitor/README.md)
- [M/R 插件开发与 ABI](PC_Patch/README.md)
- [图形化助手各页面说明](PC_Assistant/README.md)
- [串口功能指令表（Excel）](document/功能指令表.xlsx)

维护者在本地提交后，可以用仓库根目录的 `push_git.bat` 推送两个仓库。指定 `pre` 或 `main` 参数可分别推送到 `yukModule/PlugPet:pre` 或 `ChlorophyTeio/PlugPet-pre:main`。

## License

[Apache-2.0](LICENSE)
