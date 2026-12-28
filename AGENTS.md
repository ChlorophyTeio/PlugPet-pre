# PlugPet 开发指南

PlugPet 是 ESP32-S3 插件化电子桌宠。Windows 上的 M 插件识别行为，PP_Monitor 按概率选择模式并启用绑定的 R 插件。R 插件通过串口发送指令，设备从 TF 卡加载资源，用 LVGL 在 240×240 的 ST7789 屏幕上显示。设备也可以独立响应开机和触摸事件。

本文件维护项目的开发约定，`CLAUDE.md` 只引用本文件。接手时先看 [README.md](README.md)、[CHANGELOG.md](CHANGELOG.md) 和相关模块的 README。文档有出入时，用当前源码、构建脚本和实际发布配置核对。历史测试结果不能代替本次验证。

## 按任务定位源码

| 要改什么 | 从哪里开始 |
| --- | --- |
| WebUI 画布、导航、工程与导出 | [PP_Assistant](PlugPet/PP_Assistant/README.md) 是首选上位机。Vue 3 + TypeScript + Vite。看 `src/App.vue`、`project.ts`、`geometry.ts`、`drafts.ts` |
| 设备工作区、触摸、素材 | WebUI 的 `src/Workspace.vue`、`workspace.ts`、`touch.ts`、`Media.vue`、`media.ts` |
| 插件连线、本机服务、共享串口 | WebUI 的 `src/Monitor.vue`、`Graph.vue`、`bridge.ts`，后端 `Host.cs`、`bridge.c`，共享实现 [shared/serial_bus.h](shared/serial_bus.h) |
| 行为识别与响应调度 | [PP_Monitor](PlugPet/PP_Monitor/README.md) 的 `main.cpp` 管托盘、生命周期和自检，`src/keyboard.cpp` 管键盘，`src/plugin_host.cpp` 管调度，`src/serial_win.cpp` 管串口 |
| 新增或调整 DLL | [PP_Patch](PlugPet/PP_Patch/README.md) 的 `M_patch/`、`R_patch/`，示例在 `devkit/`，接口在 [plugin_api.h](PlugPet/PP_Patch/include/plugin_api.h) |
| 固件、协议、显示、触摸 | [PP_drive](PlugPet/PP_drive/README.md) 的 [main/main.c](PlugPet/PP_drive/main/main.c)，引脚见 [board_pins.h](PlugPet/PP_drive/main/board_pins.h)，指令表见 [功能指令表](document/功能指令表.xlsx) |
| 发布、资源、外壳 | [release](release/README.md) 是运行包。`assets/` 存素材，`utils/` 有 GIF 拆帧、精灵表切片和 ESPIMG 转换工具，`shell/` 只存模型，[装配说明](document/shell/README.md) 和铜箔模板在 `document/shell/`，本地建模脚本在 `temp/shell/` |

## Windows 构建与验证

下表命令按 `cmd.exe` 写法列出。PowerShell 中运行当前目录的批处理或程序时加 `.\`。按改动范围选择验证步骤。

| 工作目录 | 操作 |
| --- | --- |
| `PlugPet/PP_Assistant/` | 使用 Node.js 24。首次安装运行 `npm ci`，开发用 `npm run dev`，测试用 `npm test`，类型检查和打包用 `npm run build` |
| `PlugPet/PP_Assistant/` | `build_host.bat` 用 x64 MinGW-w64 和 .NET Framework 4.x 编译器构建 `PlugPetBus.dll`、`PlugPet.exe`。Windows 的 `tests/host.mjs` 会从根目录的 `release/` 复制宿主、HTML 和插件配置，先确保这些产物已更新 |
| 根目录 | `build_release.bat` 使用 MinGW-w64、GNU Make 和 .NET Framework 编译器构建五个插件、Monitor 和 WebUI 宿主。可传入独立输出目录。已有监控配置、插件参数及 `sdcard/` 会保留 |
| `PlugPet/PP_Monitor/` 或单个插件源码目录 | `make SHELL=cmd.exe`，若安装的是 MinGW Make 则用 `mingw32-make SHELL=cmd.exe` |
| `release/PP_Monitor/` | `PP_Monitor.exe --selftest` 检查按键，`PP_Monitor.exe --plugin-selftest` 离线检查插件。调试日志用 `--console` |
| `PlugPet/PP_drive/` | PlatformIO 用 `pio run -e esp32s3_n16r8`。原生 ESP-IDF 在已初始化的命令提示符中运行 `build.bat`，环境检查见 `idf-run.bat`。修改 `sdkconfig.defaults` 后核对实际生效的 `sdkconfig` |

**发布顺序**：前端改动先在 WebUI 目录执行 `npm run build`，再按需运行根目录 [build_release.bat](build_release.bat)。前者通过 `publish.mjs` 更新两个目录下的 `PP_Assistant.html`，后者只复制现有 HTML。直接改生成的 HTML 会在下次构建时丢失。固件独立构建，`release\PlugPetFlash.exe --stage` 只整理固件镜像。

## 上位机与插件

- 发布入口是 [Start_WebUI.bat](release/Start_WebUI.bat)，本机访问 http://127.0.0.1:8765/ 。脚本默认绑定所有网卡，页面无登录验证。仅本机使用可设 `WEBUI_HOST=127.0.0.1`。保留 `/bridge` 的回环地址、Host、Origin 和请求头校验。离线 HTML 可编辑，插件管理和共享串口依赖本机服务。
- WebUI 与 Monitor 在同账户、同会话、同权限下共享串口。先断开旧版助手。共享连接限一个页面，回包广播且没有请求编号，避免并发发送同类请求。Web Serial 直连独占端口。关闭 WebUI 后 Monitor 可继续运行，关闭日志窗口只会隐藏窗口。
- WebUI 主控制连接保持单通道（USB 或 Wi-Fi），用于配置和终端以避免回包冲突；「无线投屏」另有独立 Wi-Fi 目标，USB 连接可保持不断开，投屏仍直接走设备 Wi-Fi。不要为了投屏切换或释放主连接。
- 更新流程：`releases.ts` 只缓存查询，`updateSelection.ts` 统一选通道版本（预览通道同号优先正式版），`webUpdate.ts` 负责 WebUI 检查/预下载/空闲应用，`Network.vue` 负责固件自动比对/拉取/UART 空闲 OTA。`Host.cs` 的 `webUpdate` 用 `prepare/poll` 把页面留在内存 staging，只有 `apply`（以及旧 `start`）在无串口租约、无烧录、无后台投屏时原子替换并保留 `.bak`；45 秒内新页面未 `ready` 自动回滚。修改更新动作或页面协议必须递增 `hostApi`（当前 4），并重建 `PlugPet.exe`、`PP_Assistant.html` 和 manifest。
- 运行时读 [release/PP_Monitor/config.json](release/PP_Monitor/config.json)。当前配置格式 v3，DLL 接口为 ABI v4，导出 `plugin_get_api()`。宿主程序名为 `PP_Monitor.exe`。新增插件时同步检查配置、manifest 端口和发布脚本。
- M 插件 `activity`、`watching` 默认每 5 秒并行分析，最高概率达到 50 时按模式启用 R，按胜出 M 的冷却时间暂停分析。冷却期间 R 继续运行。冷却后无模式达标时检查 `persist` 和 `always`。有 `links` 时优先匹配监控插件与模式，检查 `behaviors` 中启用前的指令、延时和等待回包。
- R 插件有 `letter_rain`、`coin_rain` 和通用响应 `response`。简单的打字动画切换可配置 `enter`、`after`、`delay_ms`、`exit`。各插件只清理自己创建的 `ml` 槽位。键盘回调保持短小，串口发送走队列，避免在钩子里阻塞。
- 插件参数优先使用 DLL 同目录的 `<name>_config.json`。通常约 2 秒热重载，`hidden_start` 只在启动时读取。保存时保留已有设置及未编辑字段，避免覆盖用户配置。

## 设备、资源与协议

- ESP32-S3 N16R8，16 MiB Flash、8 MiB Octal PSRAM，LVGL 8.4。SPI 屏 SCLK/MOSI/CS/DC/RST/BL 对应 GPIO 12/11/10/9/8/3。四位 SDMMC 的 CLK/CMD/D0/D1/D2/D3 对应 15/16/17/18/21/14。左、中、右电容键接 4/5/6，开机校准时松手。
- [release/sdcard/config.txt](release/sdcard/config.txt) 是发布工作副本，也是本地 PC 的 sdcard 母本。将 `release/sdcard/` 内的内容放到 FAT32 TF 卡根目录。资源路径相对卡根目录，编号取自配置段。动画 0–15，静态图和界面各 0–7。保留用户资源，挂载失败时不要自动格式化。
- **本地 sdcard 同步**：每次制作素材、整理资源或调整配置后，除了写入设备，还必须把最终文件和配置按相同相对路径同步到本地 `release/sdcard/`（包括新增素材以及修改、删除后的目录状态）。不要只保存在浏览器草稿、临时目录、设备或 Wi-Fi 上传结果里。这样用户既可以把 `release/sdcard/` 全部内容直接拷到 TF 卡根目录，也可以在工作区选择这些素材通过 Wi-Fi 写卡。不得用旧模板或构建产物覆盖用户已有的资源修改。
- UART0 使用 115200 8N1，调试建议以 LF 结尾。保留固定命令即时识别及静默提交机制，见 `line_ready_short()` 和 `input_task()`。握手 `cn:esp` → `bk:esp`。查询用 `cn:touch`、`cn:ram`、`sa:list`。
- `sa:<编号>` 播动画，完整字段为 `sa:index,x,y,m,times,stop,clean,back,ov`，省略中间参数时保留逗号。`su:<编号>,lv,ov,x,y` 显示界面，`pl:img,编号,x,y,w,h,镜像,ov` 显示图片；`ov=1` 保留已有画面并把新内容叠在最前，`ov=0` 替换原有各层。`clr:ui|anim|img|all` 只隐藏对应画面，保留缓存和动态组件。`ml:c`、`ml:k` 管理动态组件，`pl`、`ul` 管理缓存，`sr` 重读配置并重建资源。
- 配套固件支持 `cfg:read` 回读配置、`cfg:begin/data/end` 分块写入配置、`cfg:web` 增量写入界面 TXT。保留备份、版本冲突检查、CRC32 和回读校验。超时后先回读。动画帧、图片、字体通过读卡器复制。历史 `DL_SD` 二进制上传流程已停用。
- `[event]` 共 13 个事件，`ev:0..11` 按左、中、右分组，每组依次为 U、D、B、O，`ev:12` 为 `upSD`。每个事件最多 4 条动作，每条最多 80 字节。D 按下，U 抬起，B 等抬起且 D/U 的回包均完成后执行，O 在 B 完成后收尾。当前界面组件先于全局触摸事件响应。

## 固件修改注意事项

- 从 `app_main()` 跟踪初始化。串口和触摸任务向 `s_cmd_queue` 投递命令，`render_task()` 中的 `sys_cmd_apply()` 负责应用。运行时 LVGL 控件、播放状态和缓存由渲染任务管理。卸载界面后检查 RTC 注册表，避免保留已释放的控件指针。
- 保持整帧 DMA 缓冲和异步刷屏完成同步。当前 16 位色开启 `LV_COLOR_16_SWAP`，ESPIMG 的 RGB565 已按面板字节序保存，不要再次交换。保持屏幕不透明，透明素材用独立 alpha 通道。
- PSRAM 动画缓存预算 6 MiB，优先淘汰非常驻、非当前播放的缓存。释放前解除 LVGL 引用。保持 `anim_load_pump()` 分片预加载，播放时复用内存帧。`[always]` 资源受保护，`ul:all` 还会清除所有动态组件。
- **长动画播放**：WebUI 的 `src/media.ts` 和固件都允许最多 999 帧。不超过 64 帧且能放入动画缓存预算一半的动画会整段缓存；超过该阈值但完整 RGBA 帧能在 6 MB 缓存预算内放下的 3B/px 动画，使用 `anim_packed_reserve/store/decode` 的紧凑全帧缓存：RGB565 原样按帧连续存放，alpha 用无额外缓冲的 PackBits 编码，解码直接按普通/x/y/xy 的目标坐标写到两块 3B/px PSRAM 乒乓缓冲，不做额外整帧镜像。它从播放开始就走 FAT 原始直读（`j->packed` 也启用 `anim_raw_map`）。当前帧交 LVGL 后，渲染任务提交下一帧给同核心较低优先级的 `anim_decode` 任务，在 LVGL/SPI 等待期间填充另一缓冲；不要把它改到另一核心并发跑，双边争用 PSRAM 会把实测帧率从约 33 拉低到约 31.6。真机 `web_1_tt` 44 帧 240×240、30 ms/帧首次约 3 秒载入，普通/x/y/xy 预热后约 33.17/32.96/33.23/33.06 帧/秒（原 GIF 33.33）；`anim_packed_decode_wait` 必须在停止、切换、重建及释放缓存前收回到期解码，失败或仍放不下时保留同步解码/首帧流式回退。流式路径用目录索引、FAT 连续簇与 32 KB 内部 DMA 直读，CRC32 用 `esp_rom_crc32_le`。`anim_stream_index_ensure` 不能假设 `f_readdir` 后的 `fs->win` 始终是刚返回的目录扇区：目录跨簇时 FatFs 会读 FAT 覆盖窗口，必须由文件对象补取起始簇，并确认索引找到全部帧；否则逐帧重扫目录会让长动画退化到约 1 帧/秒。改动缓存/解码后要核对普通、x/y/xy 镜像、`sa:stop`/清除帧、内存不足回退，并用实机长动画验收，不能只看日志确认加载完成。
- **帧率同步**：WebUI `gifFrameTimes()` 读取 GIF 图形控制扩展的原始帧延时，素材预览用 `frameAt(elapsed, cycle)`，导出写可选 `frame_ms=`（连续相同值用 `30x3`，读取端支持重复行，数量必须与 `frames` 一致）；`t=` 只是平均值和旧配置的逐帧统一回退。固件时间轴算法集中在 `PP_drive/main/anim_timeline.h`，以 `s_anim_started_us` 起的单调 `elapsed_us` 映射完整循环和当前帧；不要退回“每帧 `vTaskDelay(t)`”、按上次渲染加间隔或为迟到帧重置起点，否则播放速度会随 CPU/FPS 漂移。预取请求要携带所属 `cycle`，早到要等原定时刻，迟到且同轮的帧可立即追赶，过旧轮次/过期帧必须丢弃，渲染慢只跳过帧不拉长动画；停止/清除目标与循环次数也按累计时间轴判定。普通缓存、紧凑/流式预取、x/y/xy 镜像、淡入/覆盖快照都要用同一时钟；变更后用 `tests/anim_timeline_test.c`、WebUI `tests/media.mjs` 的 `frameAt`/GIF 解析测试及设备不同 `t`、非均匀 `frame_ms`、慢动画和取景回归验证。
- **实时信号**：画布 `label` / `button` / `bar` / `arc` 可设 `signal=clock|cpu|ram|psram|flash|wifi`；`bar` / `arc` 用 0–100 百分比，文字和按钮用 `text` 模板（`{value}`、`{name}`）或时钟 `strftime` 格式，导入旧 `rtc=1` 转为 `clock`。信号定义集中在 `PP_Assistant/src/signals.ts`，固件控件解析与刷新位于 `PP_drive/main/main.c`，CPU 依赖 FreeRTOS 运行时间统计；新增信号须同步两端、文档和往返测试，并升级 `PlugPet/VERSION` 及发布清单。
- **画面叠加与清除**：工作区指令编辑器支持 `clr:ui|anim|img|all`，只隐藏对应画面及动画冻结的叠加快照，不卸载缓存或动态 `ml`；`sa`、`pl:img`、`su` 的显式 `ov=1` 保留已有画面并把新内容叠在最前，`ov=0` 替换原有各层，省略 `ov` 的旧指令保持原图层规则。命令模型、解析、往返和校验集中在 `PP_Assistant/src/commands.ts`，界面状态和错误提示在 `Workspace.vue`，设备合成与隐藏规则在 `PP_drive/main/main.c`。编辑器的生成按钮始终显式写 `ov=0/1`；不要破坏旧指令兼容或让清除误删缓存。`anim_start()` 的 `ov=0` 必须在准备新动画的紧凑解码/流式乒乓缓冲之前调用 `composition_clear()`，因为 `anim_stop_playing()` 会释放这些共享缓冲；若放在首帧解码后再清，会把刚解出的首帧释放掉，表现为 `sa` 只刷新一帧便停在原地。改完要同时实测旧式 `sa:8,,,,0,,,0,0`、`ev:1` 和编辑器的显式 `ov=0`。
- **控件变换**：UI 段 `rotate=0..359`、`mirror=x|y|xy` 是单控件变换，绕图层名义框中心、先镜像再顺时针旋转，与系统屏幕旋转/镜像及动画素材镜像无关。WebUI 的 `Layer` 始终保存默认 `rotate:0, mirror:""`，导出只写非默认值；固件 `ui_part_t` 只保留按需分配的内部小结构 `ui_view_t *view`，其中保存隐藏原控件 `source`、实际显示的 `lv_img` 快照和 PSRAM 像素。实时信号仍写入 `source`，随后由 `ui_transforms_refresh()` 重拍，`ml` 移动/销毁和释放路径要同时处理两对象及像素。信号注册表也按需从 PSRAM 分配，避免压缩启动时的内部 RAM 导致 HTTP 服务无法创建。改解析或渲染时须补前端往返、非法值测试与真机各角度/镜像/动态信号验证，并升级两端版本。
- **无线投屏显示**：无线投屏不提供叠加显示，投屏时暂时遮住桌宠，停止或断线后恢复；背景抠色只负责透明，透明区域在设备上按黑色合成。浏览器（`Cast.vue`）和 Windows 后台（`BackgroundCast.cs`）两条编码路径只在开启抠色时用 `chroma.ts` 生成 PPA0 和四级掩码，未抠色发送普通 JPEG。`network.c` 的 `network_cast` 只接受普通 JPEG / PPA0，不再解析或合成 PPA1，也不传入桌面帧。不要恢复叠加选项或全不透明掩码传输。

## 联调与交付

1. 固件更新默认走 Wi-Fi OTA，沿用 [WebUI 的本地固件上传流程](PlugPet/PP_Assistant/src/Network.vue) 和已有配对。确认设备地址、当前启动槽和传输空闲，断开无线控制会话并保持设备联网。上传原生构建的 `PlugPet/PP_drive/build/esp_desk_sys.bin`，收到 `reboot` 后核对新启动槽、版本和运行状态。OTA 不可用时先排查网络和配对，不要默认要求用户按 BOOT。首次烧录或恢复需要串口时，用 `pio device list` 核对实际端口，断开上位机并退出 Monitor，保留用户的 `Tools/UartAssist.exe`。原生构建可用 `PlugPet\PP_drive\flash.bat COM7`，发布包用 `release\PlugPetFlash.exe COM7`，将示例端口换成目标端口。
2. 真机按 [项目检查](document/项目检查.md) 验收。确认 TF 卡挂载、握手和触摸读数，再用 `sa:list` 核对帧数，播放有效编号，检查界面、触摸及打字后恢复待机的行为。
3. 改动跨端协议时同步核对固件解析、WebUI 与相关插件。区分已执行的离线测试和实机验证，列出未验证的硬件行为。维护 Windows 批处理时保留既有 ASCII 和 CRLF 格式。
