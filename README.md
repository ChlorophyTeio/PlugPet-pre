# PlugPet — 插件化 ESP32-S3 电子桌宠

> **声明**
>
> - 本项目在开发与 README 编写过程中使用了 AI 辅助。
> - WebUI 使用 Vue 和 TypeScript。

PlugPet 是一款基于 ESP32-S3 的插件化桌宠。Windows 端的 **M 插件**识别打字、观影等行为，**R 插件**决定如何响应。宿主通过 UART 发送文本指令，ESP32 从 TF 卡读取动画和 UI，在 240 × 240 屏幕上显示。

换外观时，在上位机编辑资源并复制到 TF 卡，无需重新编译。改行为时，调整插件绑定或替换 Windows DLL，无需重新烧录 ESP32。

| 我想做什么 | 从哪里开始 |
|---|---|
| 第一次组装 ESP32-S3 N16R8 和 ST7789 屏幕 | [接线与烧录](#快速上手) |
| 已有固件，播放自己的 GIF | [WebUI 素材制作](PlugPet/PP_Assistant/README.md#制作素材并在设备播放) |
| 直接使用 Windows 发布包 | [发布目录使用说明](release/README.md) |
| 为桌宠添加新行为 | [M/R 插件开发](PlugPet/PP_Patch/README.md) · [宿主配置](PlugPet/PP_Monitor/README.md) |

---

[接线与烧录](#快速上手) · [WebUI 使用说明](PlugPet/PP_Assistant/README.md) · [固件与串口指令](PlugPet/PP_drive/README.md) · [更新日志](CHANGELOG.md)

外壳模型、打印方向及触摸铜箔位置见[外壳装配说明](document/shell/README.md)。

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

完整的 GPIO 定义见 [board_pins.h](PlugPet/PP_drive/main/board_pins.h)。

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

Windows 10/11 x64 解压发布包后双击 `release/PlugPetFlash.exe`，选择正式固件、串口并确认。已内置 Python、esptool 和固件，无需另装开发环境。也可以在命令行直接指定串口。

```bat
release\PlugPetFlash.exe COM7
release\PlugPetFlash.exe COM7 115200
release\PlugPetFlash.exe --stage    :: 只从 PP_drive 构建目录刷新 PP_Firmware
```

默认烧录随包镜像。需要使用本地编译结果时先运行 `release\PlugPetFlash.exe --stage`。

[网络与系统](release/NETWORK.md) 支持 2.4 GHz Wi-Fi 配网、自动重连、网络校时和 OTA。旧单分区设备须先通过 USB 刷入完整发布包，后续无线升级只选 `release/PP_Firmware/firmware.bin`。

烧录前关闭占用
串口的串口助手、监视器或上位机连接。详见 `release/README.md`。

#### 从源码编译并烧录（PlatformIO）

1. 安装 VS Code 的 **PlatformIO IDE** 扩展，打开仓库里的 `PlugPet/PP_drive/` 文件夹。
2. 用数据线连接开发板。在 PlatformIO 终端执行 `pio device list`，记下新增的 COM 口。烧录前关闭占用该端口的监视器、上位机连接或插件宿主。
3. 在 **Project Tasks** 里展开 `esp32s3_n16r8`，依次点 **Build → Upload → Monitor**。首次烧录使用 **Upload**，一并写入引导程序和分区表。

也可在 `PlugPet/PP_drive/` 的 PlatformIO 终端执行以下命令，将 `COM7` 替换为实际串口。

```powershell
pio device list
pio run -e esp32s3_n16r8
pio run -e esp32s3_n16r8 -t upload --upload-port COM7
pio device monitor -e esp32s3_n16r8 --port COM7 --echo --eol LF
```

- **停在 `Connecting…`**：CH340N 手动下载版可按住 **BOOT**，轻按并松开 **RESET/EN**，再松开 **BOOT**，然后重试 Upload。ESP32-S3 下载时 GPIO46 应悬空或保持低电平。烧完若还停在下载模式，松开 BOOT 后单按 RESET 重启。
  [Espressif 下载模式说明](https://docs.espressif.com/projects/esptool/en/latest/esp32s3/advanced-topics/boot-mode-selection.html)
- **没有 COM 口**：在设备管理器确认插拔时是否出现新串口，再排查数据线、USB 口和板载转串口驱动。
- **编译报 `No module named 'idf_component_manager'`**：按构建日志确认虚拟环境路径，见 [PlatformIO 常见错误](PlugPet/PP_drive/README.md#windows-首次配置缺少组件管理器)。原生 ESP-IDF 用户可用 [固件目录里的批处理](PlugPet/PP_drive/README.md#原生-esp-idf)。

### 3. 准备资源并验证设备

将 `release/sdcard/` 里的内容复制到 FAT32 TF 卡根目录。确认卡上路径为 `config.txt`、`anim/`、`ui/` 和 `fonts/`。安全弹出卡，断电插卡后再开机。

在 WebUI **串口终端** 页可直接发送下列指令。使用独立串口终端时，先在上位机断开连接，再以 115200 8N1、行尾 LF 发送。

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

### 共享 ESP32 串口

在同一 Windows 会话和账户下，以相同权限启动 WebUI 与 Monitor。在 WebUI 选择「共享连接」共用串口。烧录前请断开 WebUI 并从托盘退出 Monitor。

需要长期运行 M/R 插件时，在 `release/PP_Monitor/` 下运行：

```bat
PP_Monitor.exe
PP_Monitor.exe --console
PP_Monitor.exe --plugin-selftest
PP_Monitor.exe --demo HELLO
PP_Monitor.exe --demo-watch
```

双击 `PP_Monitor.exe` 后不会弹出控制台，只在通知区域（任务栏隐藏区）显示右下角带摄像机标记的独立图标：**右键**只有「重载」和「退出」，**双击**显示
黑底等宽字体的日志窗口（包含启动日志）。**点 X 只隐藏窗口，程序继续在
托盘运行**，退出必须使用右键菜单。把 `config.json` 顶层的
`"hidden_start"` 设为 `true` 后改为全隐藏启动：没有托盘图标和窗口，
启动时会关闭同一路径的旧实例并保留新实例，只能从任务管理器结束进程；
该开关只在启动时读取。`--console` 用于保持真实控制台可见的
调试模式。`PP_Monitor.exe` 默认自动扫描 COM 口并握手；`--plugin-selftest`
可离线检查插件；`--demo HELLO` 和 `--demo-watch` 用于有设备连接时测试
打字模式和观影模式。

---

## 插件化架构

```
┌──────────────────── Windows（PC）────────────────────┐
│  全局键盘钩子 / 前台窗口 / 全屏检测 / 空闲时间          │
│                        │                              │
│                PP_Monitor 宿主 PP_Monitor.exe          │
│   ┌────────────────────┴────────────────────┐         │
│   │ M 插件（监控型，并行分析）               │         │
│   │   activity → typing / browsing / game   │         │
│   │   watching → watching（全屏播放）        │         │
│   └────────────────────┬────────────────────┘         │
│            概率仲裁（最高且 ≥ 阈值）+ 冷却              │
│   ┌────────────────────┴────────────────────┐         │
│   │ R 插件（执行型）                         │         │
│   │   typewriter  → 打字机（三行滚动）       │         │
│   │   letter_rain → 打字字母雨               │         │
│   │   coin_rain   → 金币字母雨               │         │
│   └────────────────────┬────────────────────┘         │
│                        │ 串口 115200 8N1（cn:esp 握手）│
└────────────────────────┼──────────────────────────────┘
                         ▼
┌──────────────── ESP32-S3（设备）──────────────────────┐
│  PP_drive 固件                                        │
│  指令：sa 动画 / su 界面 / ml 动态组件 / ev 用户事件    │
│  SD：config.txt + anim/*.espimg + ui/*.txt             │
│  LVGL + ST7789 240×240                                 │
└────────────────────────────────────────────────────────┘
```

### M / R 两类插件

| 类型 | 职责 | 生命周期 | 内置插件 |
|---|---|---|---|
| **M**（Monitor） | 周期分析用户行为，用 `report_probability()` 报告各模式概率 | 加载后常驻，按 `analysis_interval_ms` 并行分析 | `activity`、`watching` |
| **R**（Executor） | 被模式激活后执行动作（串口指令、动态组件等） | 仅当绑定模式胜出时启用，冷却后可能被停用 | `typewriter`、`letter_rain`、`coin_rain`、`response` |

宿主每 `analysis_interval_ms`（默认 5 s）让所有 M 在独立线程中**并行分析**，
取概率最高且 ≥ `min_probability`（默认 50）的模式，启用该模式绑定的 R，
然后进入赢家 M 的 `cooldown_ms` 冷却。冷却期间 R 继续执行；冷却后若没有
新的高概率行为，则停掉当前 R（`always` 绑定除外）。

### 插件 ABI v4

插件是导出 `plugin_get_api()` 的 DLL，通过 `PlugPet/PP_Patch/include/plugin_api.h`
与宿主交互：

- `manifest`：`display_name` / `description` / `kind` / `inputs` / `outputs`，
  供 PP_Assistant 自动绘制 M/R 节点与端口
- 生命周期：`init → enable → on_key / on_tick / on_analyze → disable → shutdown`
- 宿主服务：`send_line`（发串口）、`is_connected`、`now_ms`、`log`、
  `report_probability`、`get_foreground`、`is_fullscreen`、`get_idle_ms`
- 插件独立配置 `<name>_config.json` 与 DLL 同目录，修改后 **2 秒内热重载**

M 的一个模式输出口只连接一个 R，一个 R 可被多个 M 连接；连线可附带
“行为激活设置”（先发串口指令 / 延时 / 等待串口返回，再启用 R）。

---

## 目录结构

```
仓库根目录/
├─ PlugPet/                   固件与 Windows 程序源码
│  ├─ PP_drive/              ESP32-S3 固件，PlatformIO 与 ESP-IDF 在此构建
│  ├─ PP_Tray/                托盘与更新模块
│  ├─ PP_Assistant/           Vue 编辑器、本机服务及串口桥接
│  ├─ PP_Monitor/             Windows 插件宿主
│  └─ PP_Patch/               插件 ABI、示例及 M/R 插件源码
├─ shared/                    上位机与宿主共享的串口代码
├─ shell/                     SolidWorks 零件、装配体和 STL 打印模型
├─ document/shell/            外壳装配说明和铜箔裁切模板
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
│  ├─ Start_WebUI.bat         上位机入口
│  ├─ PP_Monitor/             PP_Monitor.exe + M/R 插件 + 配置
│  └─ sdcard/                 SD 卡内容 + 助手工作副本（单一来源）
│     ├─ config.txt           索引配置（动画 / 图片 / UI / 事件 / 常驻）
│     ├─ anim/                8 组 .espimg 动画
│     ├─ ui/                  7 个描述型界面（clock / sysinfo / 测试页）
│     └─ img/  fonts/  sys/   预留图片、LVGL 字体盘、系统文件
├─ build_release.bat          构建上位机、宿主和 6 个插件并装配
├─ LICENSE                    Apache-2.0
└─ README.md
```

---

## Windows 从源码构建

```bat
:: 以下命令均从仓库根目录执行。修改前端后先更新 HTML
pushd PlugPet\PP_Assistant
call npm ci
call npm run build
popd

:: 编译上位机、宿主及 6 个插件，输出到 release\
build_release.bat
build_release.bat "D:\PlugPet 发布"

:: 单独构建 PP_Monitor（从 Git Bash 调用时需显式指定 SHELL）
pushd PlugPet\PP_Monitor
make SHELL=cmd.exe
popd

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
- 短动画整段缓存到 PSRAM；较大但能完整放入缓存预算的 RGBA 动画（每像素 3 字节）改为紧凑全帧缓存，将 RGB565 与压缩后的 alpha 通道分开存放，播放时在内存中解码并直接写出各镜像方向，下一帧在刷屏等待期间预解码，不再逐帧读卡。仍然放不下的超大动画用两块缓冲从 TF 卡流式播放。缓存总上限 6 MB，LRU 淘汰；放不下或分配失败时回退流式播放
- `.espimg` = 32 B 头（`ESPI` magic / 尺寸 / CRC32 / 格式）+ 像素；
  `format=0` 为 RGB565，`format=1` 为 RGB565 + alpha8（透明背景）

### 常用串口指令

| 指令 | 作用 |
|---|---|
| `sa:<idx>[,x,y,m,times,stop,clean[,back[,ov]]]` | 播放动画：位置 / 镜像 / 次数 / 暂停帧 / 清除帧 / 播完回包 / `ov=1` 保留上一画面叠加 |
| `sa:stop` / `sa:list` | 停止播放 / 列出动画与缓存状态 |
| `pl:img,<n>,<x>,<y>,<w>,<h>,<m>,<ov>` | 显示图片；空位置用配置值，宽高为 0 用原尺寸，`ov=1` 保留上一画面叠加 |
| `pl:anim,<n>` / `ul:anim,<n>` | 预加载 / 卸载动画（`anim` 可分片后台加载） |
| `ul:all` / `ul:n,<class>,<num>` | 清空非常驻资源 / 只保留指定资源 |
| `su:<idx>[,<lv>[,<ov>[,<x>,<y>]]]` | 显示描述型 UI，可临时覆盖图层；`ov=1` 保留当前画面并叠在最前 |
| `clr:<ui\|anim\|img\|all>` | 仅隐藏全部界面 / 动画和冻结叠加快照 / 图片 / 全部画面，不卸载资源或动态组件 |
| `ml:c,<num>,<kind>,<属性>,<mov>,<lv>,<ak>` | 创建/修改动态 LVGL 组件（打字机、字母雨、金币雨） |
| `ml:k,<num>` / `ml:k,all` | 销毁动态组件 |
| `ev:<0..12>` | 触发用户事件（L/M/R 的 U/D/B/O、upSD） |
| `cn:ram` / `cn:esp` | 查询 PSRAM / 握手（回 `bk:esp`） |
| `sr` | 重读 `config.txt` 并重建控件 |

固定命令最后字符到达即执行；参数命令在最后字节后 **50 ms 静默**提交，
无需回车。完整规范见 `document/功能指令表.xlsx`。

### 描述型 UI

`release/sdcard/ui/*.txt` 用 `key=value` 描述整屏 240×240 界面，支持
`[rect]` `[label]` `[image]` `[bar]` `[arc]` `[line]` `[button]`，
颜色、透明度、圆角、字体（Montserrat 14–32）、对齐、长文本模式和实时
信号等。文字、按钮可显示日期时间或设备指标，进度条和圆弧可自动显示 CPU、
RAM、PSRAM、Flash 或 Wi-Fi 百分比；信号字段为 `signal=clock|cpu|ram|psram|flash|wifi`。上电和 `sr` 不会创建这些界面，只有 `su:X` 时才按需加载，
`ul:ui,X` 可完全卸载。

控件还可设 `rotate=0..359`（顺时针）和 `mirror=x|y|xy`，绕控件图层框中心先镜像再旋转；实时信号、角点缩放、设备端快照渲染与旧工程默认值保持兼容。控件变换字段需要 ppnet-261207 或更新固件，整屏显示方向仍由系统设置控制。

无线投屏与 Windows 后台串流可在投屏前开启「背景抠色」，透明区域在设备上显示为黑色；投屏显示期间暂时遮住桌宠，停止或断线后恢复。具体网络说明见 [投屏与后台串流](release/NETWORK.md)。

### 资源流水线

```bat
:: 逐帧 PNG → .espimg
.venv\Scripts\python.exe utils\img2esp.py assets\Neco_Arc\neco_idle release\sdcard\anim\neco_idle -q

:: GIF → 逐帧 PNG
.venv\Scripts\python.exe utils\gif2img.py assets\Neco_Arc\gif\xxx.gif assets\Neco_Arc\gif\xxx

:: 精灵表按帧宽高切片
.venv\Scripts\python.exe utils\sprite2img.py sheet.png temp\sprite test --frame 72x81 --interval 100
```

命令行脚本使用项目 `.venv` 和 Pillow。PP_Assistant 的动画制作页可独立
导入 GIF、PNG/JPEG/BMP 等格式，生成 `.espimg` 并写入 `config.txt`。

---


## 用插件配置打字动画

发布包默认把活动监控的打字模式连接到[打字机](PlugPet/PP_Patch/R_patch/Typewriter/README.md)。将 `release/sdcard/` 中的配置和素材同步到 TF 卡，打开「插件管理 → 插件参数 → 打字机」设置动画编号、字号、文字颜色、文本框底色、边框颜色和背景透明度。固件 261221 起支持三行整体上滚。插件会显示全局按键，输入敏感信息前请暂停监控。

只需要切换动画时，可在响应连线中改接[通用响应](PlugPet/PP_Patch/README.md#通用响应)，再设置进入、延迟和退出指令。

## PP_Monitor 配置要点

`config.json`（与 `PP_Monitor.exe` 同目录）：

```json
{
  "hidden_start": false,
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

- **`hidden_start`**：`true` 时全隐藏启动——不显示托盘图标和窗口（只能在任务管理器结束），启动时自动关闭同一路径的旧实例并保留新实例
- **`bindings`**：模式 → R 列表；存在 `links` 时优先按 `(monitor, mode)` 精确匹配
- **`behaviors`**：M 命中后、启用 R 前顺序执行 `serial` / `delay` / `wait_serial` / `log`
- **`persist`**：分析失败时是否沿用上次 R（PP_Assistant 的“分析失败沿用”开关）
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

- [固件配置、串口指令与 LVGL 显示](PlugPet/PP_drive/README.md)
- [插件宿主时序与配置](PlugPet/PP_Monitor/README.md)
- [M/R 插件开发与 ABI](PlugPet/PP_Patch/README.md)
- [图形化助手各页面说明](PlugPet/PP_Assistant/README.md)
- [串口功能指令表（Excel）](document/功能指令表.xlsx)

维护者在本地提交后，可以用仓库根目录的 `push_git.bat` 推送两个仓库。指定 `pre` 或 `main` 参数可分别推送到 `yukModule/PlugPet:pre` 或 `ChlorophyTeio/PlugPet-pre:main`。

## License

[Apache-2.0](LICENSE)
