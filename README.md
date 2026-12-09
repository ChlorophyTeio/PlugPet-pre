# PlugPet — 插件化 ESP32-S3 电子桌宠

> **声明**
>
> - 本项目在开发与 README 编写过程中使用了 AI 辅助。
> - 上位机图形界面基于 [LCUI](https://github.com/lc-soft/LCUI) 开发。

一个把**插件化设计**带进 ESP32 桌宠的项目：设备端固件由 SD 卡配置驱动，PC 端用 **M/R 插件宿主**识别用户行为并实时下发指令，配套图形化助手完成动画、UI、事件与监控配置。

- **设备端**：ESP32-S3 N16R8 + ST7789 240×240 + SD 卡，LVGL 8.4
- **PC 端**：Win32 插件宿主（监控 M / 执行 R）+ LCUI 开发调试助手
- **核心思路**：设备只管“显示 + 执行指令”，行为识别与响应全部做成可插拔
  的 DLL；改动画/UI 不用重新编译，改行为不用重新烧录

---

构建验证和实机验收见[项目检查](document/项目检查.md)，功能变更见[更新日志](CHANGELOG.md)。

## 插件化架构

```
┌──────────────────── Windows（PC）────────────────────┐
│  全局键盘钩子 / 前台窗口 / 全屏检测 / 空闲时间          │
│                        │                              │
│                PC_Monitor 宿主 main.exe                │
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
| **R**（Executor） | 被模式激活后执行动作（串口指令、动态组件等） | 仅当绑定模式胜出时启用，冷却后可能被停用 | `letter_rain`、`coin_rain` |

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
├─ PC_Monitor/                M/R 插件宿主（Win32 控制台）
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
│  └─ R_patch/Coin Rain/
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
│  ├─ DL_SD.bat / .ps1        串口同步资源到 TF 卡或 Flash（源目录 release\sdcard）
│  └─ UI_scan.bat / .ps1      UI 界面内存扫描
│
├─ assets/                    动画素材工程（GIF / 拆帧）
├─ document/功能指令表.xlsx   串口指令规范
├─ release/                   已装配的免编译运行包
│  ├─ PC_Assistant.exe
│  ├─ PC_Monitor/             main.exe + M/R 插件 + 配置
│  └─ sdcard/                 SD 卡内容 + 助手工作副本（单一来源）
│     ├─ config.txt           索引配置（动画 / 图片 / UI / 事件 / 常驻）
│     ├─ anim/                7 组 .espimg 动画
│     ├─ ui/                  7 个描述型界面（clock / sysinfo / 测试页）
│     └─ img/  fonts/  sys/   预留图片、LVGL 字体盘、系统文件
├─ build_release.bat          一键编译 4 个插件 + 宿主并装配
├─ LICENSE                    Apache-2.0
└─ README.md
```

---

## 快速上手

### 1. 烧录固件

1. 在 VS Code 安装 **PlatformIO IDE** 扩展，用 **打开文件夹**打开 `ESP_drive/`。
2. 在 PlatformIO 的 **Project Tasks → esp32s3_n16r8** 选择 **Build**。首次编译会下载 ESP-IDF、工具链和 LVGL。
3. 用 USB 连接开发板，关闭占用 COM 口的上位机或串口工具，选择 **Upload** 烧录，再用 **Monitor** 查看日志（115200）。

也可以在 `ESP_drive/` 的 PlatformIO 终端运行。把 `COM7` 替换成实际端口。

```sh
pio run
pio device list
pio run -t upload --upload-port COM7
pio device monitor --port COM7
```

CH340N 板若无法自动进入下载模式，按住 **BOOT**，按一下 **RESET**，松开 **BOOT** 后再上传。原生 ESP-IDF 的编译方式和产物位置见 [固件文档](ESP_drive/README.md#编译--烧录--监视)。

临时使用普通 ESP32-WROOM-32 时，选 **esp32_wroom32**。该环境使用独立 pinout 和轻量资源，接线与测试见 [WROOM-32 说明](ESP_drive/README.md#临时使用-esp32-wroom-32)。

### 2. 准备设备资源

没有 TF 卡时，从 VS Code 用 **Upload** 烧录一次新固件和分区表。设备会挂载板载 Flash 中的 12 MiB 资源分区。重启并关闭串口监视后，在仓库根目录运行：

```bat
utils\DL_SD.bat COM7 -Full
```

把 `COM7` 换成 CH340N 的实际端口。首次同步约需 8 分钟，随后设备会重新加载配置。以后更新同一台设备可省略 `-Full`，切换介质或设备后再次使用 `-Full`。

插有可挂载的 FAT32 TF 卡时，固件优先使用 TF 卡。可直接把 `release/sdcard/` 的内容复制到卡根目录：

```
/config.txt
/anim/neco_idle/neco_idle_0..9.espimg
/anim/neco_fly/...
/ui/clock.txt ...
```

设备上电读取 `config.txt`；改动后发 `sr` 即可热重载，**无需重新烧录**。
日常更新推荐选择性热更新（只传 CRC 变化的文件，不清空 SD）：

```bat
utils\DL_SD.bat COM6
```

脚本默认以 `release\sdcard\` 为源目录（找不到时回退仓库根 `sdcard\`），
同步前查询当前设备上各文件的大小和 CRC32，只有缺失或内容不同的文件才会传输。
`-Full` 跳过比较并重传全部文件。旧固件会执行全量传输。

### 3. 运行 PC_Monitor

发布包里已装配好，直接双击或命令行运行：

```bat
cd release\PC_Monitor
main.exe                 :: 常驻运行，Ctrl+C 退出
main.exe --plugin-selftest
main.exe --demo HELLO    :: 真机联调：注入按键
main.exe --demo-watch    :: 真机联调：模拟全屏观影
```

宿主会自动扫描 COM 口并用 `cn:esp → bk:esp` 握手绑定设备；串口被
UartAssist 等占用时打印 `cannot open` 但继续运行。

默认行为：

| 识别到的行为 | 启用的 R | 效果 |
|---|---|---|
| 连续打字（5 s 内 ≥ 3 键） | `letter_rain` | 屏幕掉落字母 |
| 全屏播放（播放器/浏览器等） | `coin_rain` | 掉落金色圆形白字金币 |

### 4. 运行 PC_Assistant

```bat
release\PC_Assistant.exe
```

首次进入先点 **工作区 → 加载配置**。也可以直接打开 **联调检查**查看
所需文件和串口状态。助手读写程序目录下的 `sdcard\`，改完再用
`DL_SD.bat` 同步到设备。

### 5. 从源码构建

```bat
:: 编译上位机、宿主及 4 个插件，输出到 release\
build_release.bat

:: 单独构建 PC_Monitor（从 Git Bash 调用时需显式指定 SHELL）
cd PC_Monitor
make SHELL=cmd.exe

:: PC_Assistant
cd PC_Assistant
build.bat
```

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
| **动画助手** | 按 240×240 等比预览、悬停首帧、改间隔保存、删除动画；GIF / 图片序列导出 `.espimg` 并追加 `[anim:X]` |
| **UI 预览** | 预览 `ui/*.txt`，编辑仪表范围及当前值，切换图层 |
| **触摸事件** | 编辑 13 个事件的 D/U/B/O 指令，通过预览框按钮模拟触摸 |
| **监控助手** | M/R 节点图形化连线、插件配置和运行、行为激活设置、ESP32 自动连接与 `ml` 真机测试 |
| **联调检查** | 检查配置文件和资源引用，查看监控配置与当前串口连接 |

此外侧栏底部有常驻 **指令编辑器**，可按协议生成 `sa` / `ml` / `su` /
`pl` / `ul` / `cn` 等指令，复制或绑定到用户事件。

---

## PC_Monitor 配置要点

`config.json`（与 `main.exe` 同目录）：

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

- `ESP_drive/README.md` — 固件配置、串口指令、缓存与 LVGL 细节
- `PC_Monitor/README.md` — 宿主时序、`config.json`、串口协议
- `PC_Patch/README.md` — M/R 插件开发与 ABI
- `PC_Assistant/README.md` — 图形化助手各页面说明
- `document/功能指令表.xlsx` — 串口指令规范

## License

[Apache-2.0](LICENSE)
