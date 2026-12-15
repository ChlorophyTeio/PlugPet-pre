# PC_Monitor — 测试发布版

右键托盘图标，勾选「开机自启」即可随当前 Windows 用户登录启动，再次点击取消。默认关闭。移动发布目录前先取消勾选，再从新位置启用。升级前请退出旧监视器，保留配置和插件。

同时更新 `PC_Assistant.exe` 和 `PC_Monitor/PC_Monitor.exe`，在同一 Windows 会话、同一账户和相同权限下运行。先启动任意一方并连接 ESP32，再启动另一方，自动扫描优先尝试已共享的端口。上位机「设备」页显示「与 Monitor 共享」。任一方退出，另一方仍可通信。烧录或使用第三方串口工具前，请断开上位机并从托盘退出 Monitor。

每个插件独立一个目录，DLL 与 `<name>_config.json` 放在一起：

```
release/PC_Monitor/
  PC_Monitor.exe
  config.json                       分析周期/冷却/模式绑定
  M_patch/
    activity/
      m_activity.dll                打字/浏览/游戏/观影概率
      activity_config.json
    watching/
      m_watching.dll                全屏播放识别
      watching_config.json
  R_patch/
    letter_rain/
      letter_rain.dll               打字字母雨
      letter_rain_config.json
    coin_rain/
      coin_rain.dll                 金币字母雨
      coin_rain_config.json
    response/
      response.dll                  激活、延时与退出响应
      response_config.json
```

宿主优先读取 **DLL 同目录** 的 `<name>_config.json`，其次才是 `PC_Monitor.exe`
同目录（兼容旧结构）。

## 运行

```bat
cd release\PC_Monitor
PC_Monitor.exe                  :: 托盘静默常驻；右键 重载/开机自启/退出，双击显示日志窗口
PC_Monitor.exe --console        :: 保持控制台可见（调试，Ctrl+C 退出）
PC_Monitor.exe --plugin-selftest
PC_Monitor.exe --demo HELLO     :: 真机联调：注入按键
PC_Monitor.exe --demo-watch     :: 真机联调：强制全屏观影 → 金币雨
```

双击 `PC_Monitor.exe` 不会弹出控制台，只在通知区域（任务栏隐藏区）留一个与
PC_Assistant 相同的小图标。双击图标可显示黑底等宽字体的日志窗口，内容
包含从启动开始的完整日志。**点 X 只隐藏窗口，程序继续在托盘运行**；退出
必须使用右键托盘图标 →「退出」。同一时间只运行一个常驻实例。

## 行为

- 每 `analysis_interval_ms`（5s）所有 M 插件并行分析一次：
  - `activity` 报告 typing / browsing / game / watching 的概率；
  - `watching` 检查前台是否全屏，报告 watching 概率。
- 宿主取概率最高（≥ 50）的模式，启用绑定 R，然后进入该 M 的
  `cooldown_ms`（10s）冷却；冷却期间 R 继续执行。
- 当前绑定：

```json
"bindings": {
  "typing":   [ "letter_rain" ],
  "watching": [ "coin_rain" ],
  "browsing": [], "game": [], "always": []
}
```

- 打字 → Letter Rain 掉落字母；
- 全屏播放 → Coin Rain 掉落金色圆形白字金币，每颗 lv 随机 0/1；
- 金币默认 `slot_count=16`、`spawn_interval_ms=500`；屏幕卡顿时继续调大
  `spawn_interval_ms` 或调小 `slot_count`（都在 `coin_rain_config.json`）。
- 冷却后若没有新的高概率行为，当前 R 被停用并清理屏幕。

## 自检

```bat
PC_Monitor.exe --plugin-selftest
```

期望包含：

```
[plugins] M:activity ... / M:watching ... / R:letter_rain ... / R:coin_rain ...
[analysis] winner M:activity mode=typing prob=91 -> switch cooldown=10000ms
[analysis] no mode >= 50 (best -1), stop current R
[analysis] winner M:watching mode=watching prob=60 -> switch cooldown=10000ms
[plugin-selftest] M=2 R=2 bindings=2 captured=10 letter=1 coin=6 kill=3
plugin-selftest: PASS
```

## 修改

- 改 `config.json` 或插件目录内的 `*_config.json`：运行中 2 秒内自动重载；
- 改插件源码：在仓库根目录运行 `build_release.bat` 重新装配；
- 串口被 UartAssist 等占用时宿主打印 `cannot open` 并继续运行。
