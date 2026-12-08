# PlugPet 上位机（PC_Assistant）

基于 **LCUI 3.0** 的 Windows 桌面工具，用于加载/编辑 SD 卡配置、制作动画、
生成 `.espimg`、预览设备 UI、编辑触摸事件、配置监控插件和检查联调状态。

> UI 框架文件从原 `EXautool` 工程中提取（`include/`、`lib/`、`src/`、
> `third_party/`），验证可用后已删除 `EXautool`。LCUI 许可见
> `LICENSE.LCUI.TXT`。

## 结构

```
PC_Assistant/
  app/
    main.c                 LCUI 初始化/主循环
    ui.c / ui.h            界面：顶栏、左侧导航、页面与交互
    winframe.c / .h        无边框窗口、边缘缩放、最小化/关闭
    espcfg.c / .h          config.txt 的加载/保存/重置/动画与 UI 增删
    animtools.c / .h       GIF/精灵图 → PNG → .espimg，espimg → BMP 预览
    uipreview.cpp / .h     描述型 UI（sdcard/ui/*.txt）→ GDI+ 渲染 BMP
    moncfg.c / .h          PC_Monitor config.json 读写、插件 ABI v4 manifest、仿真
    esp_link.c / .h        真实测试串口：cn:esp 自动扫描/握手、ml 指令发送
  include/                 LCUI 公共头
  lib/                     LCUI 子模块（yutil/css/pandagl/ptk/ui/...）
  src/                     LCUI 核心
  third_party/             freetype / expat / miniz
  style/左边栏按钮样式.css  左侧按钮的参考样式
  CMakeLists.txt
  build.bat                配置 + 编译，并复制到 ..\test\E_Ass
  release/PC_Assistant.exe
```

## 构建 / 运行

在 **cmd.exe** 中：

```bat
cd PC_Assistant
build.bat
release\PC_Assistant.exe
```

- 使用 MinGW Makefiles；`build.bat` 执行
  `cmake -S . -B build -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release`
  与 `cmake --build build -j 8`，成功后把 exe 复制到
  `..\test\E_Ass\PC_Assistant.exe`。
- 发布目录 `test\E_Ass\`：`PC_Assistant.exe` + `sdcard\`（工作副本）+
  `pcassistant.ini`（上次选择路径）。工具始终读写本目录的 `sdcard\`。
- 产物为 Windows GUI 程序（无控制台窗口）。

## 当前界面

顶栏显示 ESP32 串口连接状态，点击可进入监控助手。可以拖动顶栏空白处移动窗口，
用边缘调整尺寸，或使用顶栏的最小化、最大化和关闭按钮。最小窗口为 920×640。

侧栏提供 **工作区、动画助手、UI 预览、触摸事件、监控助手、联调检查**。
工作区和联调检查可以直接打开。加载配置后，侧栏会启用其余工具和底部的指令编辑器。

标题栏右侧的 **切换深色 / 切换浅色** 会立即更换上位机外观。首次打开默认浅色，之后从程序目录的 `pcassistant.ini` 恢复选择。独立指令编辑器共用此设置。

### 工作区

- **加载配置**读取程序目录下的 `sdcard\config.txt`。首页显示动画、设备界面和
  已配置事件的数量，以及首个动画的第一帧。
- **打开目录**在文件资源管理器中打开这份 SD 工作副本。
- **重置配置**经确认后删除工作副本并生成基础模板。重要文件应先备份。

### 联调检查

- 检查 `sdcard\config.txt`、已加载配置引用的动画帧和 UI 描述文件，以及
  `PC_Monitor\config.json` 是否存在。单个动画超过 128 帧时显示已检查的范围。
- 显示当前串口状态及已连接的 COM 口。从该页可进入监控助手连接设备。
- 新增或补齐文件后点 **重新检查**。如果手动改了 `config.txt`，先回工作区点
  **重新加载**，再检查新的引用。

### 动画助手

顶部两个标签页：**动画预览** / **动画制作**。

#### 动画预览

- 右侧“动画列表”显示配置中的所有动画；选中项蓝色高亮，左侧画布显示首帧。
- **预览按设备 240×240 等比显示**：300px 预览框代表整块 240×240 屏，配置为
  144×163 的动画显示为 180×204，不再拉伸铺满黑框；悬停小预览同样按 240 等比缩放。
- 鼠标悬停列表项时，在鼠标**右上/右下**弹出预览框（首帧 + “动画N 名称”）：
  - 鼠标位于窗口上半区 → 框在下方，下半区 → 框在上方；
  - 优先放在鼠标右侧，窗口右边缘放不下时放左侧；
  - 始终与鼠标保持 14px 间距、限制在窗口内，不遮挡鼠标、不被边框裁切；
  - 预览框 `pointer-events:none`，不会挡住在列表上的点击/悬停。
- 调整“播放间隔”后点 **保存** 写回该动画段的 `t=`（保留原有注释与行序）。
- **删除**：二次确认后删除该动画的 `anim/<name>/` 目录和 `config.txt` 中的段。
- **播放/停止**：按当前间隔在画布上循环播放；切换选中项自动停止。
- **播放前一次性准备数据**：点击播放时把整组帧全部解码进 LCUI 图像缓存并
  持有引用，播放过程中只切换 `background-image`，不再触发磁盘/解码抖动；
  点停止、选择其它动画、切换标签页或左侧页面时释放这组引用（开发助手
  不限制内存，优先保证预览稳定）。
  - 注意：LCUI 的缓存键是 `url()` 里的路径文本。`set_bg_image()` 会把
    `\` 换成 `/`，预加载也必须用同一格式（`w_to_u8_url()`），否则缓存键
    对不上，预加载无效，快速动画（如 fly 30ms）仍会逐帧加载而“抽搐”。

#### 动画制作

- 选择 **GIF**：用 `utils/gif2img.py` 拆帧到临时目录。
- 选择 **精灵图**：选择任意一张已经切好的图片（如
  `neco_dance_1.png`），工具自动索引**同目录、同前缀、同扩展名**且后缀为
  数字的所有图片（`neco_dance_0.png` … `neco_dance_21.png`），按数字
  **升序**整组作为动画帧；标签取去掉数字后缀的前缀（`neco_dance`），
  帧尺寸自动读取，无需填写。
- 填写标签、帧间隔；**播放** 预览（整组帧循环），**清除** 重置。
- **导出**：调用 `utils/img2esp.py` 生成 `.espimg` 到
  `sdcard\anim\<标签>\`，并把新 `[anim:X]` 段追加到 `config.txt`
  （X 自动取下一个空闲编号），随后刷新动画列表。
- 标签会规范化为 ASCII 目录名；重名时提示。
- Python 使用仓库 `.venv`（已装 Pillow），调用时隐藏控制台窗口。
- 制作页预览同样按 240×240 等比：152×160 的帧显示为 190×200。

### UI预览

布局与“动画预览”一致：左侧 300×300 预览画布、右侧 **UI列表**、
底部中间 **重载 / 删除** 两个按钮。

- 进入页面不自动选中（列表保持灰色），点击右侧 `UI0 clock` 等条目才变蓝并渲染。
- 预览器解析 `sdcard/ui/*.txt` 的全部段（`[ui]`、`[rect]`、`[label]`、
  `[image]`、`[bar]`、`[arc]`、`[line]`、`[button]`），用 GDI+ 绘制到
  24 位 BMP：
  - 支持 `bg/bg_opa/border/border_w/radius/opa/hidden/align/valign/
    long/font/color/zoom/rtc`、bar/arc 的 min/max/value、arc 的
    start/end_angle 与线宽、折线 points、图片 `src`（.espimg，含 alpha）。
  - 逻辑坐标固定 240×240，按 `ui_get_actual_scale()` 渲染为 DPI 像素，
    再 1:1 显示，避免缩放模糊。
  - `rtc=1` 的 label 按当前系统时间格式化 `text`（`%H:%M:%S` 等）。
  - `[ui:X] lab=` 旧写法渲染为顶部居中文本框。
- **重载**：重新读取 `config.txt`、刷新列表并重新渲染当前 UI（外部改完
  txt 后按一下即可）。
- **删除**：二次确认后删除 `[ui:X]` 段；若描述文件只被它引用，同时删除
  `sdcard\ui\*.txt`，随后刷新列表并预览相邻项。

### 用户事件配置

左侧 300×300 画面预览（与动画/UI 预览一致），右侧是 13 个事件
（touchLU…touchRO、upSD）的 **DUBO 下拉列表**；引脚按钮在预览框
**下方独立一行**，不遮挡画面。

- 列表按 **按下(D) → 抬起(U) → 返回(B) → 结束(O)** 排列；
  可同时展开多个事件；每条指令右侧有 **删除按钮**（透明 × 图标，
  悬停变红并浮出“删除”，参照 `style/删除.css`），点击后立即移除并
  写回 `config.txt`；每个展开区底部有 **「＋ 添加指令」** 按钮
  （每事件最多 4 条）。右侧列表可用**鼠标滚轮**滚动。
- 事件文本框支持 **鼠标拖动框选、Ctrl+A 全选、Ctrl+C 复制、
  Ctrl+V 粘贴**；输入/粘贴会替换当前选区。

- **播放**：一次性准备所有事件的 `sa` 全部帧（按 `m` 生成 x/y/xy
  镜像）和 `su` 界面 BMP，完成后锁定右侧配置、启用 L/M/R；按钮变为
  “停止”，再点退出并释放。**重载** 重新读取 `[event]`；**保存** 写回。
- 按键：按住=按下（D，只执行 D）、松开=抬起（U）。B 必须等
  **已抬起 + D/U 的 back 都完成**后才执行；B 播完再 O。按下期间不会执行
  U/B/O，D 动画播完 `times` 后会继续循环不会冻结；U 的画面会顶掉 D 动画。
  画面逐帧播放，`su` 显示预渲染界面；
  逗号写法 `[su,1,1]` 会归一化。
- 左侧边栏底部的 **「指令编辑器」** 是常驻按钮（加载配置后可用），
  可从任意页面打开。

### 监控助手配置（M/R 图形化）

进入页面时自动读取 `test\E_Ass\PC_Monitor\config.json`、各插件目录下的
`<name>_config.json` 和 DLL 的 `plugin_api`（ABI v4 manifest）。
`test\E_Ass\PC_Monitor` 由根目录 `build_release.bat` 与 `test\E_Mon` 同步。

- **M 节点**：一个“模式输出”口，右侧圆形端口；节点体显示可输出的模式，
  已连接时显示 `→ 目标 R`。
- **R 节点**：按 DLL manifest 的 `inputs` 显示多个输入口（例如
  letter_rain: typing；coin_rain: watching/game），另有 `always` 常驻口。
- **连接规则**：**一个 M 只能连接一个 R；一个 R 可被多个 M 连接**。
  - 点击 M 输出口（变蓝）→ 点击 R 输入口：建立/移动该 M 的连接；
    该 M 原来的连接自动替换。
  - 一个 R 可以有多个 M 输入（例如 watching 与 game 两个 M 都连到
    coin_rain 的 watching/game 输入）。
  - 无 M 选中时点击已连接的 R 输入口：断开所有指向该 (mode,R) 的 M 连接；
    点击 `always` 口：切换该 R 的 `bindings.always`（常驻启用）。
  - 连接结果写回 `bindings`（mode → R）；PC_Monitor 2 秒内热重载。
- **拖动**：按住节点标题拖动，位置记录在 `pcassistant.ini` 的
  `[mon_layout]`；连线实时跟随。
- **全局设置**：分析周期 / 最低概率在右侧修改，点顶部「应用设置」保存；
  选中 M 后可改 `cooldown_ms`；「停用/启用此插件」写回 `enabled`。
- **分析失败沿用（M 节点）**：位于「选中节点」下方，写回 `"persist"`。
  - 开启：该 M 上次激活后本次识别失败、且没有其他 M 命中时，继续启用它
    绑定的 R，直到其他 M 激活；**箭头指令仍在模式激活时执行**（两者互不
    影响），下方仍显示指令编辑栏。
  - 关闭：分析失败按原逻辑停掉 R。
  - 切换开关不会删除已配置的指令。
- 右侧 Inspector 内容较长时支持**鼠标滚轮滚动**（分析失败沿用、行为指令、
  删除按钮都可滚到）。
- **插件运行（不是仿真）**：每个节点右上角 `>` 直接 `enable` 该插件，
  弹窗「插件运行日志」显示实时日志；**关闭日志才停止**。
  - R：立即生效。安装全局键盘钩子，把用户按键实时送入插件
    （letter_rain 打字即生成字母；coin_rain 按 tick 生成金币）。
  - M：立即生效，按 `analysis_interval_ms` 周期 `on_analyze`；当 M 的
    箭头目标模式达到 `min_probability` 时执行箭头行为指令，然后启用 R。
  - 连接 ESP32 时，运行产生的 `ml:c`/`ml:k` 会实时发送到设备；未连接
    只写日志。断开/退出时 R 的 `disable()` 会清理自己的动态组件。
- **箭头行为激活设置**：点击 M→R 的连线（高亮为橙色）后，右侧的
  “ESP32 真实测试 / 全局设置”卡片替换为「行为激活设置」：
  - 显示 `M → R (mode)` 和已有指令列表，可删除。
  - 「串口指令」：添加任意 ESP32 串口指令（可先在指令编辑器生成/复制）。
  - 「延时」：等待指定 ms 后继续。
  - 「等待串口」：等待设备返回包含指定文本的行（默认超时 2000ms）。
  - 指令按顺序执行，全部完成后才启用 R；保存在 `config.json` 的
    `behaviors` 对象（宿主忽略该字段）。
- **触摸监控**：烧录支持 `cn:touch` 的固件并连接 ESP32 后，点顶部「触摸监控」。
  面板每 250 ms 更新左、中、右电极的 GPIO、原始计数、滤波计数、开机基线、变化百分比和按下状态。
  百分比使用滤波计数，并按固件判定触摸的方向计算，细线表示按下阈值。显示值是传感器计数，单位不是 pF。
  关闭面板或离开监控助手会停止请求。
- **ESP32 真实测试**：顶部「连接ESP32」按钮用 **cn 协议自动连接**：
  先试上次/默认 COM 口，再按 COM1..COM32 扫描；每个口发送 `cn:esp`，
  收到 `bk:esp` 即连接（不要求手动输入串口）。进入页面首次会自动尝试
  上次/默认口。连接成功显示“已连接 COMx”，按钮变为「断开ESP32」。
  - 串口 115200 8N1，禁用 DTR/RTS（不触发 CH343 复位）。
  - 运行日志中会显示设备回传（`[ESP] ...`），`等待串口` 用它做匹配。

### 指令编辑器

点击侧栏底部按钮打开独立浮窗（标题栏文字或空白处均可拖动移动、右上角关闭）。

- 类型选择：动画播放 sa / LVGL 组件 ml / 显示 UI su / 资源 pl·ul /
  系统 cn / 其它 ef·sa·sr·ev；标题栏有 **后退**。
- **动画播放**：左侧 canvas 拖动动画实时显示 x/y（也可输入），选镜像
  x/y/xy、次数、stop/clean、是否 `b` 返回 → `sa:...`。
- **LVGL 组件**：文本/矩形/图片/进度条/圆弧/折线/按钮；canvas 拖动占位
  组件；编辑 num/文本/src/points/颜色/背景/宽高/字号/圆角/lv、mov
  (none/line/to + dx·dy·ms·delay·path·repeat)、自动销毁
  (none/move/定时) → `ml:c,...`。
- **显示 UI / 资源 / 系统 / 其它** 按协议选择参数生成对应指令。
- 结果页显示完整指令：**复制指令**（剪贴板）、**绑定到选中事件**
  （追加到当前事件；受固件单条 80 字符、最多 4 条限制）。

### 路径记忆

文件对话框默认打开上次选择文件的目录，记录在
`<exe目录>\pcassistant.ini`：

```ini
[paths]
last_dir=C:\Study\Project\Git\ESP_desk\anim_prj\Neco_Arc\gif
```

首次运行默认到 `anim_prj\Neco_Arc\gif`；每次选择文件后立即更新。
在对话框地址栏直接粘贴路径并回车可快速跳转。

### 窗口大小记忆

窗口尺寸变化后自动写入 `<exe目录>\pcassistant.ini` 的
`[window] width/height`（CSS/逻辑像素），下次启动恢复；默认 1000×700，
最小 920×640。拖动窗口边缘/角落缩放即可，无需再次调整。

### 样式说明

`style/左边栏按钮样式.css` 中的 `transition`、`linear-gradient`、
`letter-spacing`、`inset box-shadow` LCUI 3.0 不支持，已用等价的
`mouseover/mousedown/mouseup` 事件、纯色 hover 与普通阴影近似；
支持的圆角、内边距、字号、颜色、外阴影均已应用。

## LCUI 使用要点

- C API 构建界面：`ui_create_widget` / `ui_widget_append` /
  `ui_widget_on` / `ui_widget_set_style_string`；
- 不支持 `transition`/`transform`/`calc`/伪元素；动画用逐帧回调；
- 字体从 Windows Fonts 加载 Microsoft YaHei，中文可显示；
- 无边框窗口依赖 `WS_THICKFRAME` + `WM_NCCALCSIZE`，见 `app/winframe.c`；
- 同层部件之间移动时，LCUI 先发新部件的 `mouseover`、再发旧部件的
  `mouseout`，隐藏悬浮框要做 owner 判断，否则新预览会被旧 `mouseout` 关掉；
- 列表用普通 flex 容器（不用 scrollarea），否则视口下方条目的命中测试会失效。

## 后续

- 全量测试：串口指令回环、UI 扫描、SD 热更新与 PSRAM 检查。
- 监控助手：可继续增加每个插件的独立配置键值编辑、连接历史/撤销，
  以及把 `ml:k` 延迟到后台线程清理（当前真实测试保留画面到下一次发送）。

UI预览后续可加：编辑 txt 并保存、`scroll` 文本滚动动画、按 `su:X`
顺序模拟多界面切换。
