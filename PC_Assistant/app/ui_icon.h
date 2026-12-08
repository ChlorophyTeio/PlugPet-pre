#ifndef PC_ASSISTANT_UI_ICON_H
#define PC_ASSISTANT_UI_ICON_H

#include <ui.h>

typedef enum {
        ICON_WORKSPACE,
        ICON_ANIMATION,
        ICON_SCREEN,
        ICON_TOUCH,
        ICON_MONITOR,
        ICON_CHECK,
        ICON_TERMINAL,
        ICON_SUN,
        ICON_MOON,
        ICON_PET,
        ICON_MINIMIZE,
        ICON_MAXIMIZE,
        ICON_RESTORE,
        ICON_CLOSE
} app_icon_t;

void app_icons_init(void);
ui_widget_t *app_icon_create(app_icon_t icon, int size);
void app_icon_set(ui_widget_t *widget, app_icon_t icon);

#endif
