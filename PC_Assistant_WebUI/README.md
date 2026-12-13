# PlugPet · PC_Assistant WebUI

这里是下一代上位机的开发目录。目标是逐步替代原 PC_Assistant，界面设计、设备配置、资源制作、事件管理和串口调试共用一个工作区。PC_Monitor 保留为独立 Windows DLL 宿主。迁移期间原生上位机继续可用。

## 使用首版

右击画布空白处可在对应位置添加组件或粘贴图层。右击组件或左侧图层可剪切、复制、创建副本、调整层级、隐藏、锁定和删除。图层剪贴板仅在当前网页中有效。使用 Ctrl+C / X / V / D 复制、剪切、粘贴或创建副本，Ctrl+Z 撤销，Ctrl+Y 重做。菜单打开后可用方向键选择、Enter 执行、Esc 关闭。输入框保留浏览器原生菜单，在画布上可按住 Shift 再右击打开原生菜单。

启动脚本默认设置 `WEBUI_HOST=0.0.0.0`，通过 Windows HTTP.sys 的通配前缀监听所有网卡（也可能包含 IPv6）。同一局域网的设备可访问窗口中显示的 LAN 地址，例如 `http://192.168.130.11:8765/`。页面无登录验证，请仅在可信网络使用。若只需本机访问，改为 `WEBUI_HOST=127.0.0.1`。脚本不更改防火墙或 URL 权限。远程 HTTP 页面通常无法使用 Web Serial，串口调试请在连接 ESP32 的电脑上使用本机地址。

在 Windows 发布包中双击 [Start_WebUI.bat](../release/Start_WebUI.bat)，脚本使用 Windows PowerShell 启动本机服务，自动打开 http://127.0.0.1:8765/ 。关闭命令窗口即可停止服务。修改 BAT 顶部的 `set "WEBUI_PORT=8765"` 后重启即可更换端口。不同端口的浏览器草稿不互通，建议先保存工程。服务只提供同目录的 PC_Assistant.html。npm run build 会同步更新发布目录的 HTML。

直接用桌面 Chrome 或 Edge 打开 [PC_Assistant.html](PC_Assistant.html)，无需安装 Node 或访问外网。示例是可编辑的桌宠时钟。点击图层或画布选中组件，拖动或按方向键移动，Shift 加方向键移动 10 像素。点空白调整底色。浏览器草稿只保留最近一份，换电脑或替换 HTML 前请用「保存工程」下载 .pproj，重开时点「打开」。

「导出」生成 TF 卡资源 ZIP。建议先选择 TF 卡原有 UTF-8 config.txt，再指定空闲编号（0 至 7）。原配置内容保留在新文件开头，程序会追加界面索引。未提供配置时只生成独立示例。每个界面最多 24 层，隐藏图层不导出。解压到空目录，核对 config.txt 和 ui/webN.txt，备份卡上文件后再合并。导入的卡配置只用于本次导出，不随工程保存。手工检查卡上是否有同名未索引文件。

例如编号 7 对应 su:7。发送 ef:1,rtc 开启时钟刷新，设备需要先校时。浏览器预览使用电脑时间和本地字体，实际字形与 LVGL 存在差异。按钮只导出外观。

「连接设备」通过 Web Serial 使用 115200 波特率，打开后发送 cn:esp，确认收到 bk:esp 再调试。浏览器直连期间请先断开原生上位机并退出 Monitor。浏览器无法直接复用 Windows 共享句柄。串口不可用时可在 localhost 开发服务器重试，离线设计和导出不依赖串口。

## 开发

使用 Node.js 24 和 npm，在此目录运行 npm ci、npm run dev。npm test 使用 Node 内置测试，npm run build 先执行类型检查，再生成 dist/index.html 和可直接分发的 PC_Assistant.html。源代码使用 Vue 3、TypeScript、Vite、Lucide 和 JSZip，画布通过 DOM 和 Pointer Events 实现。工程为 ZIP 内的 project.json，version 为 1。协议转换与校验集中于 src/project.ts。

## 迁移次序

1. 当前版本支持文本、矩形、进度条、按钮、图层和属性、草稿、工程文件、TF 卡导出及手动串口终端。
2. 接入旧工作区完整读取和设备配置回读、校验、备份，迁移开机动作及按键事件、指令编辑和诊断。
3. 迁移动画、图片和字体工具，补充其余组件、资源预算检查与设备预览。
4. 通过可选本地桥接接入共享串口和 Monitor 管理，保留不依赖宿主的离线浏览器编辑能力。完成真机回归后再切换默认入口。
