# PlugPet Windows 发布目录

板子已有 PlugPet 固件时，直接打开本目录的 `PC_Assistant.exe`，按下方步骤连接和同步。全新开发板先完成「烧录 ESP32-S3 固件」。

```
release/
  DL_FW.bat             免 ESP-IDF 烧录 ESP32-S3 固件
  ESP_Firmware/         预编译固件与独立烧录工具
    bootloader.bin      0x0
    partition-table.bin 0x8000
    firmware.bin        0x10000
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
- 烧录完成后开发板自动复位。首次无卡运行时，按下方步骤将资源同步到板载 Flash。

## 连接设备并播放动画

1. 双击 `PC_Assistant.exe`（工作目录即本目录）。
2. 在 **工作区**点 **加载配置**，读取程序旁边的 `sdcard\config.txt`。
3. 关闭占用串口的终端或插件宿主，进入 **设备**，点 **连接**。COM 口可留空自动查找。
4. 在 **动画助手 → 动画预览** 选中工作区已有的动画，点 **同步并播放**。使用自己的 GIF 时，先在 **动画制作** 点 **导入 GIF**，调整画面后点 **导出**，再到预览页选择它。没有 TF 卡时，资源写入板载 Flash。
5. 资源已在设备上时，选中动画点 **播放到设备** 即可。只改了 UI 或其他资源时，点 **设备 → 同步资源**。如需调试，在同页发送串口命令并查看回复。

## 运行行为插件

要设置打字时播放动画、停止输入后恢复待机，在「监控助手」中选择「通用响应」。设置激活、停止输入和退出动作，保存响应后，将活动监控的输出口连接到通用响应的打字输入口。

在上位机的 **监控助手** 配置行为识别（M）和响应（R）插件及其绑定。完成后，在 **设备** 页断开串口，让常驻宿主连接 ESP32。

需要常驻监控时，双击 `PC_Monitor\main.exe`：不弹控制台，只在通知区域
（任务栏隐藏区）显示与 `PC_Assistant` 相同的小图标。右键该图标只有
「重载 / 退出」，双击图标会显示黑底等宽字体的日志窗口。点 X 只隐藏窗口，
程序继续在托盘运行；退出必须使用右键菜单中的「退出」。

## 源码仓库中的命令行工具

使用源码仓库时，可在仓库根目录的 CMD 指定同步源目录，或依次显示设备 UI。将 `COM7` 替换为实际端口，先断开其他程序的串口连接。

```bat
utils\DL_SD.bat COM7 -Source "D:\桌宠资源" -Full
utils\UI_scan.bat COM7 0 6 -IntervalMs 1000 -NoPause
```

> 工具的“重置配置”会删除本目录的 `sdcard\` 并重建基础模板，请确认无重要文件。
