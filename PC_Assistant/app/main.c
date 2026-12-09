/*
 * app/main.c -- PC_Assistant 入口（LCUI 3.0 可用性测试）
 */
#include <LCUI.h>
#include <windows.h>
#include <stdbool.h>
#include <string.h>

#include "ui.h"
#include "winframe.h"

int main(int argc, char **argv)
{
        int exit_code;
        bool editor_mode = false;

        if (argc > 1 && strcmp(argv[1], "--editor") == 0) {
                editor_mode = true;
        }

        ptk_set_instance(GetModuleHandleW(NULL));
        lcui_set_app_id(editor_mode ? "com.pcassistant.editor"
                                    : "com.pcassistant.desktop");
        lcui_init();

        app_window_merge_titlebar();
        if (editor_mode) {
                app_editor_init();
        } else {
                app_ui_init();
        }
        exit_code = lcui_run();
        app_ui_destroy();
        lcui_destroy();
        app_window_release_icons();
        return exit_code;
}
