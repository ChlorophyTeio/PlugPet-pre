# PlugPet Windows 托盘

双击发布目录的 PlugPet.exe。默认启动 Monitor，双击托盘图标再启动 WebUI。右键可分别启停两个模块，选择开机自启、重载插件、查看日志、配置端口和局域网访问、打开资源目录或启动独立烧录工具。开机自启和随托盘启动是两个独立选项。WebUI 默认监听所有网卡，仅在可信网络中启用局域网访问。

托盘通过 Win32 消息循环等待操作。展开菜单时按进程路径和当前 Windows 会话查询服务，读取 WebUI 创建的只读共享状态。停止请求由 WebUI 自己检查，串口连接、后台投屏、烧录或更新期间会拒绝退出。WebUI 关闭时更改端口只会保存设置。运行时换端口若启动失败，会尝试恢复原服务。服务状态保存在内存，偏好写入 PlugPet.ini 和 webui.port。

使用 MinGW-w64 运行 build.bat，也可传入已经存在的输出目录。主构建脚本会调用它。工具仍按发布目录的相对路径加载，请完整解压。不要将不同版本的宿主与托盘混用。

## 测试

关闭本机监控后，在本目录运行以下命令编译测试工具。

    windres app.rc -O coff -o app.res
    g++ -std=c++17 -Os -static smoke.cpp app.res -o smoke.exe -lpsapi -lshell32 -luser32 -ladvapi32

只在空白临时目录运行 smoke.exe。复制发布包中的 PlugPet.exe、PlugPetBus.dll、PP_Assistant.html 和 PP_Monitor/PP_Monitor.exe，创建空文件 tray-test-only 和测试用 PP_Monitor/config.json（不配置插件）。测试会写入临时目录的端口及设置文件，依次验证服务启动、端口切换、重启、停止与 Monitor 启停。预留 28765、28766 两个端口。

## 桌面程序更新

右键托盘选择「检查所有更新」，或在 WebUI「网络与系统 → WebUI 更新」使用同名按钮。窗口分别比较桌面包、实际 HTML、随包 BIN 和 WebUI 最近上报的 ESP32 版本。设备未读取时请先在 WebUI 连接，再点击重新检查。更新桌面包不会烧录设备。下载失败时可从发布页下载同版 ZIP，在检查成功后用「选择本地包」安装，仍需匹配官方 SHA-256。

更新中心按需启动 PlugPet.exe --update。使用系统 .NET Framework 4.x 和系统代理，无需为 Monitor 增加联网、解压或定时检查任务。更新器运行于当前用户 LocalAppData 下按摘要区分的缓存副本，允许替换自身。仅接受 GitHub 正式包，遇到 API 限流时从同一仓库的 Latest 发布页获取同名附件的 SHA-256。无法验证时不安装。

DesktopPackage.cs 中的 Files 固定可替换范围。先校验 ZIP 和包内清单，再正常退出托盘和关联模块。文件在原目录所在卷暂存，逐个替换并保存原文件，安装成功后清理，不生成备份 ZIP。pending 标记记录 Monitor 和 WebUI 启用状态，发生中断时用于恢复。请勿在发布包中包含更新临时目录、用户配对和私人设置。

运行 test_update.bat 测试版本选择、取消、摘要校验、文件占用、中断回滚与配置保留。可追加 release 和发布目录作为参数验证实际文件，或追加 online 和可选 HTTP 代理地址下载校验正式包。测试不会运行下载的程序。

## 快捷入口 · 261220

双击打开控制面板，中键打开串口终端。右键可直达插件管理和串口终端。悬停时按需刷新 WebUI 端口和 Monitor 状态，无后台轮询定时器。「检查所有更新」位于右键菜单第一层。开机自启、WebUI 更新与 GitHub 位于「设置与更新」子菜单。快捷入口需搭配同版 WebUI。
