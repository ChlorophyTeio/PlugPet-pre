#include "def.h"

#include <cstdio>
#include <cstring>

namespace {

HHOOK g_hook = nullptr;
KeyCallback g_callback = nullptr;

// 单独的修饰键不产生文本，直接忽略，避免刷屏。
bool is_modifier(DWORD vk)
{
    switch (vk) {
    case VK_SHIFT:
    case VK_LSHIFT:
    case VK_RSHIFT:
    case VK_CONTROL:
    case VK_LCONTROL:
    case VK_RCONTROL:
    case VK_MENU:
    case VK_LMENU:
    case VK_RMENU:
    case VK_LWIN:
    case VK_RWIN:
        return true;
    default:
        return false;
    }
}

// 非字符按键的名字；没有名字（也就是会产生字符）时返回 nullptr。
const char *special_name(DWORD vk)
{
    switch (vk) {
    case VK_RETURN: return "Enter";
    case VK_BACK: return "Backspace";
    case VK_TAB: return "Tab";
    case VK_ESCAPE: return "Esc";
    case VK_UP: return "Up";
    case VK_DOWN: return "Down";
    case VK_LEFT: return "Left";
    case VK_RIGHT: return "Right";
    case VK_HOME: return "Home";
    case VK_END: return "End";
    case VK_PRIOR: return "PageUp";
    case VK_NEXT: return "PageDown";
    case VK_INSERT: return "Insert";
    case VK_DELETE: return "Delete";
    case VK_CAPITAL: return "CapsLock";
    case VK_NUMLOCK: return "NumLock";
    case VK_SCROLL: return "ScrollLock";
    case VK_SNAPSHOT: return "PrintScreen";
    case VK_PAUSE: return "Pause";
    case VK_APPS: return "Menu";
    case VK_SLEEP: return "Sleep";
    case VK_MEDIA_PLAY_PAUSE: return "PlayPause";
    case VK_MEDIA_STOP: return "MediaStop";
    case VK_MEDIA_NEXT_TRACK: return "NextTrack";
    case VK_MEDIA_PREV_TRACK: return "PrevTrack";
    case VK_VOLUME_MUTE: return "VolumeMute";
    case VK_VOLUME_DOWN: return "VolumeDown";
    case VK_VOLUME_UP: return "VolumeUp";
    default: break;
    }

    if (vk >= VK_F1 && vk <= VK_F24) {
        static char name[8];
        std::snprintf(name, sizeof(name), "F%u", static_cast<unsigned>(vk - VK_F1 + 1));
        return name;
    }
    return nullptr;
}

// 组合键里用的简短名字：字母 / 数字 / 功能键 / 特殊键。
std::string key_label(DWORD vk)
{
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) {
        return std::string(1, static_cast<char>(vk));
    }
    if (vk == VK_SPACE) {
        return "Space";
    }
    if (const char *name = special_name(vk)) {
        return name;
    }
    return std::string();
}

std::string wide_to_utf8(const wchar_t *text, int len)
{
    if (len <= 0) {
        return std::string();
    }
    int need = WideCharToMultiByte(CP_UTF8, 0, text, len, nullptr, 0, nullptr, nullptr);
    if (need <= 0) {
        return std::string();
    }
    std::string out(static_cast<size_t>(need), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text, len, &out[0], need, nullptr, nullptr);
    return out;
}

void write_now(const std::string &text)
{
    if (text.empty()) {
        return;
    }
    std::fwrite(text.data(), 1, text.size(), stdout);
    std::fflush(stdout);
}

LRESULT CALLBACK keyboard_proc(int code, WPARAM wparam, LPARAM lparam)
{
    if (code == HC_ACTION && (wparam == WM_KEYDOWN || wparam == WM_SYSKEYDOWN)) {
        const auto *kb = reinterpret_cast<const KBDLLHOOKSTRUCT *>(lparam);

        const bool shift = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
        const bool ctrl  = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
        const bool alt   = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
        const bool win   = ((GetAsyncKeyState(VK_LWIN) | GetAsyncKeyState(VK_RWIN)) & 0x8000) != 0;
        const bool caps  = (GetAsyncKeyState(VK_CAPITAL) & 0x0001) != 0;

        // 用前台窗口的键盘布局翻译字符（中文/英文布局下字母相同，
        // 但德语等布局的符号不同）。
        HWND foreground = GetForegroundWindow();
        DWORD thread_id = foreground ? GetWindowThreadProcessId(foreground, nullptr) : 0;
        HKL layout = GetKeyboardLayout(thread_id);

        std::string text = key_to_text(kb->vkCode, kb->scanCode, shift, ctrl, alt,
                                       win, caps, layout);
        write_now(text);

        // 转发给插件宿主（Letter Rain 等插件只处理字母/数字）。
        // 回调必须快速返回，这里只做一次固定结构体构造。
        if (g_callback != nullptr) {
            KeyEvent ev;
            ev.vk = kb->vkCode;
            ev.scan = kb->scanCode;
            ev.text = text;
            ev.shift = shift;
            ev.ctrl = ctrl;
            ev.alt = alt;
            ev.win = win;
            ev.caps = caps;
            g_callback(ev);
        }
    }

    return CallNextHookEx(g_hook, code, wparam, lparam);
}

} // namespace

std::string key_to_text(DWORD vk, DWORD scan, bool shift, bool ctrl, bool alt,
                        bool win, bool caps, HKL layout)
{
    if (is_modifier(vk)) {
        return std::string();
    }

    // Ctrl+Alt 视为 AltGr，交给下面的字符转换；其余 Ctrl/Alt/Win 组合键
    // 不产生普通字符，显示成 [Ctrl+C] 这样的标签。Win 键优先。
    const bool altgr = ctrl && alt;
    if (win || (!altgr && (ctrl || alt))) {
        std::string label = key_label(vk);
        if (label.empty()) {
            return std::string();
        }
        const char *prefix = win ? "Win" : (ctrl ? "Ctrl" : "Alt");
        std::string out = "[";
        out += prefix;
        out += "+";
        out += label;
        out += "]";
        return out;
    }

    // 回车直接换行；退格 / Tab / Esc 用标签，避免控制字符扰乱终端。
    switch (vk) {
    case VK_RETURN: return std::string("\n");
    case VK_BACK: return std::string("[Backspace]");
    case VK_TAB: return std::string("[Tab]");
    case VK_ESCAPE: return std::string("[Esc]");
    default: break;
    }

    if (const char *name = special_name(vk)) {
        return std::string("[") + name + "]";
    }

    // 普通字符：交给系统按当前键盘布局 + 修饰键状态翻译。
    BYTE state[256] = {};
    if (shift) {
        state[VK_SHIFT] = 0x80;
    }
    if (caps) {
        state[VK_CAPITAL] = 0x01;
    }
    if (altgr) {
        state[VK_CONTROL] = 0x80;
        state[VK_MENU] = 0x80;
    }

    wchar_t buffer[8] = {};
    int len = ToUnicodeEx(vk, scan, state, buffer,
                          static_cast<int>(sizeof(buffer) / sizeof(buffer[0])), 0, layout);
    if (len <= 0) {
        // -1：死键（只按下重音符，还没组成字符）
        //  0：该键在当前布局下没有字符
        return std::string();
    }
    return wide_to_utf8(buffer, len);
}

bool keyboard_hook_install(KeyCallback cb)
{
    g_callback = cb;
    if (g_hook) {
        return true;
    }
    g_hook = SetWindowsHookExW(WH_KEYBOARD_LL, keyboard_proc, GetModuleHandleW(nullptr), 0);
    return g_hook != nullptr;
}

void keyboard_hook_uninstall()
{
    if (g_hook) {
        UnhookWindowsHookEx(g_hook);
        g_hook = nullptr;
    }
    g_callback = nullptr;
}
