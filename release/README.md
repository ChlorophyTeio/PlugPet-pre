# PlugPet Windows 发布目录

## 启动和退出

右键托盘 → **检查所有更新** → **一键更新**。先保存编辑、断开设备，停止投屏和烧录。程序从 GitHub 获取更高编号的 Windows 正式包，校验后重启托盘并恢复之前开启的模块。浏览器中已打开的页面请手动刷新。旧托盘没有该菜单时，首次需安装带 PlugPet.exe 的完整包。

更新中心比较 Windows 程序、WebUI 页面、随包固件和 ESP32 最近上报的版本。设备版本显示「未读取」时，请先在本机 WebUI 连接，再点击「重新检查」。若能检查但下载中断，可从发布页下载对应 ZIP，点击「选择本地包」安装。校验仍使用联网检查得到的官方摘要。

更新保留 PlugPet.ini、webui.port、监控配置、插件参数、配对信息、自定义插件及整个 sdcard 目录。请勿用自定义 DLL 覆盖六个内置插件的同名文件。随包 firmware.bin 会一起更新，设备固件仍由「固件升级」管理。仅更新页面可选「WebUI 更新」。

如果升级中意外断电，重新打开 PlugPet.exe 会尝试恢复。恢复完成前保留 .plugpet-update 目录。若托盘无法启动，关闭关联程序后从原目录运行 PlugPet.exe --update。

推荐双击 **PlugPet.exe**，默认启动行为监控。双击托盘图标打开控制面板，右键可独立启停监控和 WebUI、设置端口和局域网访问、打开烧录工具。关闭浏览器保留后台服务。切换端口或退出前，请断开串口，停止投屏并等待烧录和更新完成。设置保存在 PlugPet.ini 和 webui.port。独立启动脚本仍可使用。

想临时播放视频？升级到 ppnet-3.1 后，在「网络与系统」无线连接，再打开「无线投屏」。选择「选择视频并后台播放」后可以关闭浏览器，保留服务窗口。详见[操作步骤](NETWORK.md)。

解压整个 release 目录后双击 `Start_WebUI.bat`，无需安装 Node.js、Python 或编译工具。宿主使用 Windows x64 的 .NET Framework 4.x。局域网监听权限不足时尝试仅本机访问。关闭浏览器标签页后服务仍运行，通过托盘停止 WebUI，或运行 `Start_WebUI.bat --stop`。更新旧版前请先关闭旧服务窗口。

Windows 10/11 x64 双击 **PlugPetFlash.exe**，选择正式固件、TF 卡诊断或空卡座测试，选择串口并输入 Y 确认。程序自带运行环境，电脑需要能识别 USB 串口。源码编译仍需开发工具。

板子已有固件时，双击 [Start_WebUI.bat](Start_WebUI.bat)。全新开发板先完成「烧录 ESP32-S3 固件」。更新发布包时同时替换WebUI 文件和启动脚本，保留自己的端口设置、TF 卡内容与插件配置。

```
release/
  Start_WebUI.bat       默认启动入口，顶部可改地址和端口
  PlugPet.exe          托盘、本机服务和桌面更新
  PlugPetBus.dll        与 PP_Monitor 共享串口
  PP_Assistant.html     可离线打开的编辑器
  PlugPetFlash.exe      独立 USB 烧录与诊断工具
  PP_Firmware/
    firmware.bin        正式应用，供 OTA 和 USB 烧录使用
    TF_GPIO.md          空卡座测试说明
   PP_Monitor/           插件宿主（托盘常驻）、配置和六个 DLL
  sdcard/               工具读写的工作副本（config.txt + anim/img/ui/fonts/sys）
  外壳/                 打印用 STL，顶盖通用，底座四选一
```

打印时从 [外壳](外壳/) 选择 `顶盖.STL` 和一个底座，保持文件朝向与 100% 比例。13° 仰角底座有未增高、增高 2.5 mm 和增高 5 mm 三版，增高量按垂直桌面的方向计算，整圈落地面贴热床。原 `13度仰角底座.STL` 对应增高 5 mm 版。`辅助焊接屏幕.STL` 是可选的焊接定位工具。

启动 `release\PP_Monitor\PP_Monitor.exe` 后，右键 PlugPet 托盘图标可以统一控制
WebUI、选择 WebUI 端口并打开 `PlugPetFlash.exe`。端口会保存在 `webui.port`；
也可以继续使用 `Start_WebUI.bat` 启动 WebUI。

运行根目录的 `build_release.bat` 可重新构建。传入输出目录可生成独立的发布副本，
例如 `build_release.bat "D:\PlugPet 发布"`。已有的监控配置、插件配置和 `sdcard`
会保留。

## 烧录 ESP32-S3 固件

双击 `PlugPetFlash.exe`，选择 1 正式固件、2 TF 卡诊断或 3 [空卡座测试](PP_Firmware/TF_GPIO.md)。单独复制 EXE 时使用内置镜像。发布目录中的正式应用读取自 `PP_Firmware/firmware.bin`，引导程序、分区表和诊断镜像已内置。请使用全新目录解压，避免混用旧版镜像。请先退出占用串口的程序。完整刷写会重置 OTA 槽位，保留 TF 卡和 petdata。诊断结束后请刷回正式固件。

```bat
PlugPetFlash.exe                 :: 选择模式和串口，默认 460800
PlugPetFlash.exe --check  :: 离线自检，不写入设备
PlugPetFlash.exe COM7            :: 指定串口，直接烧录
PlugPetFlash.exe COM7 115200     :: 指定串口和波特率（连接不稳时降低）
PlugPetFlash.exe --stage  :: 开发者从本地构建更新应用、引导和分区镜像，不烧录
```

- 默认使用随包镜像。仅 `--stage` 从构建目录刷新镜像。详见 [Wi-Fi 配网与 OTA](NETWORK.md)。
- 完整刷写会更新引导程序、分区表、应用和 OTA 槽位记录，恢复从 ota_0 启动，不会擦除 `0x400000` 起的 `petdata` 资源分区。
- 烧录前关闭占用该串口的串口助手、监视器或 WebUI 串口连接。
- 烧录完成后开发板自动复位。首次使用时，按下方步骤准备 TF 卡。

## WebUI 快速上手

1. 在连接 ESP32 的电脑打开 http://127.0.0.1:8765/ 。默认监听所有网卡，局域网可访问编辑器。只在本机使用时将 BAT 内 WEBUI_HOST 改为 127.0.0.1。通过托盘或 Start_WebUI.bat --stop 停止服务。
2. 「连接设备 → 共享连接」可与同账户、同权限的 Monitor 共用 COM 口。旧版上位机需断开。Web Serial 直连需独占串口。
3. 「工作区 → 读取配置」回读设备配置。进入「素材制作」导入 GIF。选择「Wi-Fi 写卡」直接上传到已无线连接的 ESP32，或用读卡器选择「电脑写卡」并指定 TF 卡根目录。也可将增量包解压到卡根目录。电脑写卡后请安全弹出，断电插卡再开机。
4. 在同一工作区点击「写入配置」，通过 UART 或 Wi-Fi 单独发送资源索引、触摸事件与阈值。设备重载后在「触摸事件」选择动画并立即执行。仅改配置时无需重传素材。
5. 「插件管理」启动 Monitor。要让打字触发动画，可在插件参数中编辑 response 的进入、延迟及退出指令，单独保存参数。将 activity 的 typing 模式连接到 response，确认两端均启用并保存插件配置。烧录前断开共享连接并退出 Monitor。

### 画布增量更新

升级本版固件后，连接设备并打开「导出」。首次使用「自动分配空闲编号」，后续点「读取界面列表」选择已有 webN。点击「增量写入」。需要保存写入前的配置和界面时，在本页手动下载备份。写入后点击「显示」，再从工作区回读最新配置。若提示缺图，先将图片包解压合并到卡根目录，外部图片自行复制。旧固件仍可用读卡器导出 TF 卡资源包。

## 插件管理

在 WebUI 左侧打开「插件管理」，配置 M/R 插件、参数和连线。关闭 WebUI 后，Monitor 可独立运行。

需要常驻监控时，双击 `PP_Monitor\PP_Monitor.exe`：不弹控制台，只在通知区域
（任务栏隐藏区）显示右下角带摄像机标记的独立图标。右键该图标只有
「重载 / 退出」，双击图标会显示黑底等宽字体的日志窗口。点 X 只隐藏窗口，
程序继续在托盘运行；退出必须使用右键菜单中的「退出」。

## 源码仓库中的命令行工具

使用源码仓库时，可在仓库根目录的 CMD 依次显示设备 UI。将 `COM7` 替换为实际端口，先断开其他程序的串口连接。

```bat
utils\UI_scan.bat COM7 0 6 -IntervalMs 1000 -NoPause
```

> 工具的“重置配置”会删除本目录的 `sdcard\` 并重建基础模板，请确认无重要文件。

## WebUI 有线烧录

运行 Start_WebUI.bat，在本机 127.0.0.1 打开「网络与系统 → 有线烧录」。退出占用串口的 PP_Monitor，断开 WebUI 连接，选择 COM 口和 PP_Firmware/firmware.bin，确认后保持供电。仅支持 ESP32-S3 的 PlugPet ppnet 应用镜像。工具使用内置引导与分区表，重置 OTA 启动槽，不替换发布目录中的文件。若卡在 Connecting，按住 BOOT，点按 RESET，松开 BOOT。

### 261220 使用提示

托盘中键直达串口终端，右键可打开插件管理。更新同版 WebUI 和 ESP32 固件后，连接 UART 或已配对的 Wi-Fi，保存本机插件设置并点击「上传到设备」。换电脑后在本机安装相同插件，点击「从设备恢复」。插件配置独立保存在 TF 卡 /plugins.txt，手工备份 TF 卡时请一并保留该文件。请只从可信设备恢复，DLL 始终在 Windows 上运行。
