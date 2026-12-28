# PlugPet 发布编号与下载说明

## 下载 261221 正式版

[主仓库下载](https://github.com/yukModule/PlugPet/releases/tag/firmware-main-261221) · [镜像仓库下载](https://github.com/ChlorophyTeio/PlugPet-pre/releases/tag/firmware-main-261221)

完整安装请选择 `PlugPet-Windows-x64-261221.zip`，解压后启动 `release/PlugPet.exe`。本版包含六个插件、打字机三行滚动和连线进入、退出动作。升级时请退出旧托盘、WebUI 和 Monitor，使用完整包或托盘桌面更新，保留原有配置及 TF 卡素材。已有同号本地测试版请手动更换完整包。

已采用 ppnet 分区的设备可用本次附件 `firmware.bin` 做 OTA。首次刷写请用完整包中的 PlugPetFlash.exe。程序使用 `manifest.json` 校验更新，用户无需导入它。

## 下载 261220 预览版

[预览版附件](https://github.com/yukModule/PlugPet/releases/tag/firmware-pre-261220) · [最新正式版](https://github.com/yukModule/PlugPet/releases/latest)

| 文件 | 用途 |
| --- | --- |
| PlugPet-Windows-x64-261220.zip | 完整解压到新目录，运行 release/PlugPet.exe。仅启动 WebUI 可以运行 release/Start_WebUI.bat。 |
| firmware.bin | 已使用 ppnet 分区的 ESP32-S3 N16R8 可用此应用镜像升级。首次刷机使用完整包中的 PlugPetFlash.exe。 |
| manifest.json | 供程序校验版本和文件摘要，无需手动导入。 |

从旧版迁移时请先退出旧托盘、Monitor 和 WebUI。此次宿主与目录结构有变化，首次迁移请使用完整包。将原监控目录的 config.json、插件参数和自定义 DLL 复制到 PP_Monitor 对应位置，并保留自己的 sdcard、PlugPet.ini 和 webui.port。GitHub 自动生成的 Source code 为源码。

## 下载 261217 正式版

从 [261217 正式版附件](https://github.com/yukModule/PlugPet/releases/tag/firmware-main-261217) 下载 PlugPet-Windows-x64-261217.zip。更新前备份自定义配置和 TF 卡资源。旧版没有托盘更新入口时，请先将完整包解压到新目录，迁移配置和素材。之后可右键托盘选择「桌面程序更新」。

## 版本号

六位编号 YYMMNN 依次表示两位年份、月份和当月发布序号。2026 年 12 月第一版为 261201，第二版为 261202。2027 年 1 月从 270101 开始。每月序号从 01 到 99，同一批次的预览版与正式版可共用编号，通过通道区分。已发布的编号不重复用于其他构建。

从 261204 起，固件与 WebUI 使用同一个六位编号。设备内部的 ppnet- 前缀用于兼容旧版 OTA 和有线烧录，例如 ppnet-261204 在界面显示为 261204。发布前必须重新编译对应固件，编号不一致时 publish.mjs 会报错。

261203 改进无线投屏，固件与 261202 相同，均为 ppnet-3.2。已有 261202 的用户可热更新页面，Windows 后台视频选择框修复需要更新完整包。

261201 对应固件内部版本 ppnet-3.1。仅更新上位机时，设备显示的内部版本可能保持不变。

## 维护发布

1. 预览版与正式版相同时只发布正式版。261201 两个通道共用同一份固件。仅在预览版有独立更新时，从 pre 的目标提交创建 firmware-pre-261201，勾选 Pre-release，上传 firmware.bin。后续批次替换末尾编号。
2. 验证后合并到 main，从合并提交创建 firmware-main-261201，设为正式版和 Latest。将同一提交的 release 目录压缩为 PlugPet-Windows-x64-261201.zip，并在同一条 Release 上传 ZIP 和 firmware.bin。
3. BIN 附件保留固定文件名，内容必须与标签下 release/PP_Firmware/firmware.bin 完全一致。记录两份附件的 SHA-256。
4. 在 WebUI 的「网络与系统 → 无线升级」分别选择正式版和预览版，点击「获取最新固件」，检查编号和校验结果。详见[网络说明](NETWORK.md)。

## WebUI 热更新（261202 起）

首次请完整解压新版并重启 Start_WebUI.bat。旧版宿主不支持页面替换。本机 127.0.0.1 页面启动后会自动检查 GitHub 发布并在后台拉取、校验新版页面，页面保持原样；本页空闲且未连接设备、未烧录、未运行后台投屏时自动替换并刷新，也可在「网络与系统 → WebUI 更新」手动点击更新。自动安装可在卡片关闭，手动更新前仍提示保存项目。仅替换 PP_Assistant.html，不改动设备固件、用户配置、工程或插件。服务程序有不兼容变化时需下载完整包；`hostApi` 2 的页面与预下载协议需要同版 `PlugPet.exe`，旧宿主仍支持旧页面的手动更新。

服务将旧页面备份为 PP_Assistant.html.bak。新页面 45 秒内没有确认启动时，正在运行的服务会恢复备份，刷新浏览器即可。正常启动后也可在更新卡片中恢复上一版。服务意外退出时，可关闭服务后手动将备份复制回 PP_Assistant.html。

发布前更新 PlugPet/VERSION。先构建宿主和固件，再构建 WebUI 并运行 node publish.mjs。将 release/manifest.json 与 HTML 一同提交，确保标签下的 HTML 和清单采用 LF 换行。把 manifest.json 原样作为 Release 附件与完整包、firmware.bin 同时上传。服务会比对 GitHub 附件摘要与标签下的清单，再按清单校验页面。破坏兼容性的服务变化必须递增 hostApi（当前 7）。预览通道选择最新可用版本，正式版同号优先。

## 托盘桌面更新

新版选择「检查所有更新」。261220 的网页无法单独升级到 261221，宿主接口已变化。请从旧托盘的「设置与更新 → 桌面程序更新」安装完整版本。若旧机无法访问 GitHub，可在能联网的电脑下载正式版 ZIP，在新目录完整解压，迁移原有配置和素材。

桌面更新以本地 manifest.json 的 version 为准，读取 yukModule/PlugPet 的 Latest 正式版。按 firmware-main-YYMMNN 打标签，附件名必须为 PlugPet-Windows-x64-YYMMNN.zip。ZIP 根目录或其中的 release/ 目录需要包含完整 Windows 程序、六个内置插件、PlugPet.exe、manifest.json、PP_Assistant.html 和 PP_Firmware/firmware.bin。使用同一批次最终构建的清单和文件，打包后不得再次转换换行符。全新安装包仍应提供默认配置和素材。

上传前在 PP_Tray 中运行 test_update.bat release ..\..\release，确认随包程序和清单匹配。更新时只读取明确列出的程序文件，拒绝同号和旧版。用户资源不会被发布包中的示例覆盖。当前没有将下载的固件自动烧录到设备的操作。
