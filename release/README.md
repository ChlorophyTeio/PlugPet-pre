# PlugPet Windows 发布目录

## 启动和退出

解压整个 release 目录后双击 `Start_WebUI.bat`，无需安装 Node.js、Python 或编译工具。宿主使用 Windows x64 的 .NET Framework 4.x。局域网监听权限不足时尝试仅本机访问。关闭浏览器标签页后服务仍运行，双击同目录 `Stop_WebUI.bat` 可释放串口和监听端口。更新旧版前请先关闭旧服务窗口。

Windows 10/11 x64 双击 **PlugPetFlash.exe**，选择正式固件、TF 卡诊断或空卡座测试，选择串口并输入 Y 确认。程序自带运行环境，电脑需要能识别 USB 串口。源码编译仍需开发工具。

板子已有固件时，双击 [Start_WebUI.bat](Start_WebUI.bat)。全新开发板先完成「烧录 ESP32-S3 固件」。更新发布包时同时替换WebUI 文件和启停脚本，保留自己的端口设置、TF 卡内容与插件配置。

```
release/
  Start_WebUI.bat       默认启动入口，顶部可改地址和端口
  PlugPetWeb.exe        Windows x64 本地服务
  PlugPetBus.dll        与 PC_Monitor 共享串口
  PC_Assistant.html     可离线打开的编辑器
  PlugPetFlash.exe      独立 USB 烧录与诊断工具
  DL_FW.bat             免 ESP-IDF 烧录 ESP32-S3 固件
  ESP_Firmware/         预编译固件与独立烧录工具
    bootloader.bin      0x0
    partition-table.bin 0x8000
    firmware.bin        0x10000
    ota_data_initial.bin 0x3F0000
    tools/              esptool / pyserial / intelhex 与镜像整理脚本
  PC_Assistant.exe      由 PC_Assistant\build.bat 生成并复制
  PC_Monitor/           插件宿主（托盘常驻）、配置和五个 DLL
  pcassistant.ini       上次文件选择目录（自动生成，可删除）
  sdcard/               工具读写的工作副本（config.txt + anim/img/ui/fonts/sys）
  preview/              运行时把 .espimg 转成的 BMP 预览缓存（可随时清空）
```

运行根目录的 `build_release.bat` 可重新构建。传入输出目录可生成独立的发布副本，
例如 `build_release.bat "D:\PlugPet 发布"`。已有的监控配置、插件配置和 `sdcard`
会保留。

## 烧录 ESP32-S3 固件

单独复制 EXE 时使用内置镜像。旁边存在 ESP_Firmware 目录时只使用该目录中的镜像，文件缺失或校验失败会停止。请先退出占用串口的程序。完整刷写会重置 OTA 槽位，保留 TF 卡和 petdata。诊断结束后请刷回正式固件。

```bat
DL_FW.bat                 :: 交互选择串口，默认 460800
PlugPetFlash.exe --check  :: 离线自检，不写入设备
DL_FW.bat COM7            :: 指定串口，直接烧录
DL_FW.bat COM7 115200     :: 指定串口和波特率（连接不稳时降低）
DL_FW.bat --stage         :: 只刷新 ESP_Firmware，不烧录
```

- 默认使用随包镜像。仅 `--stage` 从构建目录刷新镜像。详见 [Wi-Fi 配网与 OTA](NETWORK.md)。
- 完整刷写会更新引导程序、分区表、应用和 OTA 槽位记录，恢复从 ota_0 启动，不会擦除 `0x400000` 起的 `petdata` 资源分区。
- 烧录前关闭占用该串口的串口助手、监视器或 PC_Assistant 串口连接。
- 烧录完成后开发板自动复位。首次使用时，按下方步骤准备 TF 卡。

## WebUI 快速上手

1. 在连接 ESP32 的电脑打开 http://127.0.0.1:8765/ 。默认监听所有网卡，局域网可访问编辑器。只在本机使用时将 BAT 内 WEBUI_HOST 改为 127.0.0.1。关闭命令窗口即可停止服务。
2. 「连接设备 → 共享连接」可与同账户、同权限的 Monitor 共用 COM 口。旧版上位机需断开。Web Serial 直连需独占串口。
3. 「工作区 → 打开目录」选择 sdcard，或「读取设备」回读配置。进入「素材制作」，导入 GIF，导出增量包。备份原卡，逐包解压合并到 TF 卡根目录，保留原资源。断电插卡并重新上电。
4. 「工作区 → 触摸事件」选择动画，点击「立即执行」。要开机播放，选择开机动作，添加或更新指令后写入设备。
5. 「插件管理」启动 Monitor。要让打字触发动画，可在插件参数中编辑 response 的进入、延迟及退出指令，单独保存参数。将 activity 的 typing 模式连接到 response，确认两端均启用并保存插件配置。烧录前断开共享连接并退出 Monitor。

### 画布增量更新

升级本版固件后，连接设备并打开「导出」。首次使用「自动分配空闲编号」，后续点「读取界面列表」选择已有 webN。点击「增量写入」并保留下载的备份。写入后点击「显示」，再从工作区回读最新配置。若提示缺图，先将图片包解压合并到卡根目录，外部图片自行复制。旧固件仍可用读卡器导出 TF 卡资源包。

## 兼容入口 · 旧版上位机

1. 打开 `PC_Assistant.exe`，在「工作区」点击「加载配置」。使用示例动画可直接跳到第 3 步。
2. 在「动画助手 → 动画制作」导入 GIF，调整画幅和帧间隔。点击「本地播放」确认效果，再点「导出到工作区」。上位机会生成 `.espimg` 帧，并把动画编号写入 `config.txt`。
3. 点击「打开资源目录」，用读卡器把目录里的全部内容复制到 FAT32 TF 卡根目录。卡根目录应直接包含 `config.txt`、`anim/`、`ui/` 和 `fonts/`。
4. 安全弹出 TF 卡，给 ESP32 断电，插卡后开机。在「设备」页点击「连接」和「查询动画」，核对设备上的动画编号。
5. 在「动画助手 → 动画预览」选中同一编号，点击「播放到设备」。上位机通过 UART 发送 `sa:编号`，ESP32 从卡上读取动画帧。

**换电脑恢复配置**：先连接 ESP32，在「设备」或「触摸事件」点击「读取设备配置」。没有本地工作区时可直接从「设备」进入。校验通过后确认替换，程序会备份已有文件到 `sdcard/config.txt.*.bak` 并重新加载。未保存的编辑会丢失，请提前保存。只读取设备当前挂载的 `config.txt`（最多 64 KiB），不会写卡。预览用的图片、动画帧、字体及独立界面文件请另从 TF 卡复制。需要支持 `cfg:read` 的固件，旧版可用读卡器将卡根目录的配置复制回本地。

只改配置时，使用配套固件可点击「设备 → 发送配置」覆盖 TF 卡上的 `config.txt`。如果设备未确认，请从当前源码构建并烧录固件，或通过读卡器复制配置后重启。

### 旧版监控助手

要设置打字时播放动画、停止输入后恢复待机，在「监控助手」中选择「通用响应」。设置激活、停止输入和退出动作，保存响应后，将活动监控的输出口连接到通用响应的打字输入口。

在上位机的 **监控助手** 配置行为识别（M）和响应（R）插件及其绑定。

同时更新 `PC_Assistant.exe` 和 `PC_Monitor/PC_Monitor.exe`，在同一 Windows 会话、同一账户和相同权限下运行。先启动任意一方并连接 ESP32，再启动另一方，自动扫描优先尝试已共享的端口。上位机「设备」页显示「与 Monitor 共享」。任一方退出，另一方仍可通信。烧录或使用第三方串口工具前，请断开上位机并从托盘退出 Monitor。

需要常驻监控时，双击 `PC_Monitor\PC_Monitor.exe`：不弹控制台，只在通知区域
（任务栏隐藏区）显示与 `PC_Assistant` 相同的小图标。右键该图标只有
「重载 / 退出」，双击图标会显示黑底等宽字体的日志窗口。点 X 只隐藏窗口，
程序继续在托盘运行；退出必须使用右键菜单中的「退出」。

## 源码仓库中的命令行工具

使用源码仓库时，可在仓库根目录的 CMD 依次显示设备 UI。将 `COM7` 替换为实际端口，先断开其他程序的串口连接。

```bat
utils\UI_scan.bat COM7 0 6 -IntervalMs 1000 -NoPause
```

> 工具的“重置配置”会删除本目录的 `sdcard\` 并重建基础模板，请确认无重要文件。
