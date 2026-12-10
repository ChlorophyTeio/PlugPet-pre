/*
 * app/winframe.c -- 无边框主窗口
 *
 * LCUI 的 ptk 使用带标题栏的 Win32 窗口。这里在主窗口创建后改成
 * WS_POPUP | WS_THICKFRAME，并子类化窗口过程，自行处理边缘缩放；
 * 标题栏由 ui.c 里的自绘顶栏承担。
 */
#include "winframe.h"
#include "ui.h"
#include "resource.h"
#include "resource_sync.h"

#include <stdbool.h>

#ifndef GET_X_LPARAM
#define GET_X_LPARAM(lp) ((int)(short)LOWORD(lp))
#endif
#ifndef GET_Y_LPARAM
#define GET_Y_LPARAM(lp) ((int)(short)HIWORD(lp))
#endif

static HWND main_hwnd;
static WNDPROC old_wndproc;
static bool subclassed;
static HICON large_icon;
static HICON small_icon;

static BOOL CALLBACK find_lcui_window(HWND hwnd, LPARAM data)
{
        DWORD pid = 0;
        wchar_t class_name[64];

        GetWindowThreadProcessId(hwnd, &pid);
        if (pid != GetCurrentProcessId()) {
                return TRUE;
        }
        if (!GetClassNameW(hwnd, class_name, 64)) {
                return TRUE;
        }
        if (wcscmp(class_name, L"LCUI Application") == 0) {
                *(HWND *)data = hwnd;
                return FALSE;
        }
        return TRUE;
}

HWND app_window_hwnd(void)
{
        if (main_hwnd && IsWindow(main_hwnd)) {
                DWORD pid = 0;

                GetWindowThreadProcessId(main_hwnd, &pid);
                if (pid == GetCurrentProcessId()) {
                        return main_hwnd;
                }
        }
        main_hwnd = NULL;
        EnumWindows(find_lcui_window, (LPARAM)&main_hwnd);
        return main_hwnd;
}

static UINT window_dpi(HWND hwnd)
{
        UINT dpi = 96;
        typedef UINT(WINAPI * get_dpi_fn)(HWND);
        HMODULE user32 = GetModuleHandleW(L"user32.dll");

        if (user32) {
                get_dpi_fn get_dpi = (get_dpi_fn)(void *)GetProcAddress(
                    user32, "GetDpiForWindow");
                if (get_dpi) {
                        dpi = get_dpi(hwnd);
                }
        }
        if (dpi < 96) {
                dpi = 96;
        }
        return dpi;
}

static int resize_border(HWND hwnd)
{
        return (int)MulDiv(6, window_dpi(hwnd), 96);
}

int app_window_dpi(void)
{
        HWND hwnd = app_window_hwnd();

        return hwnd ? (int)window_dpi(hwnd) : 96;
}

static LRESULT CALLBACK frame_wndproc(HWND hwnd, UINT msg, WPARAM wparam,
                                      LPARAM lparam)
{
        switch (msg) {
        case WM_CLOSE:
                if (resource_sync_active()) {
                        MessageBeep(MB_ICONINFORMATION);
                        return 0;
                }
                break;
        case WM_NCCALCSIZE:
                if (wparam) {
                        return 0;
                }
                break;
        case WM_NCHITTEST: {
                POINT pt;
                RECT rc;
                int border = resize_border(hwnd);
                bool left, right, top, bottom;

                if (IsZoomed(hwnd)) border = 0;
                pt.x = GET_X_LPARAM(lparam);
                pt.y = GET_Y_LPARAM(lparam);
                GetWindowRect(hwnd, &rc);
                left = pt.x < rc.left + border;
                right = pt.x >= rc.right - border;
                top = pt.y < rc.top + border;
                bottom = pt.y >= rc.bottom - border;
                if (top && left) {
                        return HTTOPLEFT;
                }
                if (top && right) {
                        return HTTOPRIGHT;
                }
                if (bottom && left) {
                        return HTBOTTOMLEFT;
                }
                if (bottom && right) {
                        return HTBOTTOMRIGHT;
                }
                if (left) {
                        return HTLEFT;
                }
                if (right) {
                        return HTRIGHT;
                }
                if (top) {
                        return HTTOP;
                }
                if (bottom) {
                        return HTBOTTOM;
                }
                if (ScreenToClient(hwnd, &pt)) {
                        float scale = 96.0f / window_dpi(hwnd);
                        if (app_ui_titlebar_hit(pt.x * scale, pt.y * scale)) return HTCAPTION;
                }
                return HTCLIENT;
        }
        case WM_NCACTIVATE:
                return TRUE;
        case WM_GETMINMAXINFO: {
                MINMAXINFO *info = (MINMAXINFO *)lparam;
                MONITORINFO monitor = { sizeof(monitor) };
                UINT dpi = window_dpi(hwnd);

                info->ptMinTrackSize.x = MulDiv(APP_MIN_WINDOW_WIDTH, dpi, 96);
                info->ptMinTrackSize.y = MulDiv(APP_MIN_WINDOW_HEIGHT, dpi, 96);
                if (GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST),
                                    &monitor)) {
                        info->ptMaxPosition.x = monitor.rcWork.left - monitor.rcMonitor.left;
                        info->ptMaxPosition.y = monitor.rcWork.top - monitor.rcMonitor.top;
                        info->ptMaxSize.x = monitor.rcWork.right - monitor.rcWork.left;
                        info->ptMaxSize.y = monitor.rcWork.bottom - monitor.rcWork.top;
                }
                return 0;
        }
        default:
                break;
        }
        return CallWindowProcW(old_wndproc, hwnd, msg, wparam, lparam);
}

static void set_window_icons(HWND hwnd)
{
        HINSTANCE instance = GetModuleHandleW(NULL);
        const wchar_t *icon = MAKEINTRESOURCEW(IDI_PLUGPET);

        if (!large_icon) {
                large_icon = (HICON)LoadImageW(instance, icon, IMAGE_ICON,
                                              GetSystemMetrics(SM_CXICON),
                                              GetSystemMetrics(SM_CYICON), 0);
        }
        if (!small_icon) {
                small_icon = (HICON)LoadImageW(instance, icon, IMAGE_ICON,
                                              GetSystemMetrics(SM_CXSMICON),
                                              GetSystemMetrics(SM_CYSMICON), 0);
        }
        if (large_icon) SendMessageW(hwnd, WM_SETICON, ICON_BIG, (LPARAM)large_icon);
        if (small_icon) SendMessageW(hwnd, WM_SETICON, ICON_SMALL, (LPARAM)small_icon);
}

void app_window_release_icons(void)
{
        if (large_icon) DestroyIcon(large_icon);
        if (small_icon) DestroyIcon(small_icon);
        large_icon = NULL;
        small_icon = NULL;
}

void app_window_merge_titlebar(void)
{
        HWND hwnd = app_window_hwnd();
        LONG_PTR style;
        LONG_PTR ex_style;

        if (!hwnd) {
                return;
        }

        style = GetWindowLongPtrW(hwnd, GWL_STYLE);
        style &= ~(WS_CAPTION | WS_BORDER | WS_DLGFRAME | WS_OVERLAPPED);
        style |= WS_POPUP | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX |
                 WS_SYSMENU | WS_CLIPCHILDREN;
        SetWindowLongPtrW(hwnd, GWL_STYLE, style);

        ex_style = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
        ex_style |= WS_EX_APPWINDOW;
        ex_style &= ~(WS_EX_TOOLWINDOW | WS_EX_WINDOWEDGE |
                      WS_EX_CLIENTEDGE | WS_EX_DLGMODALFRAME);
        SetWindowLongPtrW(hwnd, GWL_EXSTYLE, ex_style);

        if (!subclassed) {
                old_wndproc = (WNDPROC)(void *)SetWindowLongPtrW(
                    hwnd, GWLP_WNDPROC, (LONG_PTR)frame_wndproc);
                subclassed = old_wndproc != NULL;
        }

        SetWindowPos(hwnd, NULL, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE |
                         SWP_FRAMECHANGED);
        set_window_icons(hwnd);
}

void app_window_get_client_size(int *width, int *height)
{
        HWND hwnd = app_window_hwnd();
        RECT rc;
        UINT dpi;

        if (width) {
                *width = 0;
        }
        if (height) {
                *height = 0;
        }
        if (!hwnd || !GetClientRect(hwnd, &rc)) {
                return;
        }
        dpi = window_dpi(hwnd);
        if (width) {
                *width = (int)MulDiv(rc.right - rc.left, 96, dpi);
        }
        if (height) {
                *height = (int)MulDiv(rc.bottom - rc.top, 96, dpi);
        }
}

void app_window_minimize(void)
{
        HWND hwnd = app_window_hwnd();

        if (hwnd) {
                PostMessageW(hwnd, WM_SYSCOMMAND, SC_MINIMIZE, 0);
        }
}

void app_window_toggle_maximize(void)
{
        HWND hwnd = app_window_hwnd();

        if (hwnd) {
                ShowWindow(hwnd, IsZoomed(hwnd) ? SW_RESTORE : SW_MAXIMIZE);
        }
}

void app_window_close(void)
{
        HWND hwnd = app_window_hwnd();

        if (hwnd) {
                PostMessageW(hwnd, WM_CLOSE, 0, 0);
        }
}
