# PlugPet Windows 托盘

双击发布目录的 PlugPet.exe。默认启动 Monitor，双击托盘图标再启动 WebUI。右键可分别启停两个模块，选择开机自启、重载插件、查看日志、配置端口和局域网访问、打开资源目录或启动独立烧录工具。开机自启和随托盘启动是两个独立选项。WebUI 默认监听所有网卡，仅在可信网络中启用局域网访问。

托盘通过 Win32 消息循环等待操作。展开菜单时按进程路径和当前 Windows 会话查询服务，读取 WebUI 创建的只读共享状态。停止请求由 WebUI 自己检查，串口连接、后台投屏、烧录或更新期间会拒绝退出。WebUI 关闭时更改端口只会保存设置。运行时换端口若启动失败，会尝试恢复原服务。服务状态保存在内存，偏好写入 PlugPet.ini 和 webui.port。

使用 MinGW-w64 运行 build.bat，也可传入已经存在的输出目录。主构建脚本会调用它。工具仍按发布目录的相对路径加载，请完整解压。不要将不同版本的宿主与托盘混用。

## 测试

关闭本机监控后，在本目录运行以下命令编译测试工具。

    windres app.rc -O coff -o app.res
    g++ -std=c++17 -Os -static smoke.cpp app.res -o smoke.exe -lpsapi -lshell32 -luser32 -ladvapi32

只在空白临时目录运行 smoke.exe。复制发布包中的 PlugPetWeb.exe、PlugPetBus.dll、PC_Assistant.html 和 PC_Monitor/PC_Monitor.exe，创建空文件 tray-test-only 和测试用 PC_Monitor/config.json（不配置插件）。测试会写入临时目录的端口及设置文件，依次验证服务启动、端口切换、重启、停止与 Monitor 启停。预留 28765、28766 两个端口。
