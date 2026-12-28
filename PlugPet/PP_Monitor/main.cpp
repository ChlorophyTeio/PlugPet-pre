#include <windows.h>
#include <shellapi.h>
#include <tlhelp32.h>
#include <cerrno>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <fstream>

#include "def.h"
#include "plugin_host.h"
#include "resource.h"
#include "serial.h"

namespace {

// 托盘图标回调消息与菜单命令。
constexpr UINT kTrayMessage = WM_APP + 1;
constexpr UINT kTrayIconId = 1;
constexpr UINT kMenuReload = 0x4D01;
constexpr UINT kMenuStartup = 0x4D03;
constexpr UINT kMenuExit = 0x4D02;
constexpr wchar_t kTrayClass[] = L"PlugPetMonitorTrayWindow";

// 托盘模式下的日志窗口。真实控制台在点击 X 时无法阻止 Windows 终止
// 整个进程，所以这里用独立窗口显示日志：X 只隐藏窗口，退出仍走托盘菜单。
constexpr UINT kLogAppendMessage = WM_APP + 2;
constexpr wchar_t kLogClass[] = L"PlugPetMonitorLogWindow";
// Tray mode keeps a bounded text tail instead of laying out hidden edits.
std::wstring g_hidden_log;
constexpr int kLogMaxChars = 65536;
constexpr int kLogTrimChars = 16384;

HWND g_tray_hwnd = nullptr;
HICON g_tray_icon = nullptr;
NOTIFYICONDATAW g_tray_nid = {};
bool g_tray_icon_added = false;
UINT g_taskbar_created_msg = 0;


HWND g_log_hwnd = nullptr;
HWND g_log_edit = nullptr;
HFONT g_log_font = nullptr;
HBRUSH g_log_brush = nullptr;
HANDLE g_log_pipe = INVALID_HANDLE_VALUE;
HANDLE g_log_thread = nullptr;
bool g_log_ready = false;

struct KeyCase {
    DWORD vk;
    bool shift;
    bool ctrl;
    bool alt;
    bool win;
    bool caps;
    const char *expect;
};

// 不安装钩子的自检：只验证按键翻译逻辑（布局固定为美式键盘）。
int run_self_test()
{
    HKL us = LoadKeyboardLayoutW(L"00000409", 0);
    if (!us) {
        us = GetKeyboardLayout(0);
    }

    const KeyCase cases[] = {
        { 'A', false, false, false, false, false, "a" },
        { 'A', true,  false, false, false, false, "A" },
        { 'A', false, false, false, false, true,  "A" },
        { 'A', true,  false, false, false, true,  "a" },
        { 'A', false, true,  false, false, false, "[Ctrl+A]" },
        { 'A', false, false, true,  false, false, "[Alt+A]" },
        { 'A', false, false, false, true,  false, "[Win+A]" },
        { VK_RETURN, false, false, false, false, false, "\n" },
        { VK_BACK, false, false, false, false, false, "[Backspace]" },
        { VK_TAB, false, false, false, false, false, "[Tab]" },
        { VK_F5, false, false, false, false, false, "[F5]" },
        { VK_UP, false, false, false, false, false, "[Up]" },
        { VK_SPACE, false, false, false, false, false, " " },
        { VK_SHIFT, false, false, false, false, false, "" },
        { VK_CAPITAL, false, false, false, false, false, "[CapsLock]" },
    };

    int failed = 0;
    for (const KeyCase &c : cases) {
        DWORD scan = MapVirtualKeyExW(c.vk, MAPVK_VK_TO_VSC, us);
        std::string got = key_to_text(c.vk, scan, c.shift, c.ctrl, c.alt,
                                      c.win, c.caps, us);
        if (got != c.expect) {
            ++failed;
            std::fprintf(stderr, "FAIL vk=0x%02X got=\"%s\" expect=\"%s\"\n",
                         static_cast<unsigned>(c.vk), got.c_str(), c.expect);
        }
    }

    std::printf("selftest: %u cases, %d failed\n",
                static_cast<unsigned>(sizeof(cases) / sizeof(cases[0])), failed);
    return failed == 0 ? 0 : 1;
}

UINT g_old_output_cp = 0;
DWORD g_old_input_mode = 0;
bool g_input_mode_saved = false;
bool g_console_ready = false;
bool g_console_owned = false;

bool stdout_is_redirected()
{
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    HANDLE err = GetStdHandle(STD_ERROR_HANDLE);
    DWORD type = out != nullptr && out != INVALID_HANDLE_VALUE
                     ? GetFileType(out) : FILE_TYPE_UNKNOWN;
    DWORD etype = err != nullptr && err != INVALID_HANDLE_VALUE
                      ? GetFileType(err) : FILE_TYPE_UNKNOWN;
    return type == FILE_TYPE_PIPE || type == FILE_TYPE_DISK ||
           etype == FILE_TYPE_PIPE || etype == FILE_TYPE_DISK;
}

// 连接（或创建）一个控制台，并把 C 运行库的 stdio 重定向过去。
// attach_parent=true 用于命令行模式：优先复用启动本程序的 cmd 窗口；
// false 用于托盘模式：创建本程序自己的控制台，随后隐藏，双击图标再显示。
bool open_console(bool attach_parent)
{
    // 自检/联调输出被重定向到文件或管道时，保留继承的句柄，不要抢到控制台。
    if (attach_parent && stdout_is_redirected()) {
        g_console_ready = true;
        return true;
    }
    if (GetConsoleWindow() == nullptr) {
        if (!attach_parent || !AttachConsole(ATTACH_PARENT_PROCESS)) {
            if (!AllocConsole()) {
                return false;
            }
            g_console_owned = true;
        }
    }
    std::freopen("CONOUT$", "w", stdout);
    std::freopen("CONOUT$", "w", stderr);
    std::freopen("CONIN$", "r", stdin);
    g_console_ready = true;
    if (g_console_owned) {
        SetConsoleTitleW(L"PlugPet Monitor");
    }
    return true;
}

// 日志窗口创建失败时的兜底：用真实控制台显示（关闭它会退出程序）。
void show_console()
{
    HWND console = GetConsoleWindow();
    if (console == nullptr) {
        if (!open_console(false)) {
            return;
        }
        SetConsoleOutputCP(CP_UTF8);
        SetConsoleTitleW(L"PlugPet Monitor");
        console = GetConsoleWindow();
    }
    if (console != nullptr) {
        ShowWindow(console, IsIconic(console) ? SW_RESTORE : SW_SHOW);
        SetForegroundWindow(console);
    }
}

/* ==================== 托盘日志窗口 ==================== */

// 托盘模式下 stdout 已接到日志窗口，错误也写进日志；命令行模式写 stderr。
void print_error(const char *fmt, ...)
{
    FILE *file = g_log_ready ? stdout : stderr;
    va_list ap;
    va_start(ap, fmt);
    std::vfprintf(file, fmt, ap);
    va_end(ap);
    std::fflush(file);
}

void log_append(const wchar_t *text)
{
    if (g_log_edit == nullptr || text == nullptr) {
        return;
    }

    SCROLLINFO si = {};
    si.cbSize = sizeof(si);
    si.fMask = SIF_RANGE | SIF_POS | SIF_PAGE;
    bool at_bottom = true;
    if (GetScrollInfo(g_log_edit, SB_VERT, &si)) {
        at_bottom = si.nPos + static_cast<int>(si.nPage) >= si.nMax;
    }

    DWORD sel_start = 0;
    DWORD sel_end = 0;
    SendMessageW(g_log_edit, EM_GETSEL,
                 reinterpret_cast<WPARAM>(&sel_start),
                 reinterpret_cast<LPARAM>(&sel_end));

    int len = GetWindowTextLengthW(g_log_edit);
    SendMessageW(g_log_edit, EM_SETSEL, len, len);
    SendMessageW(g_log_edit, EM_REPLACESEL, FALSE,
                 reinterpret_cast<LPARAM>(text));

    len = GetWindowTextLengthW(g_log_edit);
    if (len > kLogMaxChars) {
        SendMessageW(g_log_edit, EM_SETSEL, 0, kLogTrimChars);
        SendMessageW(g_log_edit, EM_REPLACESEL, FALSE,
                     reinterpret_cast<LPARAM>(L""));
        at_bottom = true;
        len = GetWindowTextLengthW(g_log_edit);
    }
    if (at_bottom) {
        SendMessageW(g_log_edit, EM_SETSEL, len, len);
        SendMessageW(g_log_edit, EM_SCROLLCARET, 0, 0);
    } else {
        // 用户正在向上翻看：恢复原来的选区，不抢走阅读位置。
        SendMessageW(g_log_edit, EM_SETSEL, sel_start, sel_end);
    }
}

// 从匿名管道读取 UTF-8 日志，转换成 UTF-16 后投递给 UI 线程。
DWORD WINAPI log_reader_proc(LPVOID)
{
    std::string carry;
    char buffer[4096];
    bool prev_cr = false;

    // freopen 可能先连上来；此时 ConnectNamedPipe 返回 FALSE 且
    // GetLastError()==ERROR_PIPE_CONNECTED，仍可继续读。
    if (!ConnectNamedPipe(g_log_pipe, nullptr)) {
        if (GetLastError() != ERROR_PIPE_CONNECTED) {
            return 0;
        }
    }

    for (;;) {
        DWORD got = 0;
        if (!ReadFile(g_log_pipe, buffer, sizeof(buffer), &got, nullptr) ||
            got == 0) {
            break;
        }

        std::string data = carry;
        data.append(buffer, got);

        size_t usable = data.size();
        int wlen = 0;
        while (usable > 0) {
            wlen = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                                       data.data(), static_cast<int>(usable),
                                       nullptr, 0);
            if (wlen > 0) {
                break;
            }
            --usable;
        }
        if (wlen <= 0) {
            // 无法解码：只留末尾最多 3 字节，避免 carry 无限增长。
            if (data.size() > 3) {
                data.erase(0, data.size() - 3);
            }
            carry = data;
            continue;
        }

        std::wstring wide(static_cast<size_t>(wlen), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, data.data(),
                            static_cast<int>(usable), &wide[0], wlen);
        carry = data.substr(usable);

        std::wstring out;
        out.reserve(wide.size() + 16);
        for (wchar_t ch : wide) {
            if (ch == L'\n' && !prev_cr) {
                out.push_back(L'\r');
            }
            out.push_back(ch);
            prev_cr = (ch == L'\r');
        }
        if (out.empty()) {
            continue;
        }

        wchar_t *heap = new wchar_t[out.size() + 1];
        memcpy(heap, out.c_str(), (out.size() + 1) * sizeof(wchar_t));
        if (!PostMessageW(g_log_hwnd, kLogAppendMessage, 0,
                          reinterpret_cast<LPARAM>(heap))) {
            delete[] heap;
        }
    }
    return 0;
}

LRESULT CALLBACK log_wnd_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg) {
    case WM_SHOWWINDOW:
    case WM_SIZE:
        if ((msg == WM_SHOWWINDOW ? wParam != 0 : wParam != SIZE_MINIMIZED && IsWindowVisible(hwnd))
            && !g_hidden_log.empty()) {
            log_append(g_hidden_log.c_str());
            g_hidden_log.clear();
        }
        if (msg == WM_SHOWWINDOW) return DefWindowProcW(hwnd, msg, wParam, lParam);
        if (g_log_edit != nullptr) {
            MoveWindow(g_log_edit, 0, 0, LOWORD(lParam), HIWORD(lParam), TRUE);
        }
        return 0;
    case WM_SETFOCUS:
        if (g_log_edit != nullptr) {
            SetFocus(g_log_edit);
        }
        return 0;
    case WM_CLOSE:
        // 点击 X / Alt+F4 只隐藏窗口；退出必须走托盘右键菜单。
        ShowWindow(hwnd, SW_HIDE);
        return 0;
    case WM_SYSCOMMAND:
        // 显式拦截系统菜单的关闭项，避免落到 DefWindowProc 销毁窗口。
        if ((wParam & 0xFFF0) == SC_CLOSE) {
            ShowWindow(hwnd, SW_HIDE);
            return 0;
        }
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    case kLogAppendMessage: {
        wchar_t *text = reinterpret_cast<wchar_t *>(lParam);
        if (IsWindowVisible(hwnd) && !IsIconic(hwnd)) {
            log_append(text);
        } else {
            g_hidden_log.append(text);
            if (g_hidden_log.size() > kLogMaxChars)
                g_hidden_log.erase(0, g_hidden_log.size() - kLogMaxChars + kLogTrimChars);
        }
        delete[] text;
        return 0;
    }
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLOREDIT: {
        HDC hdc = reinterpret_cast<HDC>(wParam);
        SetTextColor(hdc, RGB(220, 220, 220));
        SetBkColor(hdc, RGB(16, 16, 16));
        return reinterpret_cast<LRESULT>(g_log_brush);
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_DESTROY:
        // 销毁日志窗口绝不结束主程序；退出只由托盘菜单触发。
        g_log_hwnd = nullptr;
        g_log_edit = nullptr;
        return 0;
    default:
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

// 用命名管道 + freopen 重新绑定 stdout：GUI 进程从资源管理器启动时
// stdout 可能未绑定（_fileno 为 -2），此时 _dup2 无法生效；freopen 能
// 重新建立 FILE 流。读线程先启动，再让 freopen 以客户端身份连上管道。
bool log_start_capture()
{
    char path[128];
    std::snprintf(path, sizeof(path), "\\\\.\\pipe\\PlugPetMonitorLog%lu",
                  static_cast<unsigned long>(GetCurrentProcessId()));

    g_log_pipe = CreateNamedPipeA(
        path, PIPE_ACCESS_INBOUND,
        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT, 1, 4096, 4096, 0,
        nullptr);
    if (g_log_pipe == INVALID_HANDLE_VALUE) {
        print_error("log capture: CreateNamedPipe failed (%lu)\n",
                    static_cast<unsigned long>(GetLastError()));
        return false;
    }

    g_log_thread = CreateThread(nullptr, 0, log_reader_proc, nullptr, 0, nullptr);
    if (g_log_thread == nullptr) {
        CloseHandle(g_log_pipe);
        g_log_pipe = INVALID_HANDLE_VALUE;
        return false;
    }

    FILE *out = std::freopen(path, "wb", stdout);
    if (out == nullptr) {
        print_error("log capture: freopen failed (errno=%d)\n", errno);
        CloseHandle(g_log_pipe);
        WaitForSingleObject(g_log_thread, 1000);
        CloseHandle(g_log_thread);
        g_log_thread = nullptr;
        g_log_pipe = INVALID_HANDLE_VALUE;
        return false;
    }

    setvbuf(stdout, nullptr, _IONBF, 0);
    g_log_ready = true;
    return true;
}

bool log_window_create(HINSTANCE instance)
{
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = log_wnd_proc;
    wc.hInstance = instance;
    wc.lpszClassName = kLogClass;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    if (!RegisterClassExW(&wc)) {
        return false;
    }

    g_log_hwnd = CreateWindowExW(0, kLogClass, L"PlugPet Monitor",
                                 WS_OVERLAPPEDWINDOW, CW_USEDEFAULT,
                                 CW_USEDEFAULT, 880, 560, nullptr, nullptr,
                                 instance, nullptr);
    if (g_log_hwnd == nullptr) {
        return false;
    }

    g_log_edit = CreateWindowExW(0, L"EDIT", L"",
                                 WS_CHILD | WS_VISIBLE | WS_VSCROLL |
                                     ES_MULTILINE | ES_READONLY |
                                     ES_AUTOVSCROLL,
                                 0, 0, 0, 0, g_log_hwnd, nullptr, instance,
                                 nullptr);
    if (g_log_edit == nullptr) {
        return false;
    }
    SendMessageW(g_log_edit, EM_SETLIMITTEXT, 0x7FFFFFFE, 0);

    HDC dc = GetDC(g_log_hwnd);
    int font_height = -MulDiv(10, GetDeviceCaps(dc, LOGPIXELSY), 72);
    ReleaseDC(g_log_hwnd, dc);
    g_log_font = CreateFontW(font_height, 0, 0, 0, FW_NORMAL, FALSE, FALSE,
                             FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                             CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                             FIXED_PITCH | FF_MODERN, L"Consolas");
    if (g_log_font != nullptr) {
        SendMessageW(g_log_edit, WM_SETFONT,
                     reinterpret_cast<WPARAM>(g_log_font), TRUE);
    }
    g_log_brush = CreateSolidBrush(RGB(16, 16, 16));

    HICON big = static_cast<HICON>(LoadImageW(
        instance, MAKEINTRESOURCEW(IDI_PLUGPET), IMAGE_ICON,
        GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_SHARED));
    HICON small = static_cast<HICON>(LoadImageW(
        instance, MAKEINTRESOURCEW(IDI_PLUGPET), IMAGE_ICON,
        GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON),
        LR_SHARED));
    if (big != nullptr) {
        SendMessageW(g_log_hwnd, WM_SETICON, ICON_BIG,
                     reinterpret_cast<LPARAM>(big));
    }
    if (small != nullptr) {
        SendMessageW(g_log_hwnd, WM_SETICON, ICON_SMALL,
                     reinterpret_cast<LPARAM>(small));
    }

    return log_start_capture();
}

void log_window_show()
{
    if (g_log_hwnd == nullptr) {
        show_console();
        return;
    }
    ShowWindow(g_log_hwnd, IsIconic(g_log_hwnd) ? SW_RESTORE : SW_SHOW);
    SetForegroundWindow(g_log_hwnd);
    if (g_log_edit != nullptr) {
        SetFocus(g_log_edit);
    }
}

void log_window_destroy()
{
    if (g_log_ready) {
        std::fflush(stdout);
        std::fclose(stdout);
        g_log_ready = false;
        if (g_log_thread != nullptr) {
            WaitForSingleObject(g_log_thread, 2000);
            CloseHandle(g_log_thread);
            g_log_thread = nullptr;
        }
        if (g_log_pipe != INVALID_HANDLE_VALUE) {
            CloseHandle(g_log_pipe);
            g_log_pipe = INVALID_HANDLE_VALUE;
        }
    } else {
        // freopen 失败时读线程还阻塞在 ConnectNamedPipe/ReadFile，
        // 先关管道让它退出。
        if (g_log_pipe != INVALID_HANDLE_VALUE) {
            CloseHandle(g_log_pipe);
            g_log_pipe = INVALID_HANDLE_VALUE;
        }
        if (g_log_thread != nullptr) {
            WaitForSingleObject(g_log_thread, 1000);
            CloseHandle(g_log_thread);
            g_log_thread = nullptr;
        }
    }
    if (g_log_hwnd != nullptr) {
        MSG msg;
        while (PeekMessageW(&msg, g_log_hwnd, kLogAppendMessage,
                            kLogAppendMessage, PM_REMOVE)) {
            delete[] reinterpret_cast<wchar_t *>(msg.lParam);
        }
        if (IsWindow(g_log_hwnd)) {
            DestroyWindow(g_log_hwnd);
        }
        g_log_hwnd = nullptr;
        g_log_edit = nullptr;
    }
    if (g_log_font != nullptr) {
        DeleteObject(g_log_font);
        g_log_font = nullptr;
    }
    if (g_log_brush != nullptr) {
        DeleteObject(g_log_brush);
        g_log_brush = nullptr;
    }
}

// 控制台的代码页和输入模式是整个窗口共享的，退出时恢复，避免影响
// 启动本程序的 cmd 窗口。
void restore_console()
{
    if (g_old_output_cp != 0) {
        SetConsoleOutputCP(g_old_output_cp);
    }
    if (g_input_mode_saved) {
        SetConsoleMode(GetStdHandle(STD_INPUT_HANDLE), g_old_input_mode);
    }
}

// 统一退出顺序：先停键盘事件，再让插件撤销设备上的残留（ml:k），
// 最后关闭串口。
void shutdown_all()
{
    keyboard_hook_uninstall();
    plugin_host_stop();
    esp32_serial_disconnect();
}

void tray_fill_nid()
{
    memset(&g_tray_nid, 0, sizeof(g_tray_nid));
    g_tray_nid.cbSize = sizeof(g_tray_nid);
    g_tray_nid.hWnd = g_tray_hwnd;
    g_tray_nid.uID = kTrayIconId;
    g_tray_nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    g_tray_nid.uCallbackMessage = kTrayMessage;
    g_tray_nid.hIcon = g_tray_icon;
    lstrcpynW(g_tray_nid.szTip, L"PlugPet 监控助手",
              ARRAYSIZE(g_tray_nid.szTip));
}

bool tray_add_icon()
{
    if (!g_tray_nid.hWnd || FindWindowW(L"PlugPetControlCenter", nullptr)) return true;
    if (g_tray_icon_added) {
        return true;
    }
    if (!Shell_NotifyIconW(NIM_ADD, &g_tray_nid)) {
        return false;
    }
    g_tray_icon_added = true;
    return true;
}

void tray_remove()
{
    if (g_tray_icon_added) {
        Shell_NotifyIconW(NIM_DELETE, &g_tray_nid);
        g_tray_icon_added = false;
    }
}

// Per-user login setting. Read it again each time the menu opens so a
// moved installation cannot silently remove another copy's registration.
constexpr wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kRunName[] = L"PlugPetMonitor";

std::wstring startup_command()
{
    wchar_t path[MAX_PATH];
    DWORD n = GetModuleFileNameW(nullptr, path, ARRAYSIZE(path));
    if (!n || n >= ARRAYSIZE(path) || n + 2 >= 260) return {};
    return L"\"" + std::wstring(path, n) + L"\"";
}

bool startup_enabled(const std::wstring &command)
{
    wchar_t value[MAX_PATH + 2] = {};
    DWORD size = sizeof(value);
    return !command.empty() &&
           RegGetValueW(HKEY_CURRENT_USER, kRunKey, kRunName,
                        RRF_RT_REG_SZ, nullptr, value, &size) == ERROR_SUCCESS &&
           _wcsicmp(command.c_str(), value) == 0;
}

void set_startup(HWND owner, const std::wstring &command, bool enable)
{
    if (command.empty()) {
        MessageBoxW(owner, L"程序路径过长或不可用，请移至较短的路径后重试。",
                    L"PlugPet", MB_OK | MB_ICONWARNING);
        return;
    }
    LSTATUS result;
    if (enable) {
        result = RegSetKeyValueW(HKEY_CURRENT_USER, kRunKey, kRunName, REG_SZ,
                                 command.c_str(), (DWORD)((command.size() + 1) * sizeof(wchar_t)));
    } else {
        if (!startup_enabled(command)) return;
        result = RegDeleteKeyValueW(HKEY_CURRENT_USER, kRunKey, kRunName);
    }
    if (result != ERROR_SUCCESS || startup_enabled(command) != enable) {
        wchar_t message[160];
        swprintf(message, ARRAYSIZE(message),
                 L"未能更新当前用户的开机自启设置。请检查系统权限（%ld）。", result);
        MessageBoxW(owner, message, L"PlugPet", MB_OK | MB_ICONWARNING);
    }
}

void show_tray_menu(HWND hwnd)
{
    POINT pt;
    GetCursorPos(&pt);
    HMENU menu = CreatePopupMenu();
    if (menu == nullptr) {
        return;
    }
    AppendMenuW(menu, MF_STRING, kMenuReload, L"重载 Monitor");
    const auto command = startup_command();
    const bool enabled = startup_enabled(command);
    AppendMenuW(menu, MF_STRING | (enabled ? MF_CHECKED : MF_UNCHECKED),
                kMenuStartup, L"开机自启");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kMenuExit, L"退出");
    SetForegroundWindow(hwnd);
    UINT cmd = TrackPopupMenu(menu,
                              TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY,
                              pt.x, pt.y, 0, hwnd, nullptr);
    DestroyMenu(menu);
    PostMessageW(hwnd, WM_NULL, 0, 0);

    if (cmd == kMenuReload) {
        plugin_host_reload();
    } else if (cmd == kMenuStartup) {
        set_startup(hwnd, command, !enabled);
    } else if (cmd == kMenuExit) {
        DestroyWindow(hwnd);
    }
}

LRESULT CALLBACK tray_wnd_proc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    if (msg == WM_APP + 10) {
        if (FindWindowW(L"PlugPetControlCenter", nullptr)) tray_remove();
        else tray_add_icon();
        return 0;
    }
    if (msg == kTrayMessage) {
        switch (LOWORD(lParam)) {
        case WM_RBUTTONUP:
        case WM_CONTEXTMENU:
            show_tray_menu(hwnd);
            break;
        case WM_LBUTTONDBLCLK:
            log_window_show();
            break;
        default:
            break;
        }
        return 0;
    }
    if (g_taskbar_created_msg != 0 && msg == g_taskbar_created_msg) {
        // Explorer 重启后托盘图标会消失，重新注册。
        g_tray_icon_added = false;
        tray_add_icon();
        return 0;
    }

    switch (msg) {
    case WM_COMMAND:
        if (LOWORD(wParam) == kMenuReload) {
            plugin_host_reload();
        } else if (LOWORD(wParam) == kMenuExit) {
            DestroyWindow(hwnd);
        }
        return 0;
    case WM_DESTROY:
        tray_remove();
        PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

// 隐藏的普通顶层窗口：不显示、不占任务栏，但能接收 TaskbarCreated 广播，
// 也是托盘菜单的弹出宿主。with_icon=false 用于全隐藏启动：只保留这个
// 隐藏窗口（接收正常退出请求），不添加通知区域图标。
bool tray_create(HINSTANCE instance, bool with_icon)
{
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = tray_wnd_proc;
    wc.hInstance = instance;
    wc.lpszClassName = kTrayClass;
    if (!RegisterClassExW(&wc)) {
        return false;
    }

    g_tray_hwnd = CreateWindowExW(0, kTrayClass, L"PlugPet Monitor",
                                  WS_OVERLAPPED, 0, 0, 0, 0,
                                  nullptr, nullptr, instance, nullptr);
    if (g_tray_hwnd == nullptr) {
        return false;
    }

    g_taskbar_created_msg = RegisterWindowMessageW(L"TaskbarCreated");
    if (!with_icon) {
        return true;
    }

    g_tray_icon = static_cast<HICON>(LoadImageW(
        instance, MAKEINTRESOURCEW(IDI_PLUGPET), IMAGE_ICON,
        GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0));
    if (g_tray_icon == nullptr) {
        g_tray_icon = LoadIconW(instance, MAKEINTRESOURCEW(IDI_PLUGPET));
    }
    if (g_tray_icon == nullptr) {
        return false;
    }

    tray_fill_nid();
    if (!tray_add_icon()) {
        return false;
    }
    return true;
}

void tray_destroy()
{
    tray_remove();
    if (g_tray_icon != nullptr) {
        DestroyIcon(g_tray_icon);
        g_tray_icon = nullptr;
    }
    if (g_tray_hwnd != nullptr) {
        if (IsWindow(g_tray_hwnd)) {
            DestroyWindow(g_tray_hwnd);
        }
        g_tray_hwnd = nullptr;
    }
}

/* ==================== 替换旧实例（全隐藏启动） ==================== */

// EnumWindows 会枚举隐藏的顶层窗口；只认本程序托盘窗口的类名。
struct FindWindowCtx {
    DWORD pid;
    HWND hwnd;
};

BOOL CALLBACK find_tray_window_cb(HWND hwnd, LPARAM param)
{
    FindWindowCtx *ctx = reinterpret_cast<FindWindowCtx *>(param);
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid != ctx->pid) {
        return TRUE;
    }
    wchar_t cls[64];
    if (GetClassNameW(hwnd, cls, ARRAYSIZE(cls)) > 0 &&
        wcscmp(cls, kTrayClass) == 0) {
        ctx->hwnd = hwnd;
        return FALSE;
    }
    return TRUE;
}

// 扫描同一可执行文件的旧实例并让位给它。先向旧的隐藏窗口发 WM_CLOSE，
// 让旧实例走完整 shutdown（插件的 disable 能清理设备上的 ml 组件）；
// 5 秒内不退出才强杀。返回结束的实例数。
int close_previous_instances()
{
    wchar_t self[MAX_PATH];
    wchar_t self_full[MAX_PATH];
    if (GetModuleFileNameW(nullptr, self, MAX_PATH) == 0 ||
        GetFullPathNameW(self, MAX_PATH, self_full, nullptr) == 0) {
        return 0;
    }
    const DWORD self_pid = GetCurrentProcessId();

    int closed = 0;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) {
        return 0;
    }
    PROCESSENTRY32W pe;
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(snap, &pe)) {
        do {
            if (pe.th32ProcessID == 0 || pe.th32ProcessID == self_pid) {
                continue;
            }
            HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION |
                                          PROCESS_TERMINATE | SYNCHRONIZE,
                                      FALSE, pe.th32ProcessID);
            if (proc == nullptr) {
                continue;
            }
            // 只结束同一个 exe 文件（含完整路径，避免误杀其它目录的 PP_Monitor.exe）。
            wchar_t path[MAX_PATH];
            DWORD len = MAX_PATH;
            if (!QueryFullProcessImageNameW(proc, 0, path, &len) ||
                _wcsicmp(path, self_full) != 0) {
                CloseHandle(proc);
                continue;
            }

            FindWindowCtx ctx = {pe.th32ProcessID, nullptr};
            EnumWindows(find_tray_window_cb, reinterpret_cast<LPARAM>(&ctx));
            if (ctx.hwnd != nullptr) {
                PostMessageW(ctx.hwnd, WM_CLOSE, 0, 0);
            }
            if (WaitForSingleObject(proc, 5000) == WAIT_TIMEOUT) {
                TerminateProcess(proc, 0);
                WaitForSingleObject(proc, 2000);
            }
            CloseHandle(proc);
            ++closed;
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    return closed;
}

BOOL WINAPI console_ctrl_handler(DWORD type)
{
    switch (type) {
    case CTRL_C_EVENT:
    case CTRL_BREAK_EVENT:
    case CTRL_CLOSE_EVENT:
    case CTRL_LOGOFF_EVENT:
    case CTRL_SHUTDOWN_EVENT:
        std::fflush(stdout);
        tray_remove();
        shutdown_all();
        restore_console();
        ExitProcess(0);
        break;
    default:
        break;
    }
    return FALSE;
}

// 本程序不读控制台输入，但输入缓冲区会一直累积未读按键；后台把它读走丢弃，
// 避免长时间运行后缓冲区填满。Ctrl+C 由系统当作事件处理，不会进缓冲区。
DWORD WINAPI drain_console_input(LPVOID)
{
    HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
    wchar_t buffer[256];
    DWORD read = 0;
    while (ReadConsoleW(input, buffer,
                        static_cast<DWORD>(sizeof(buffer) / sizeof(buffer[0])),
                        &read, nullptr) && read > 0) {
    }
    return 0;
}

// 键盘钩子 -> 插件宿主的转发。只在钩子线程里做一次浅拷贝。
void on_key_event(const KeyEvent &ev)
{
    PluginKeyInput in;
    in.vk = static_cast<uint32_t>(ev.vk);
    in.scan = static_cast<uint32_t>(ev.scan);
    in.text = ev.text.c_str();
    in.text_len = static_cast<int>(ev.text.size());
    in.shift = ev.shift;
    in.ctrl = ev.ctrl;
    in.alt = ev.alt;
    in.win = ev.win;
    in.caps = ev.caps;
    plugin_host_dispatch_key(in);
}

// --demo [word]：不装键盘钩子，直接向插件宿主注入按键（用于真机联调）。
// 流程与真实打字一致：M 识别 typing -> 启用 R -> R 发 ml:c -> 串口。
int run_key_demo(const char *word)
{
    if (word == nullptr || *word == '\0') {
        word = "HELLO";
    }
    std::printf("[demo] word: %s\n", word);
    if (!esp32_serial_connect()) {
        std::puts("[demo] warning: no ESP32; commands will be dropped.");
    }
    plugin_host_start(nullptr);
    Sleep(200);

    /* 新模型是每 5s 分析一次：持续输入 12 轮，约 5s 后分析命中 typing
     * 并启用 letter_rain，后续轮次的按键才会生成字母。 */
    for (int round = 0; round < 12; round++) {
        std::printf("[demo] round %d: %s\n", round + 1, word);
        std::fflush(stdout);
        for (const char *p = word; *p != '\0'; p++) {
            if (*p == ' ' || *p == '\t') {
                Sleep(120);
                continue;
            }
            PluginKeyInput in;
            memset(&in, 0, sizeof(in));
            in.vk = static_cast<uint32_t>(static_cast<unsigned char>(*p));
            in.text = p;
            in.text_len = 1;
            plugin_host_dispatch_key(in);
            Sleep(120);
        }
        Sleep(120);
    }

    Sleep(5000);                    /* 等字母落下、冷却/清理 */
    plugin_host_stop();
    esp32_serial_disconnect();
    std::puts("[demo] done");
    return 0;
}

// --demo-watch：强制全屏观影模式 12 秒，验证 Watching -> Coin Rain 真机链路。
int run_demo_watch()
{
    std::puts("[demo-watch] forcing fullscreen watching mode for 12s");
    plugin_host_set_demo_fullscreen(true);
    if (!esp32_serial_connect()) {
        std::puts("[demo-watch] warning: no ESP32; commands will be dropped.");
    }
    plugin_host_start(nullptr);
    Sleep(12000);
    plugin_host_stop();
    esp32_serial_disconnect();
    plugin_host_set_demo_fullscreen(false);
    std::puts("[demo-watch] done");
    return 0;
}

void print_banner(bool tray_mode, bool hidden_ui)
{
    std::puts("================================================================");
    std::puts(" PP_Monitor - ESP32 host (M/R plugin framework)");
    std::puts(" Type in any window; keystrokes are shown here and passed to");
    std::puts(" M plugins for analysis; recognized modes enable R plugins");
    std::puts(" bound in config.json next to PP_Monitor.exe.");
    std::puts(" Plugin config changes are reloaded automatically within 2s.");
    std::puts(" Serial: probes COM ports with \"cn:esp\", binds \"bk:esp\".");
    std::puts(" Resident mode - idle CPU is near zero.");
    if (hidden_ui) {
        std::puts(" Hidden start (hidden_start=true): no tray icon, no window.");
        std::puts(" Stop it from Task Manager to quit.");
    } else if (tray_mode) {
        std::puts(" The tray icon stays in the notification area.");
        std::puts(" Right-click the tray icon: Reload / Exit.");
        std::puts(" Double-click the tray icon to show this log window.");
        std::puts(" Clicking X hides this window; use the tray menu to quit.");
    } else {
        std::puts(" The console stays visible; press Ctrl+C to quit.");
    }
    std::puts("================================================================");
    std::puts("");
    std::fflush(stdout);
}

void print_usage()
{
    std::puts("Usage: PP_Monitor.exe [--console | --selftest | --plugin-selftest |");
    std::puts("                 --demo [WORD] | --demo-watch | --help]");
    std::puts("  (no option)  Resident in the notification area. Right-click the");
    std::puts("               icon for Reload / Exit; double-click it to show the");
    std::puts("               log window.");
    std::puts("               With top-level \"hidden_start\": true in config.json,");
    std::puts("               run fully hidden (no tray icon, replaces an older");
    std::puts("               instance; stop it from Task Manager).");
    std::puts("  --console    Resident mode with a visible console (Ctrl+C quits).");
}

// 托盘常驻模式。console_mode=false 时使用隐藏的日志窗口，只留托盘图标。
// hidden_start=true 时进入“全隐藏启动”：先替换旧实例，不建日志窗口，
// 也不添加托盘图标（任务栏隐藏区看不到，只能从任务管理器结束）。
int run_resident(bool console_mode, bool hidden_start)
{
    const bool hidden_ui = hidden_start && !console_mode;

    if (hidden_ui) {
        // 先扫旧实例并让位：正常情况下旧实例收到 WM_CLOSE 后自行退出，
        // 释放下面同名的单实例互斥体。
        const int closed = close_previous_instances();
        if (closed > 0) {
            wchar_t note[128];
            swprintf(note, ARRAYSIZE(note),
                     L"[resident] replaced %d previous instance(s)\n", closed);
            OutputDebugStringW(note);
        }
    }

    HANDLE instance_mutex =
        CreateMutexW(nullptr, FALSE, L"Local\\PlugPetMonitorResident");
    if (instance_mutex != nullptr && GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(instance_mutex);
        return 0;
    }

    if (!console_mode && !hidden_ui) {
        // 独立日志窗口：启动时隐藏，日志从第一条开始保留；点 X 只隐藏。
        log_window_create(GetModuleHandleW(nullptr));
    }

    const bool output_ready = g_console_ready || g_log_ready;

    if (!tray_create(GetModuleHandleW(nullptr), !hidden_ui)) {
        if (output_ready) {
            print_error("[tray] failed to create the tray icon\n");
        } else if (hidden_ui) {
            OutputDebugStringW(L"[tray] failed to create the hidden window\n");
        } else {
            MessageBoxW(nullptr,
                        L"Failed to create the notification-area icon.",
                        L"PlugPet Monitor", MB_ICONERROR);
        }
        log_window_destroy();
        if (instance_mutex != nullptr) {
            CloseHandle(instance_mutex);
        }
        return 1;
    }

    // --console 调试模式：关闭控制台输入回显和行输入，Ctrl+C 仍可结束程序。
    if (console_mode && g_console_ready) {
        HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
        DWORD mode = 0;
        if (GetConsoleMode(input, &mode)) {
            g_old_input_mode = mode;
            g_input_mode_saved = true;
            SetConsoleMode(input, ENABLE_EXTENDED_FLAGS | ENABLE_PROCESSED_INPUT);
            HANDLE drain =
                CreateThread(nullptr, 0, drain_console_input, nullptr, 0, nullptr);
            if (drain) {
                CloseHandle(drain);
            }
        }
        SetConsoleCtrlHandler(console_ctrl_handler, TRUE);
    }

    print_banner(!console_mode, hidden_ui);

    if (!esp32_serial_connect()) {
        std::puts("[serial] warning: no ESP32 bound; plugins still run.");
    }
    std::puts("");
    std::fflush(stdout);

    plugin_host_start(nullptr);

    if (!keyboard_hook_install(on_key_event)) {
        DWORD err = GetLastError();
        if (output_ready) {
            print_error("SetWindowsHookEx(WH_KEYBOARD_LL) failed: %lu\n",
                        static_cast<unsigned long>(err));
        } else {
            wchar_t text[160];
            swprintf(text, ARRAYSIZE(text),
                     L"SetWindowsHookEx failed: %lu",
                     static_cast<unsigned long>(err));
            // 全隐藏启动不能弹窗暴露界面，只写调试输出。
            if (hidden_ui) {
                OutputDebugStringW(text);
                OutputDebugStringW(L"\n");
            } else {
                MessageBoxW(nullptr, text, L"PlugPet Monitor", MB_ICONERROR);
            }
        }
        shutdown_all();
        log_window_destroy();
        tray_destroy();
        restore_console();
        if (instance_mutex != nullptr) {
            CloseHandle(instance_mutex);
        }
        return 1;
    }

    MSG msg;
    BOOL ret;
    while ((ret = GetMessageW(&msg, nullptr, 0, 0)) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    shutdown_all();
    log_window_destroy();
    tray_destroy();
    restore_console();
    if (instance_mutex != nullptr) {
        CloseHandle(instance_mutex);
    }
    return ret < 0 ? 1 : 0;
}

} // namespace

int main(int argc, char **argv)
{
    // 命令行模式（自检/联调/显式 --console）复用启动它的 cmd 窗口；
    // 没有参数时进入托盘模式，不创建可见控制台。
    if (argc > 1) {
        open_console(true);
        g_old_output_cp = GetConsoleOutputCP();
        SetConsoleOutputCP(CP_UTF8);
    }

    if (argc > 1 && std::strcmp(argv[1], "--selftest") == 0) {
        return run_self_test();
    }
    if (argc > 1 && std::strcmp(argv[1], "--demo") == 0) {
        return run_key_demo(argc > 2 ? argv[2] : nullptr);
    }
    if (argc > 1 && std::strcmp(argv[1], "--demo-watch") == 0) {
        return run_demo_watch();
    }
    if (argc > 1 && std::strcmp(argv[1], "--plugin-selftest") == 0) {
        bool ok = plugin_host_selftest(nullptr);
        std::printf("plugin-selftest: %s\n", ok ? "PASS" : "FAIL");
        return ok ? 0 : 1;
    }

    bool console_mode = false;
    if (argc > 1) {
        if (std::strcmp(argv[1], "--console") == 0) {
            console_mode = true;
        } else if (std::strcmp(argv[1], "--help") == 0 ||
                   std::strcmp(argv[1], "/?") == 0) {
            print_usage();
            return 0;
        } else {
            std::fprintf(stderr, "Unknown option: %s\n", argv[1]);
            print_usage();
            return 2;
        }
    }

    // 无参数启动时按 config.json 顶层的 hidden_start 决定是否全隐藏运行。
    bool hidden_start = false;
    if (argc == 1) {
        hidden_start = !FindWindowW(L"PlugPetControlCenter", nullptr) && plugin_host_config_hidden_start();
    }
    return run_resident(console_mode, hidden_start);
}

// -mwindows（GUI 子系统）的入口；CRT 已装好 __argc/__argv，转交 main。
int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int)
{
    return main(__argc, __argv);
}
