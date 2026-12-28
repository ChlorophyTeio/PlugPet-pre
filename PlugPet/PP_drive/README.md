# ESP32-S3 桌宠 · SD 配置驱动系统

ESP32-S3 上电后读取 `/sdcard/config.txt`，按编号加载动画和界面。Windows 上位机或插件宿主通过 UART0 发送文本命令。用 `cn:esp` 检查握手，收到 `bk:esp` 后发送 `sa:list` 查看已加载的动画。

屏幕、触摸电极、TF 卡和串口的引脚见 [根目录接线表](../../README.md#1-开发板和接线)。

## 三行文本框（261221 起）

先用 `ml:c` 创建矩形，再给三个 label 的 mov 字段传 `(rows,panel,index,slide)`。panel 是矩形标号，index 是行号 0–2。第一条 label 决定整体字号和文字颜色。矩形内只显示三行，行高为字体行高加 2 px。

- `slide=0` 立即更新指定行。
- `slide=1` 按 0、1、2 的顺序发送滚动后的三行。收到第 2 号行时，设备把旧首行和三行新内容合并到一个多行标签，在 160 ms 内整体上移一行，再移除旧首行。
- `ml:rows,28` 返回 `ml:rows,28,行高,纵向偏移,滚动中`，单位为像素，末位 1 表示正在滚动。未创建或已删除时返回 `ml:rows,28,none`。
- 销毁矩形会释放标签和行缓冲。示例见[功能指令表](../../document/功能指令表.xlsx)的「串口指令规范」。

## TF 卡资源目录

将 `release/sdcard/` 内的全部内容复制到 FAT32 TF 卡根目录。断电插卡后上电，检查启动日志中的挂载结果。固件把卡根目录挂载为 `/sdcard`。

如果 TF 卡挂载失败，固件会尝试挂载板载 Flash 的 12 MiB `petdata` 分区，读取其中已有的资源。若仍显示旧动画，请先确认启动日志里实际使用的存储介质。

当前固件已停用旧版串口文件上传和 PSRAM 临时播放入口。`sr` 只会重读设备本地配置。以下路径均相对于卡根目录。

```
/config.txt                     索引配置
/anim/neco_idle/neco_idle_0..9.espimg
/anim/neco_fly/neco_fly_0..7.espimg
/anim/neco_look/neco_look_0..6.espimg
```

`.espimg` = 32B 头（magic/版本/RGB565/大端/宽高/CRC32）+ RGB565 大端像素，
由 `utils/img2esp.py` 生成。

## config.txt

INI 风格：`#`/`;` 开头为注释，路径相对 `/sdcard`。

```ini
[system]              ; 旧 [sys] 仍兼容
bg=000000
mirror=               ; x / y / xy；留空不镜像（屏幕硬件镜像）

[always]              ; 常驻：初始化即加载，ul 不可卸载
lab=anim:1, anim:2    ; <class>:<num>，class = anim/img/ui

[anim:0]              ; 指令 sa:0
name=idle
dir=anim/neco_idle
frames=10
x=48
y=38
w=144
h=163
t=100                 ; ms/frame
# frame_ms=100x10    ; 可选（示意）：逐帧时长，须与 frames 数量一致；填写时以它为准

[anim:1]
name=fly
dir=anim/neco_fly
frames=8
x=13
y=76
w=214
h=88
t=30

[anim:2]
name=look
dir=anim/neco_look
frames=7
x=72
y=41
w=95
h=158
t=110

# 静态图片（LVGL lv_img）
# [img:0]
# name=logo
# dir=images/logo.espimg   ; 也可写目录，自动找 <dir>/<name>.espimg
# x=0
# y=0
# w=240
# h=40

# UI 文本框（LVGL label）
[ui:0]
lab=Neco Arc
x=79
y=2
w=83
h=24
```

- 动画帧路径：`/sdcard/<dir>/<dir最后一级>_<n>.espimg`
- 动画 `x/y` 省略时居中；`w/h` 省略或 0 时使用原始尺寸
- 动画 `frame_ms=30,30,30,80,…` 是逐帧时长（毫秒，10–60000），连续的相同值可写成 `30x3`；元素数必须等于 `frames`，否则忽略该行并告警。WebUI 制作 GIF 时会按原帧延时生成该字段（含重复帧）；`t=` 是统一间隔及旧配置的回退，没有有效 `frame_ms` 时每帧按 `t=` 播放
- 静态图片最多 8 个（`[img:0..7]`），UI 标签最多 8 个（`[ui:0..7]`）
- 动画索引范围 `0..15`；`[ui:X]` 的 `lab` 即显示文本

## 串口命令（UART0，115200 8N1）

### 更新 TF 卡配置

### 读取配置

发送 `cfg:read,0` 获取当前挂载存储的 config.txt 快照。设备回复 `cfg:file,<总字节数>,<8位CRC32>,<偏移>,<小写十六进制数据>`，每块最多 96 字节。按已接收的字节数继续发送 `cfg:read,<偏移>`。到达总长度后校验整份文件，大小限制为 1–65536 字节。读会话在末块或空闲超时后释放，不能用 cfg:end 提交。旧版固件需重新构建烧录。

### 实时信号

在 `[label]`、`[button]`、`[bar]` 或 `[arc]` 段内添加 `signal=clock|cpu|ram|psram|flash|wifi`。`clock` 只用于文字或按钮：`text=` 使用 `strftime` 格式（如 `%H:%M:%S`、`%Y-%m-%d`），设备 RTC 未校时显示 `--:--`。其余指标可用于四种控件，`bar` / `arc` 自动显示 0–100 百分比；文字和按钮的 `text=` 可用 `{value}` 表示数值、`{name}` 表示短名称，必须包含 `{value}`。设备每秒采样双核 CPU 占用、内部 RAM 与 PSRAM 堆占用、当前运行固件占应用分区的比例；Wi-Fi 按 RSSI 换算为 0–100%，未连接时为 0%。这些信号字段需要 ppnet-261205 或更新固件；旧的 `rtc=1` label 仍按 `signal=clock` 解释。指标信号每秒刷新；使用 `ef:1,rtc` 还会刷新时钟，关闭时保留时钟文字但指标仍更新。信号控件在界面重建或重新显示时重新绑定，无需重启。

### 组件变换

任意控件段可加 `rotate=0..359`（顺时针角度，默认 0）和 `mirror=x|y|xy`（左右、上下或同时翻转，默认不镜像）。变换绕控件所在的图层框中心，先镜像再旋转；两者可同时使用，适合图片、文字、按钮、进度条、圆弧、矩形和折线。`rotate=` / `mirror=` 需要 ppnet-261207 或更新固件。设备把原控件渲染成带透明通道的 PSRAM 快照，再做最近邻镜像和旋转；分配或渲染失败时保留未变换的原控件。具有实时信号的变换控件会随信号更新重新生成图像，动态 `ml` 组件也可移动/销毁。变换输出可能超出原图框，屏幕外部分会被裁切；示例和描述文件中的 `[system] mirror=` / `rotate=` 仍是整屏硬件设置，与控件字段互不影响。旧固件会忽略控件段内的这两个字段，WebUI 工程请先升级两端再导出使用。

### 组件按键绑定

在 ui 描述文件的组件段内添加 bind=事件号,动作。左、中、右键按下分别为 1、5、9，抬起分别为 0、4、8。动作仅接受 toggle、sa:0 至 sa:15、sa:stop、su:0 至 su:7。例如 bind=1,toggle 让左键按下切换本组件显隐，bind=9,su:2 让右键按下跳转至界面 2。只响应可见页面，组件绑定与 config.txt 全局事件同时有效。可用 ev:1 测试左键按下，ev:0 模拟抬起。

### 增量写入画布

WebUI 通过以下文本协议操作 TF 卡上的 ui/webN.txt。仅允许编号 0–7，单个文本文件最多 64 KiB。需要更新固件后才能使用。

- cfg:image,<CRC32 或 ->,<图片相对路径> 检查 ESPIMG 文件。内嵌图片比较校验值，外部图片仅检查是否存在。不会通过串口传图。
- cfg:webread,<偏移>,<编号> 回读已注册的 webN 界面，响应格式同 cfg:read。
- cfg:web,<字节数>,<界面 CRC32>,<编号>,<原配置 CRC32>[,<旧界面 CRC32>] 开始写入。继续使用 cfg:data 和 cfg:end。在提交前校验设备配置与原界面，防止基于过期快照覆盖数据。
- 新增时先写入界面，再在配置末尾追加索引。已占用编号和同名文件拒绝覆盖。更新已有 webN 时必须提供旧界面 CRC32，仅替换该界面。写入后重新加载；如断电导致新增文件未被索引，先备份并核对同名文件，再手动处理。
- WebUI 提交后回读校验。若提交超时，先重新读取设备，避免重复新增。

### 写入配置

上位机「设备 → 发送配置」只更新卡根目录的 `config.txt`，最大 64 KiB。首次使用需从当前源码构建并烧录固件。图片、动画帧和字体仍通过读卡器更新。

1. 发送 `cfg:begin,<字节数>,<8位十六进制CRC32>`，等待 `cfg:ack,0`。
2. 发送 `cfg:data,<十进制偏移>,<小写十六进制文本>`，每块最多 160 字节原文，等待 `cfg:ack,<下一偏移>`。校验覆盖原文件字节，包括换行。
3. 发送 `cfg:end`。设备校验、写卡并重载，成功回复 `cfg:ok`。收到 `cfg:err,<原因>` 或超时后从头重试。传输中断 10 秒后释放接收缓存。

重载会停止当前播放。用 `sa:list` 查看动画，或用 `ev:12` 测试开机动作。

规范见 `document/功能指令表.xlsx`：

| 命令 | 行为 |
|---|---|
| `sa:<idx>[,<x>,<y>,<m>,<times>,<stop>,<clean>[,<back>[,<ov>]]]` | 播放动画（整段缓存则不读 SD；长动画按帧读取 TF 卡）；`ov=1` 时冻结上一画面作背景再叠加播放 |
| `sa:stop` | 停止动画；非常驻缓存释放，常驻缓存保留 |
| `sa:list` | 打印动画索引/帧数/位置/t/缓存状态 |
| `pl:anim,<n>` / `pl:img,<n>` / `pl:ui,<n>` | 预加载资源 |
| `pl:img,<n>[,<x>,<y>,<w>,<h>,<m>,<ov>]` | 立即显示静态图片；位置留空用配置值，宽高为 0 用原尺寸，`ov=1` 保留当前层并显示在最前 |
| `su:<idx>[,<lv>[,<ov>[,<x>,<y>]]]` | 显示描述型 UI；`ov=1` 保留当前层并显示在最前，`x,y` 临时指定左上角 |
| `clr:<ui\|anim\|img\|all>` | 隐藏全部界面、动画及冻结的叠加快照、静态图片，或全部三类画面；不卸载素材缓存，也不清除 `ml` 动态组件 |
| `ul:anim,<n>` / `ul:img,<n>` / `ul:ui,<n>` | 卸载资源；常驻的拒绝 |
| `ul:all` | 卸载所有非常驻资源 |
| `cn:ram` | 查询 PSRAM，应答 `bk:ram,<百分比>\n` |
| `cn:esp` | 握手，应答 `bk:esp\n`（旧 `cn esp` → `bk esp\n`） |
| `cn:touch` | 返回三路触摸状态，供 PP_Assistant 的「触摸监控」读取 |
| `sr` | 重新读取 `config.txt`、重建控件、重新预加载常驻 |
| `help` / `?` | 命令帮助 |

触摸应答是 `bk:touch,<按下阈值%>,<松开阈值%>,<方向>,...`。后续按左、中、右顺序
各返回一组 `GPIO,原始计数,中值滤波计数,开机基线,按下状态`。方向为 `1`，表示触摸时
计数上升。按下状态为 `0` 或 `1`，基线为 `0` 表示尚无有效校准。

`sa` 字段：

| 字段 | 说明 |
|---|---|
| `idx` | 动画索引（`[anim:idx]`） |
| `x,y` | 本次播放位置；留空用配置默认值 |
| `m` | 镜像：`x` / `y` / `xy`；留空不镜像 |
| `times` | 播放次数；`0` 或留空 = 无限循环 |
| `stop` | 播完指定次数后的下一轮在第 N 帧暂停并保留画面（`0` 表示第一帧） |
| `clean` | 播完指定次数后的下一轮在第 N 帧隐藏画面；与 `stop` 同时给出时仅 `clean` 生效 |
| `back` | 非空（如 `b`）= 播完后串口返回 `sa:<idx> over\n` |
| `ov` | `1` 保留上一画面并叠加显示当前动画（上一帧冻结为底图），`0` 先替换当前层；省略时保持旧版图层规则 |

示例：

```text
sa:1,0,0,,2,0      在 (0,0) 播放 1 号动画 2 次，完成后继续
sa:1,2,3,x,2,0     在 (2,3) 播放 2 次，沿 x 轴镜像
sa:1,0,0,xy,1,0    在 (0,0) 播放 1 次，xy 都镜像
sa:1,0,0,,2,1      播放 2 次后停止（停在最后一帧）
sa:1,0,0,,2,0,b    播放 2 次后返回 "sa:1 over"，继续播放
```

- 固定命令（`sa:stop`/`sa:list`/`sr`/`help`/`cn:ram`/`cn:esp`/`ul:all`）最后字符到达即执行；
  `sa:`/`pl:`/`ul:`/`cn:` 参数指令在最后一个字节后 **50ms 静默**提交（串口助手不回车也可用），带回车也兼容。
- 兼容全角字符（`ｓａ：１` → `sa:1`）；未知命令打印帮助。

**画面叠加与清除（ppnet-261212 起）**：`sa`、`pl:img`、`su` 的第 `ov` 字段为 `1` 时保留已有界面、图片、动画或冻结背景，并把新内容放到最前；`ov=0` 则先清除原有各层再单独显示新内容。动画叠加只冻结发起时的整帧作为静态背景，不会继续播放旧动画；静态图或 UI 的透明区域可透出下层。省略 `ov` 的旧指令仍按原有图层规则解释，新编辑器生成的显示指令始终显式写入 `ov=0` 或 `ov=1`。`clr:ui`、`clr:anim`、`clr:img`、`clr:all` 只隐藏对应画面（`clr:anim` 还会停止播放并隐藏冻结快照），素材仍留在缓存里，可以再次显示；卸载缓存仍使用 `ul:`。

**无线投屏透明度（ppnet-261210 起）**：`/cast` 只接受普通 JPEG，或 `PPA0` 加 14400 字节四级 alpha 掩码再跟 JPEG；后者在黑底上按透明度合成，投屏期间不保留或合成桌宠底层。旧客户端的 `PPA1` 叠加包不再接受。浏览器与 Windows 后台串流均已移除「叠加显示」；背景抠色仍可让透明区域显示为纯黑、半透明边缘与黑色混合。投屏结束或断线约 3 秒后照常恢复之前的显示。

**帧率同步（ppnet-261217 起）**：动画以开始播放时的单调时钟为起点，把已经过的时间映射到 `frame_ms` 的累计时间轴，并同时确定循环和帧。渲染能力足够时，每帧在原定时刻切换；渲染慢于时间轴时丢弃已经过期的帧，直接显示当前时刻应出现的帧，不通过增加延时把慢帧“补回来”；渲染再快也不会提前显示后面的帧。因此降低显示帧率只会减少实际呈现的帧数，不会让整段动画变慢。延迟帧的预解码不会把时间带入下一帧，循环、`times=` 的完成时刻、`stop`/`clean` 的停帧时刻仍按原始时间轴计算。所有缓存策略及镜像共享这一时钟；旧配置未设置 `frame_ms` 时按 `t=` 逐帧推进，仍可用 WebUI 重新导出精确时间轴。

## 资源策略（多动画缓存 + 常驻/预加载）

- 每个 `[anim:X]` 有独立缓存。短动画把基础帧整段缓存到 PSRAM（最多 64 帧，且不超过动画缓存预算的一半），播放和切换只换 LVGL 描述符，**不再读取 SD**。
- 超过该阈值、完整帧放不进一半预算但 3 字节/像素的 RGBA 动画可在总预算内整除时，使用**紧凑全帧缓存**：每帧的 RGB565 原样连续存放，alpha 用 PackBits（RLE）精确压缩；播放时解码到两块 PSRAM 乒乓缓冲，普通/x/y/xy 镜像直接按目标坐标写入，不做额外整帧翻转。当前帧交 LVGL 后，同核心低优先级解码任务会在渲染/SPI 等待期间预解码下一帧到另一缓冲，循环计数、停止/清除帧、叠加快照仍走原有播放流程。`web_1_tt` 44 帧 240×240、30 ms/帧在真机上首次约 3 秒完整载入（包含原始扇区直读、CRC 与压缩），随后普通/x/y/xy 实测约 33.17/32.96/33.23/33.06 帧/秒，接近原 GIF 的 33.33，无刷屏错误或丢帧；首次等待比流式长，但循环播放不再逐帧读卡。缓存不足、分配失败或动画仍大于预算时，回退到只缓存首帧的流式路径。
- 流式路径只缓存首帧，其余帧用两块 PSRAM 缓冲按播放顺序从 TF 卡读取，不再截断。镜像在解码时直接处理；首帧之后的播放速度受 TF 读取速度限制。流式帧缺失或 CRC 错误时保留最后显示帧并停止推进。
- 流式路径在播放开始时顺序扫描一次帧目录，记录每帧起始簇和大小，再沿 FAT32 链合并连续簇，用 32 KB 内部 DMA 缓冲按物理扇区批量读取；首帧也复用该路径。仅在 FAT32 TF 卡上启用，映射建立失败或使用内部 Flash 资源时回退到 VFS 读取。扫描时若 `f_readdir` 的目录窗口恰被跨簇 FAT 读取覆盖，用 `f_open` 打开刚匹配的文件补取起始簇；索引阶段失败时也不能在流式播放中反复全目录重扫。512 B 簇卡上的 90 帧 240×240 动画实测约 14 帧/秒；`web_1_tt` 44 帧 240×240、100 ms/帧在真机上约 10 帧/秒，连续 12 秒无刷屏错误，低于配置的 20 帧/秒仍受逐帧绘制与刷屏耗时限制。
- 整段缓存使用不镜像的基础帧，`x` 变体在后台预加载时生成（启动阶段跳过），其它缺失的 `x / y / xy` 变体在播放时按需生成并缓存。镜像不额外读取 SD。
- **常驻**：`[always] lab=anim:1, anim:2` 在 `sr`/上电后自动加载并 `pinned`；
  `ul` 与 LRU 都不会卸载它。只有 `sr` 会重建（随后重新预加载）。
- **预加载**：`pl:anim,N` 立即加载但**不 pin**，之后可被 `ul` 或内存不足时的 LRU 淘汰。
- **卸载**：`ul:anim,N` / `ul:img,N` / `ul:ui,N`；`ul:all` 卸载所有非常驻资源。
- **内存上限**：动画缓存共 6MB（含紧凑全帧缓存、解码缓冲或流式双缓冲的预留）。短动画整段缓存需要超过 6MB 的一半时，优先尝试紧凑全帧缓存；仍放不下或分配失败才只缓存首帧并流式播放，为常驻和其它动作留出空间。超限时按 LRU 淘汰非常驻、非当前播放的缓存；缓存失败会记住该动画并回退，不会循环重试卡顿。普通整段缓存的镜像分配失败时回退为不镜像并告警。
- `sa:stop` 停止播放并释放当前非常驻动画缓存；常驻缓存保留。`stop=1` 播完停在最后一帧并保留缓存。
- **PSRAM 查看**：`cn:ram` 应答 `bk:ram,<百分比>`；串口日志同时打印 used/total/free
  与每个动画缓存的帧数/字节/pin 状态。
- 静态图片在配置加载时读入并作为 LVGL `lv_img` 显示；`ul:img` 可卸载，`pl:img` 重建，
  `sr` 全部释放重载。
- 屏幕镜像 `[system] mirror=` 走 ST7789 MADCTL，和动画资源镜像互不影响。
- 帧缺失/CRC 错误会放弃本次加载并打印具体路径。

## LVGL UI

- 依赖：`main/idf_component.yml` 声明 `lvgl/lvgl: ^8.3.0`，实际拉取 **8.4.0** 到 `managed_components/`。
- 精简配置（`sdkconfig.defaults`）：RGB565、`LV_COLOR_16_SWAP=y`、48KB 内存、Montserrat 14，
  关闭示例/透明屏（16 位色透明屏会变成 3 字节 ARGB8565 缓冲）。
- 渲染结构：
  - 背景色 = `[system] bg`（兼容 `[sys]`）；
  - 每个 `[img:X]` 是一个 LVGL `lv_img`；
  - 动画是一个 LVGL `lv_img`，每帧通过 `lv_img_set_src()` 切换；
  - 每个 `[ui:X]` 是一个 LVGL `lv_label`（深色框、蓝边，文本居中）；
  - LVGL `full_refresh=1`，整屏渲染到 `s_lcd_fb`（面板字节序）后统一刷屏。
- 移动 UI：`lv_obj_set_pos()` / `lv_anim`；动画帧数据坐标/镜像已在加载阶段处理。
- **镜像说明**：LVGL 8.4 的 `lv_img_set_zoom` 是 `uint16_t`，不支持负缩放/翻转；
  因此镜像用 PSRAM 变体缓存实现（x/y/xy 预生成），不依赖 LVGL 变换。
- 启动自检：`ui check[0]: 'Neco Arc' (79,2)-(161,25), nonblack=...`。

## 编译 / 烧录 / 监视

只想烧录现成镜像时，可直接运行发布包的 `release\PlugPetFlash.exe [COM口]`。烧录器内置引导程序、分区表、诊断镜像、Python 和 esptool。正式应用优先读取 `release/PP_Firmware/firmware.bin`，单独复制 EXE 时使用内置应用。默认使用随包镜像；需要更新发布文件时先执行 `PlugPetFlash.exe --stage`。

网络、自动校时与 OTA 已集成在默认环境中。参见 [网络版使用说明](../../release/NETWORK.md)。

### VS Code + PlatformIO

安装 **PlatformIO IDE** 扩展，在 VS Code 打开 `PlugPet/PP_drive/`，选择环境
`esp32s3_n16r8`。按 **Build → Upload → Monitor** 编译、烧录并查看 UART0
日志。首次编译会自动安装工具链和 LVGL 8.4.0。

```sh
pio run -e esp32s3_n16r8                           # 编译
pio device list                        # 查看串口
pio run -e esp32s3_n16r8 -t upload --upload-port COM7  # 把 COM7 换成实际端口
pio device monitor -e esp32s3_n16r8 --port COM7       # 115200
```

- 编译产物位于 `.pio/build/esp32s3_n16r8/`。`firmware.bin` 是应用镜像。首次烧录请使用 **Upload**，它也会写入 bootloader 和分区表。
- `platformio.ini` 固定 espressif32 6.11.0 和 ESP-IDF 5.4.2。`boards/plugpet_n16r8.json` 定义 16 MB Flash，`sdkconfig.defaults.esp32s3` 启用 Octal PSRAM。引脚集中在 `main/board_pins.h`。
- CH340N 板若上传停在 `Connecting…`，先关闭串口监视，再按住 BOOT、按一下 RESET、松开 BOOT 后上传。烧录完成后若未自动重启，再按一下 RESET。

#### Windows 首次配置缺少组件管理器

如果 CMake 报 `No module named 'idf_component_manager'`，在 VS Code 的 PowerShell
终端中，把缺少的依赖装进日志显示的 ESP-IDF 虚拟环境。以下是默认安装路径。

```powershell
$idfPython = "$env:USERPROFILE\.platformio\penv\.espidf-5.4.2\Scripts\python.exe"
& $idfPython -m pip install "idf-component-manager~=1.5.2"
& $idfPython -c "import idf_component_manager.prepare_components; print('IDF component manager OK')"
```

看到 `IDF component manager OK` 后，先在 PlatformIO 点 **Build**，通过后再点 **Upload**。
`Could NOT find Git` 是单独的警告。可在 Windows 终端用 `git --version` 检查
Git 是否在 PATH 中。安装 Git 或改完 PATH 后，完全退出并重开 VS Code。

### 触摸引脚与逐路阈值

默认按下阈值为 15%，松开阈值为 5%。在资源目录的
`config.txt` 中可按需覆盖某一路。每行依次填写按下百分比和松开百分比，要求
`1 ≤ 松开 < 按下 ≤ 100`。下例把左路调到 12% / 4%，中路调到 18% / 6%。

```ini
[touch]
left=12,4
middle=18,6
```

省略的通道使用默认值。从 261222 起，可在同一个 `[touch]` 段添加 `gpios=1,2,7`，顺序为左、中、右，使用 GPIO 编号。只允许 1、2、4、5、6、7、13 中的三个不同值。缺省、重复或非法时整组回退到 4、5、6。GPIO3、8–12 用于屏幕，14 用于 TF 卡。

断电后再连接新电极。在 WebUI「工作区 → 触摸阈值」写入配置，或手动改卡后重新启动。换脚会重新校准，前两秒请勿触碰。用 `cn:touch` 或监测卡片核对实际 GPIO 和基线。仅修改阈值时不会重新校准。事件编号和左右键组合操作跟随逻辑键位。

### 原生 ESP-IDF

在 ESP-IDF 5.4.4 命令提示符进入 `PlugPet/PP_drive/`。两种构建方式共用
`main/`、`sdkconfig.defaults` 和 `partitions.csv`。

```bat
build.bat
flash.bat COM7
flash.bat COM7 115200
monitor.bat COM7
```

没有 `sdkconfig` 时，`build.bat` 初始化 ESP32-S3 配置。已有配置时按配置
继续增量构建。烧录默认波特率为 `460800`，连接不稳时可用第二个参数调整。

实测（COM6，按功能指令表）：

```
config loaded: 3 anim(s), 0 img(s), 1 ui(s), bg=0x000000, mirror=none, always=2
[always] anim [1] fly pinned ... (1205248 B)
[always] anim [2] look pinned ... (840560 B)
ui check[0]: 'Neco Arc' (79,2)-(161,25), nonblack=1992
cn:ram             -> bk:ram,25   (常驻 fly+look 已加载)
pl:anim,0          -> cached idle (10 frames, 1833 KB), cn:ram -> bk:ram,48
sa:0,0,0,,1,1,b    -> cache=reused, "sa:0 over", stopped
ul:anim,0          -> released 1791 KB, cn:ram -> bk:ram,25
ul:anim,1          -> pinned by [always], refused
sa:1,0,0,x,1,1,b   -> mirror x variant reused, instant, "sa:1 over"
ul:ui,0 / pl:ui,0  -> label released/recreated
ul:all             -> keep pinned anim 1/2, release non-pinned
cn:esp -> bk:esp   ; cn esp -> bk esp (PP_Monitor 兼容)
sr                 -> reload + re-pin always (播放中也可安全重建)
```

## 插件配置快照 · 261220

主通道 UART 或已配对的 Wi-Fi RPC 支持 cfg:pluginread,<offset> 分块读取 TF 卡根目录 plugins.txt。首次读取不存在时返回 cfg:err,missing。cfg:plugins,<size>,<crc32>,<new 或旧文件 CRC32> 发起写入，后续沿用 cfg:data 与 cfg:end。CRC32 使用 8 位小写十六进制，new 仅用于创建。正文为 PPPLUGIN1、一个 LF 及 UTF-8 JSON，合计最多 65536 字节。写入前校验旧版本和临时文件，复用 TF 事务恢复，不重载桌宠配置。插件参数和连线由上位机按本机插件校验。
