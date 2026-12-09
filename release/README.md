# PlugPet Windows 发布目录

```
release/
  PC_Assistant.exe      由 PC_Assistant\build.bat 生成并复制
  PC_Monitor/           插件宿主、配置和四个 DLL
  pcassistant.ini       上次文件选择目录（自动生成，可删除）
  sdcard/               工具读写的工作副本（config.txt + anim/img/ui/fonts/sys）
  preview/              运行时把 .espimg 转成的 BMP 预览缓存（可随时清空）
```

运行根目录的 `build_release.bat` 可重新构建。传入输出目录可生成独立的发布副本，
例如 `build_release.bat "D:\PlugPet 发布"`。已有的监控配置、插件配置和 `sdcard`
会保留。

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

串口工具也可接受完整参数，例如：

```bat
utils\DL_SD.bat COM7 -Source "D:\桌宠资源" -Full
utils\UI_scan.bat COM7 0 6 -IntervalMs 1000 -NoPause
```

> 工具的“重置配置”会删除本目录的 `sdcard\` 并重建基础模板，请确认无重要文件。
