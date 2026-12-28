#pragma once

#include <stdint.h>

// 一次键盘事件（宿主 -> 插件）。text 为 UTF-8，可能为空串。
struct PluginKeyInput {
    uint32_t vk;
    uint32_t scan;
    const char *text;
    int text_len;
    bool shift;
    bool ctrl;
    bool alt;
    bool win;
    bool caps;
};

// 读取 PP_Monitor.exe 同目录的 config.json（M/R + bindings），加载插件并启动
// 低频服务线程（插件 tick + 配置监视）。config_path_utf8 传 nullptr 用默认路径。
// 返回是否有插件被成功加载。
bool plugin_host_start(const char *config_path_utf8);

// 停止服务线程，disable/shutdown 并卸载所有插件。
void plugin_host_stop();

// 重新读取 config.json 并重新加载全部 M/R 插件（托盘菜单“重载”）。
// 可在任意线程调用；内部与自动热重载共用同一把锁。
void plugin_host_reload();

// 把键盘事件转发给 M 插件分析；模式命中后启用绑定的 R 插件，再把本次
// 按键转给已启用的 R 插件。可在键盘钩子回调里调用（内部串行化）。
void plugin_host_dispatch_key(const PluginKeyInput &ev);

// 框架自检：加载 config 中的 M/R 插件、模拟按键和时间推进、打印捕获的
// 串口指令，最后卸载。返回 false 表示加载失败或没有观察到 ml:c/ml:k。
bool plugin_host_selftest(const char *config_path_utf8);

// 联调辅助：强制 is_fullscreen() 返回 true（用于 --demo-watch 验证
// Watching → Coin Rain 全链路，不影响正常运行）。
void plugin_host_set_demo_fullscreen(bool on);

// 读取 config.json 顶层的 hidden_start（默认 false）。供 main.cpp 在创建
// 任何窗口之前决定“全隐藏启动”：不建托盘图标/日志窗口，并先替换旧实例。
bool plugin_host_config_hidden_start();
