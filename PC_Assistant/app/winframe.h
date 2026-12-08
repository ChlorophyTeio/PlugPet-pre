/*
 * app/winframe.h -- 主窗口边框控制
 */
#ifndef PCASSIST_WINFRAME_H
#define PCASSIST_WINFRAME_H

#include <windows.h>

HWND app_window_hwnd(void);
void app_window_merge_titlebar(void);
void app_window_get_client_size(int *width, int *height);
int app_window_dpi(void);
void app_window_begin_drag(void);
void app_window_minimize(void);
void app_window_toggle_maximize(void);
void app_window_close(void);

#endif /* PCASSIST_WINFRAME_H */
