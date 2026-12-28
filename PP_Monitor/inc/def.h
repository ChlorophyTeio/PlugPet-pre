#pragma once

#include <windows.h>
#include <string>

// 一次按键事件（已翻译成文本，并附带修饰键状态）。
struct KeyEvent {
    DWORD vk;
    DWORD scan;
    std::string text;
    bool shift;
    bool ctrl;
    bool alt;
    bool win;
    bool caps;
};

// 把一次按键事件翻译成要显示的 UTF-8 文本。
//   vk/scan        : 虚拟键码 / 扫描码（来自 KBDLLHOOKSTRUCT）
//   shift/ctrl/alt : 按键发生时按住的修饰键
//   win            : Win 键是否按住
//   caps           : CapsLock 是否锁定
//   layout         : 前台窗口的键盘布局（HKL）
// 返回空串表示该按键不显示（例如单独按 Shift）。
std::string key_to_text(DWORD vk, DWORD scan, bool shift, bool ctrl, bool alt,
                        bool win, bool caps, HKL layout);

// 键盘事件回调：在键盘钩子线程里调用，必须快速返回。
using KeyCallback = void (*)(const KeyEvent &ev);

// 安装 / 卸载全局低级键盘钩子（WH_KEYBOARD_LL）。cb 可为 nullptr。
bool keyboard_hook_install(KeyCallback cb);
void keyboard_hook_uninstall();
