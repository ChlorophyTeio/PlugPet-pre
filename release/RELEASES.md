# PlugPet 发布编号与下载说明

## 下载 261201

打开 [正式版 Assets](https://github.com/yukModule/PlugPet/releases/tag/firmware-main-261201)，按用途选择一个附件。

| 文件 | 用途 |
| --- | --- |
| PlugPet-Windows-x64-261201.zip | 首次安装或更新上位机。完整解压后运行 release/Start_WebUI.bat。首次刷机请用有线烧录。 |
| firmware.bin | 已使用 ppnet 分区的 ESP32-S3 N16R8 可直接使用此应用镜像升级。 |

GitHub 自动生成的 Source code 是源码。更新前备份自定义配置和 TF 卡资源。

## 版本号

六位编号 YYMMNN 依次表示两位年份、月份和当月发布序号。2026 年 12 月第一版为 261201，第二版为 261202。2027 年 1 月从 270101 开始。每月序号从 01 到 99，同一批次的预览版与正式版可共用编号，通过通道区分。已发布的编号不重复用于其他构建。

261201 对应固件内部版本 ppnet-3.1。仅更新上位机时，设备显示的内部版本可能保持不变。

## 维护发布

1. 预览版与正式版相同时只发布正式版。261201 两个通道共用同一份固件。仅在预览版有独立更新时，从 pre 的目标提交创建 firmware-pre-261201，勾选 Pre-release，上传 firmware.bin。后续批次替换末尾编号。
2. 验证后合并到 main，从合并提交创建 firmware-main-261201，设为正式版和 Latest。将同一提交的 release 目录压缩为 PlugPet-Windows-x64-261201.zip，并在同一条 Release 上传 ZIP 和 firmware.bin。
3. BIN 附件保留固定文件名，内容必须与标签下 release/ESP_Firmware/firmware.bin 完全一致。记录两份附件的 SHA-256。
4. 在 WebUI 的「网络与系统 → 无线升级」分别选择正式版和预览版，点击「获取最新固件」，检查编号和校验结果。详见[网络说明](NETWORK.md)。
