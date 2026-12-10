# PlugPet Windows 发布目录

```
release/
  DL_FW.bat             免 ESP-IDF 烧录 ESP32-S3 固件
  ESP_Firmware/         预编译固件与独立烧录工具
    bootloader.bin      0x0
    partition-table.bin 0x8000
    firmware.bin        0x10000
    tools/              esptool / pyserial / intelhex 与镜像整理脚本
  PC_Assistant.exe      由 PC_Assistant\build.bat 生成并复制
  PC_Monitor/           插件宿主（托盘常驻）、配置和四个 DLL
  pcassistant.ini       上次文件选择目录（自动生成，可删除）
  sdcard/               工具读写的工作副本（config.txt + anim/img/ui/fonts/sys）
  preview/              运行时把 .espimg 转成的 BMP 预览缓存（可随时清空）
```

运行根目录的 `build_release.bat` 可重新构建。传入输出目录可生成独立的发布副本，
例如 `build_release.bat "D:\PlugPet 发布"`。已有的监控配置、插件配置和 `sdcard`
会保留。

## 烧录 ESP32-S3 固件

`DL_FW.bat` 从 `ESP_Firmware\` 读取 bootloader、分区表和应用镜像并烧录，
不需要 ESP-IDF 或 PlatformIO。脚本使用随包的 esptool，只需本机装有
**Python 3.7 或更新版本**（PATH 中的 `py` 或 `python`）。

```bat
DL_FW.bat                 :: 默认 COM6、460800
DL_FW.bat COM7            :: 指定串口
DL_FW.bat COM7 115200     :: 指定串口和波特率（连接不稳时降低）
DL_FW.bat --stage         :: 只刷新 ESP_Firmware，不烧录
```

- 在源码仓库里运行时，脚本会优先把 `ESP_drive\build`（ESP-IDF）或
  `ESP_drive\.pio\build\esp32s3_n16r8`（PlatformIO）的最新产物整理成
  `ESP_Firmware` 里的固定文件名再烧录；发布副本没有构建目录时直接使用随包镜像。
- 烧录写入 `0x0` 的 bootloader、`0x8000` 的分区表和 `0x10000` 的应用，
  不会擦除 `0x400000` 起的 `petdata` 资源分区。
- 烧录前关闭占用该串口的串口助手、监视器或 PC_Assistant 串口连接。
- 烧录完成后开发板自动复位。首次无卡运行时，再用 `utils\DL_SD.bat` 同步资源。

## 使用

1. 双击 `PC_Assistant.exe`（工作目录即本目录）。
2. 在 **工作区**点 **加载配置**，读取程序旁边的 `sdcard\config.txt`。
3. 在 **动画助手** 预览动画、调整并保存间隔。在 **动画制作** 可导入 GIF
   或图片序列，导出为 `.espimg` 并写入 `sdcard\config.txt`。导入无需
   Python 或 Pillow。
4. **UI 预览**中选择界面后，可编辑进度条或圆弧仪表、切换界面图层。
   **重载**会重新读取配置，**移除**只移除配置段。
5. 打开 **联调检查**确认资源文件和串口状态，再把 `sdcard\` 内容同步到设备
   （仓库根目录 `utils\DL_SD.bat`，默认 COM6）。

需要常驻监控时，双击 `PC_Monitor\main.exe`：不弹控制台，只在通知区域
（任务栏隐藏区）显示与 `PC_Assistant` 相同的小图标。右键该图标只有
「重载 / 退出」，双击图标会显示黑底等宽字体的日志窗口。点 X 只隐藏窗口，
程序继续在托盘运行；退出必须使用右键菜单中的「退出」。

串口工具也可接受完整参数，例如：

```bat
utils\DL_SD.bat COM7 -Source "D:\桌宠资源" -Full
utils\UI_scan.bat COM7 0 6 -IntervalMs 1000 -NoPause
```

> 工具的“重置配置”会删除本目录的 `sdcard\` 并重建基础模板，请确认无重要文件。
