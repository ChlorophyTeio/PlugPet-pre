/* PC_Assistant shell, workspace and editing tools. */
#include "ui.h"

#include <LCUI.h>
#include <windows.h>
#include <shellapi.h>

#include <limits.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <wctype.h>

#include "animtools.h"
#include "esp_link.h"
#include "espcfg.h"
#include "moncfg.h"
#include "ui_icon.h"
#include "ui_theme.h"
#include "uipreview.h"
#include "winframe.h"

#define NAV_COUNT 6
#define MAKE_PREVIEW_SIZE 264
#define MAKE_PREVIEW_CSS_SIZE "264px"
#define MAX_FRAMES ANIMTOOLS_MAX_FRAMES

enum {
        PAGE_LOAD = 0,
        PAGE_ANIM,
        PAGE_UI,
        PAGE_RES,
        PAGE_MON,
        PAGE_TEST,
};

typedef struct nav_item {
        ui_widget_t *btn;
        ui_widget_t *label;
        ui_widget_t *icon;
        ui_widget_t *marker;
} nav_item_t;

typedef struct action_btn {
        ui_widget_t *btn;
        ui_widget_t *label;
        const char *base;
        const char *hover;
        const char *press;
} action_btn_t;

/* 开关型按钮（连接ESP32 / 插件启停 / 分析失败沿用）：
 * 参照 style/按钮切换样式.css，用轨道 + 白色滑块模拟推子。 */
typedef struct toggle_btn {
        ui_widget_t *track;
        ui_widget_t *knob;
        bool on;
} toggle_btn_t;

static const char *NAV_TEXT[NAV_COUNT] = {
    "工作区", "动画助手", "UI 预览", "触摸事件", "监控助手", "联调检查",
};

static const app_icon_t NAV_ICONS[NAV_COUNT] = {
    [PAGE_LOAD] = ICON_WORKSPACE,
    [PAGE_ANIM] = ICON_ANIMATION,
    [PAGE_UI] = ICON_SCREEN,
    [PAGE_RES] = ICON_TOUCH,
    [PAGE_MON] = ICON_MONITOR,
    [PAGE_TEST] = ICON_CHECK,
};

enum {
        CHECK_CONFIG,
        CHECK_ANIM,
        CHECK_UI,
        CHECK_MONITOR,
        CHECK_SERIAL,
        CHECK_COUNT,
};

typedef struct touch_card {
        ui_widget_t *name;
        ui_widget_t *badge;
        ui_widget_t *state;
        ui_widget_t *counts;
        ui_widget_t *delta;
        ui_widget_t *level;
} touch_card_t;

typedef struct check_row {
        ui_widget_t *badge;
        ui_widget_t *state;
        ui_widget_t *detail;
} check_row_t;

static wchar_t g_exe_dir[MAX_PATH];
static wchar_t g_sdcard[MAX_PATH];
static wchar_t g_preview_dir[MAX_PATH];
static bool g_ready;
static int g_active_page;
static ui_widget_t *g_pages[NAV_COUNT];
static ui_widget_t *g_frame;
static ui_widget_t *g_theme_label;
static ui_widget_t *g_theme_icon;
static bool g_dark_theme;
static wchar_t g_settings_path[MAX_PATH + 32];
static nav_item_t g_nav[NAV_COUNT];
static ui_widget_t *g_load_status;
static ui_widget_t *g_load_button_label;
static ui_widget_t *g_workspace_counts[3];
static ui_widget_t *g_workspace_screen;
static ui_widget_t *g_workspace_screen_label;
static wchar_t g_workspace_bmp[MAX_PATH];
static ui_widget_t *g_connection_dot;
static ui_widget_t *g_connection_label;
static check_row_t g_checks[CHECK_COUNT];
static ui_widget_t *g_check_next_label;
static bool g_load_attempted;
static ui_widget_t *g_win_max_icon;
static bool g_win_maximized;

static action_btn_t g_actions[48];
static int g_action_count;

/* 常驻开关（页面只建一次，如连接ESP32）与 Inspector 开关分开池子。 */
static toggle_btn_t g_toggles[8];
static int g_toggle_count;
static toggle_btn_t g_mon_toggles[8];
static int g_mon_toggle_count;

/* 动画预览 */
static ui_widget_t *g_anim_page;
static ui_widget_t *g_anim_preview_page;
static ui_widget_t *g_anim_make_page;
static ui_widget_t *g_tab_btns[2];
static ui_widget_t *g_tab_labels[2];
static int g_anim_tab;
static int g_tab_hover = -1;
static ui_widget_t *g_preview_canvas;
static ui_widget_t *g_anim_label_value;
static ui_widget_t *g_anim_size_value;
static ui_widget_t *g_anim_interval_input;
static ui_widget_t *g_anim_status;
static ui_widget_t *g_anim_play_btn;
static ui_widget_t *g_anim_play_label;
static ui_widget_t *g_anim_items[ESPCFG_MAX_ANIMS];
static ui_widget_t *g_anim_item_radios[ESPCFG_MAX_ANIMS];
static ui_widget_t *g_anim_item_dots[ESPCFG_MAX_ANIMS];
static ui_widget_t *g_anim_item_labels[ESPCFG_MAX_ANIMS];
static ui_widget_t *g_anim_list_empty;
static ui_widget_t *g_tooltip;
static ui_widget_t *g_tooltip_img;
static ui_widget_t *g_tooltip_label;
static bool g_tooltip_visible;
static int g_tooltip_owner = -1;
static int g_sel_arr = -1;
static int g_sel_index = -1;
static wchar_t g_anim_bmps[MAX_FRAMES][MAX_PATH];
static int g_anim_bmp_count;

/* 动画制作 */
static ui_widget_t *g_make_canvas;
static ui_widget_t *g_make_name_input;
static ui_widget_t *g_make_size_input;
static ui_widget_t *g_make_interval_input;
static ui_widget_t *g_make_frames_value;
static ui_widget_t *g_make_status;
static ui_widget_t *g_make_play_btn;
static ui_widget_t *g_make_play_label;
static wchar_t g_make_bmps[MAX_FRAMES][MAX_PATH];
static int g_make_bmp_count;
static anim_build_t g_build;
static bool g_build_valid;

/* 播放状态（预览/制作共用） */
static ui_widget_t *g_play_canvas;
static wchar_t (*g_play_bmps)[MAX_PATH];
static int g_play_count;
static int g_play_frame;
static int g_play_interval = 100;
static uint64_t g_play_last;
static bool g_playing;
static int g_play_img_w;
static int g_play_img_h;
static int g_play_box = 300;
/* 点击播放时把整组预览图强制解码并持有引用，播放期间只切换图像；
 * 停止/切换动画/切换页面时释放。开发助手不做内存限制。 */
static ui_image_t *g_hold_images[MAX_FRAMES];
static int g_hold_count;
static int g_frame_req = -1;
static unsigned g_bmp_seq;

/* UI 预览 */
static ui_widget_t *g_ui_canvas;
static ui_widget_t *g_ui_name_value;
static ui_widget_t *g_ui_file_value;
static ui_widget_t *g_ui_status;
static ui_widget_t *g_ui_items[ESPCFG_MAX_UIS];
static ui_widget_t *g_ui_item_radios[ESPCFG_MAX_UIS];
static ui_widget_t *g_ui_item_dots[ESPCFG_MAX_UIS];
static ui_widget_t *g_ui_item_labels[ESPCFG_MAX_UIS];
static int g_ui_sel = -1;
static int g_ui_sel_index = -1;
static unsigned g_ui_seq;

/* 用户事件配置 */
static ui_widget_t *g_event_items[ESPCFG_EVENT_COUNT];
static ui_widget_t *g_event_value_labels[ESPCFG_EVENT_COUNT];
static ui_widget_t *g_event_bodies[ESPCFG_EVENT_COUNT];
static ui_widget_t *g_event_inputs[ESPCFG_EVENT_COUNT][4];
static int g_event_input_count[ESPCFG_EVENT_COUNT];
static ui_widget_t *g_event_canvas;
static ui_widget_t *g_event_preview;
static ui_widget_t *g_event_status;
static ui_widget_t *g_event_list_view;
static ui_widget_t *g_event_list_content;
static ui_widget_t *g_event_add_rows[ESPCFG_EVENT_COUNT];
static ui_widget_t *g_event_add_btns[ESPCFG_EVENT_COUNT];
static bool g_event_open[ESPCFG_EVENT_COUNT];
static void refresh_event_list(void);
static float g_event_scroll;
static int g_event_sel = -1;
static int g_pin_pressed = -1;
static int g_ev_pending_pin = -1;
static int g_ev_pending_stage;
static uint64_t g_ev_pending_time;
static uint64_t g_last_frame_time;
static wchar_t g_ev_bmps[MAX_FRAMES][MAX_PATH];
static int g_ev_bmp_count;
static unsigned g_ev_bmp_seq;
static char g_ev_cur_class[8];
static int g_ev_cur_num = -1;
static bool g_event_play_mode;

typedef struct ev_prep {
        int kind; /* 0 none / 1 anim / 2 ui */
        int w, h, t, times, mirror;
        int stop_f, clean_f, back;
        int count;
        wchar_t bmps[MAX_FRAMES][MAX_PATH];
        ui_image_t *imgs[MAX_FRAMES];
} ev_prep_t;

static ev_prep_t g_ev_prep[ESPCFG_EVENT_COUNT];
static ui_widget_t *g_pin_btns[3];
static ui_widget_t *g_pin_labels[3];
static ui_widget_t *g_event_play_label;

static bool g_ev_playing;
static int g_ev_frame;
static uint64_t g_ev_last;
static int g_ev_interval = 100;
static int g_ev_iw = 80;
static int g_ev_ih = 80;
static int g_ev_play_ev = -1;
static int g_ev_play_frame;
static int g_ev_play_played;
static int g_ev_play_total;
static uint64_t g_ev_play_last;
static int g_ev_play_owner;
static int g_pin_state;          /* 0 idle / 1 pressed(D) / 2 released(U) / 3 B */
static int g_play_pin;
static bool g_pin_d_back;        /* D 的 sa 带 back，尚未播完 */
static bool g_pin_u_back;        /* U 的 sa 带 back，尚未播完 */
static bool g_pin_u_seen;        /* 本轮已抬起 */
static ui_widget_t *g_sidebar_editor_btn;
static ui_widget_t *g_sidebar_editor_label;
static ui_widget_t *g_sidebar_editor_icon;

/* 指令编辑器浮窗 */
enum {
        ED_K_SA = 0,
        ED_K_ML,
        ED_K_SU,
        ED_K_RES,
        ED_K_CN,
        ED_K_MISC,
};

enum {
        ED_STEP_KIND = 0,
        ED_STEP_PARAMS,
        ED_STEP_RESULT,
};

static ptk_window_t *g_ed_window;
static WNDPROC g_ed_old_proc;
static ui_widget_t *g_ed_root;
static ui_widget_t *g_ed_backdrop;
static ui_widget_t *g_ed_win;
static ui_widget_t *g_ed_body;
static ui_widget_t *g_ed_status;
static ui_widget_t *g_ed_back_btn;
static bool g_ed_open;
static bool g_editor_standalone;
static int g_ed_step = ED_STEP_KIND;
static int g_ed_kind = ED_K_SA;
static char g_ed_cmd[512];
static ui_widget_t *g_ed_canvas;
static ui_widget_t *g_ed_res;
static ui_widget_t *g_ed_coord;
static bool g_ed_drag;
static float g_ed_drag_dx;
static float g_ed_drag_dy;
static ui_widget_t *g_ed_res_text;
static float g_ed_win_left = 70;
static float g_ed_win_top = 40;
static int g_ed_win_x = 320;
static int g_ed_win_y = 160;
static bool g_ed_rebuild_pending;
static bool g_ed_win_drag;
static float g_ed_win_dx, g_ed_win_dy;
static POINT g_ed_drag_cursor;
static int g_ed_drag_x, g_ed_drag_y;

/* sa 参数 */
static int g_ed_sa_anim;
static int g_ed_x, g_ed_y;
static int g_ed_mirror;
static char g_ed_times[16] = "0";
static char g_ed_stop[16] = "";
static char g_ed_clean[16] = "";
static int g_ed_back;
static unsigned g_ed_bmp_seq;

/* ml 参数 */
static int g_ed_ml_num;
static int g_ed_ml_kind;
static char g_ed_ml_text[64] = "HELLO";
static char g_ed_ml_color[16] = "FFFFFF";
static char g_ed_ml_bg[16] = "2D6CDF";
static char g_ed_ml_src[160] = "anim/neco_idle/neco_idle_0.espimg";
static char g_ed_ml_points[96] = "0,0;60,0;60,34";
static int g_ed_ml_w = 120, g_ed_ml_h = 32, g_ed_ml_font = 20;
static int g_ed_ml_radius = 8;
static int g_ed_ml_lv;
static int g_ed_ml_mov;             /* 0 none / 1 line / 2 to */
static int g_ed_ml_dx, g_ed_ml_dy = 320, g_ed_ml_ms = 1000;
static int g_ed_ml_delay, g_ed_ml_path, g_ed_ml_repeat = 1;
static int g_ed_ml_ak;              /* 0 none / 1 move / 2 ms */
static int g_ed_ml_ak_ms = 1500;
static wchar_t g_ed_sa_bmp[MAX_PATH];

/* 参数输入框（重建时重新绑定） */
static ui_widget_t *g_ed_in_x;
static ui_widget_t *g_ed_in_y;
static ui_widget_t *g_ed_in_times;
static ui_widget_t *g_ed_in_stop;
static ui_widget_t *g_ed_in_clean;
static ui_widget_t *g_ed_in_num;
static ui_widget_t *g_ed_in_text;
static ui_widget_t *g_ed_in_color;
static ui_widget_t *g_ed_in_bg;
static ui_widget_t *g_ed_in_src;
static ui_widget_t *g_ed_in_points;
static ui_widget_t *g_ed_in_w;
static ui_widget_t *g_ed_in_h;
static ui_widget_t *g_ed_in_font;
static ui_widget_t *g_ed_in_radius;
static ui_widget_t *g_ed_in_dx;
static ui_widget_t *g_ed_in_dy;
static ui_widget_t *g_ed_in_ms;
static ui_widget_t *g_ed_in_delay;
static ui_widget_t *g_ed_in_repeat;
static ui_widget_t *g_ed_in_akms;
static ui_widget_t *g_ed_in_rtc;
static ui_widget_t *g_ed_in_ev;

/* 编辑器播放预览 */
static bool g_ed_playing;
static int g_ed_play_frame;
static uint64_t g_ed_play_last;
static wchar_t g_ed_frames[MAX_FRAMES][MAX_PATH];
static int g_ed_frame_count;
static uint64_t g_ed_ml_play_start;
static int g_ed_ml_play_x;
static int g_ed_ml_play_y;

/* su / res / cn / misc 参数 */
static int g_ed_su_idx;
static int g_ed_su_lv;              /* 0 / 1 */
static int g_ed_su_use_cfg = 1;
static int g_ed_res_class;          /* 0 anim / 1 img / 2 ui */
static int g_ed_res_num;
static int g_ed_ul_mode;            /* 0 pl / 1 ul / 2 ul:all / 3 ul:n */
static int g_ed_cn_kind;            /* 0 esp 1 ram 2 sdr 3 sdd 4 rtc */
static char g_ed_rtc[64] = "2026,11,30,10,09,00";
static int g_ed_misc_kind;
static int g_ed_ev_num;

/* ---------------- 监控助手配置（M/R 图形化） ---------------- */

#define MON_NODE_W 176
#define MON_HEADER_H 48
#define MON_M_OUT_Y 98
#define MON_R_FIRST_Y 66
#define MON_R_ROW_H 28
#define MON_UI_MAX_PORTS 20
#define MON_UI_MAX_NODES 32
#define MON_UI_MAX_WIRES 96

typedef struct mon_node_ui {
        int kind;                       /* 0 = M / 1 = R */
        int index;                      /* g_moncfg.monitors/executors 下标 */
        ui_widget_t *node;
        ui_widget_t *header;
        ui_widget_t *title;
        ui_widget_t *name_label;
        ui_widget_t *status_label;
        ui_widget_t *body_label;
        ui_widget_t *out_port;
        ui_widget_t *out_label;
        ui_widget_t *in_port[MON_UI_MAX_PORTS];
        ui_widget_t *in_label[MON_UI_MAX_PORTS];
        char in_modes[MON_UI_MAX_PORTS][MONCFG_MODE_MAX];
        int in_count;
        float x, y;
        int w, h;
} mon_node_ui;

typedef struct mon_wire_ui {
        int m_node;
        int r_node;
        int in_row;
        ui_widget_t *h1;
        ui_widget_t *v;
        ui_widget_t *h2;
        ui_widget_t *hit;
} mon_wire_ui;

static moncfg g_moncfg;
static bool g_mon_loaded;
static int g_mon_dirty;
static ui_widget_t *g_mon_graph;
static ui_widget_t *g_mon_wire_layer;
static ui_widget_t *g_mon_nodes_layer;
static ui_widget_t *g_mon_status;
static ui_widget_t *g_mon_inspector_view;
static ui_widget_t *g_mon_inspector;
static float g_mon_insp_scroll;
static ui_widget_t *g_mon_path_label;
static ui_widget_t *g_mon_interval_input;
static ui_widget_t *g_mon_minprob_input;
static ui_widget_t *g_mon_cooldown_input;
static int g_mon_sel_kind = -1;          /* -1 无 / 0 M / 1 R */
static int g_mon_sel_index = -1;
static int g_mon_drag = -1;              /* 正在拖动的节点数组下标 */
static float g_mon_drag_dx;
static float g_mon_drag_dy;
static int g_mon_out_selected = -1;      /* 已选中的 M 节点下标 */
static mon_node_ui g_mon_nodes[MON_UI_MAX_NODES];
static int g_mon_node_count;
static mon_wire_ui g_mon_wires[MON_UI_MAX_WIRES];
static int g_mon_wire_count;
static char g_mon_sim_text[4096];
static ui_widget_t *g_mon_sim_popup;
static ui_widget_t *g_mon_sim_text_widget;
static ui_widget_t *g_mon_conn_label;
static ui_widget_t *g_mon_conn_status;
static toggle_btn_t *g_mon_conn_toggle;
static ui_widget_t *g_mon_port_input;
static char g_mon_manual_port[64];
static int g_mon_auto_tried;
static char g_mon_wire_sel[MONCFG_NAME_MAX];
static char g_mon_act_edit[MONCFG_NAME_MAX];
static int g_mon_act_type = MONCFG_ACT_SERIAL;
static ui_widget_t *g_mon_act_input;
static HHOOK g_mon_key_hook;

typedef struct mon_key_ev {
        uint32_t vk;
        int len;
        char text[8];
} mon_key_ev;

static mon_key_ev g_mon_key_ring[256];
static volatile LONG g_mon_key_head;
static volatile LONG g_mon_key_tail;
static uint64_t g_mon_log_last_update;

static ui_widget_t *g_mon_touch_panel;
static ui_widget_t *g_mon_touch_status;
static ui_widget_t *g_mon_touch_toggle_label;
static touch_card_t g_mon_touch_cards[ESP_TOUCH_CHANNELS];
static bool g_mon_touch_open;
static uint64_t g_mon_touch_probe;

static void mon_touch_frame(void);
static void mon_update_conn_ui(void);
static void mon_runtime_frame(void);
static void mon_uninstall_key_hook(void);

/* Inspector 每次刷新都会重建按钮，使用独立的小池子，避免耗尽全局 g_actions。 */
#define MON_ACTION_MAX 40
static action_btn_t g_mon_actions[MON_ACTION_MAX];
static int g_mon_action_count;

static void mon_refresh_inspector(void);
static void mon_update_wire_geometry(void);
static int mon_replay_serial(const char *log);

/* ---------------- 小工具 ---------------- */

static void st(ui_widget_t *w, const char *prop, const char *value)
{
        if (w == NULL) {
                return;
        }
        ui_widget_set_style_string(w, prop, value);
}

/* A widget has at most one paint class per CSS property (fg-, fill-, edge-…).
 * The dark ancestor selects the matching palette, including for new widgets. */
static void set_paint(ui_widget_t *w, const char *name)
{
        const char *separator = strchr(name, '-');
        size_t prefix;
        int i;

        if (!w || !separator) return;
        prefix = (size_t)(separator - name) + 1;
        for (i = 0; w->classes && w->classes[i]; ++i) {
                if (strncmp(w->classes[i], name, prefix) != 0) continue;
                if (strcmp(w->classes[i], name) == 0) return;
                ui_widget_remove_class(w, w->classes[i]);
                break;
        }
        ui_widget_add_class(w, name);
}

static ui_widget_t *make_text(const char *text, const char *size,
                              const char *color, int bold)
{
        ui_widget_t *w = ui_create_widget("text");

        ui_text_set_content(w, text ? text : "");
        st(w, "font-size", size);
        set_paint(w, color);
        if (bold) {
                st(w, "font-weight", "bold");
        }
        return w;
}

static ui_widget_t *theme_box(const char *class_name)
{
        ui_widget_t *w = ui_create_widget(NULL);

        ui_widget_add_class(w, class_name);
        return w;
}

static ui_widget_t *make_icon(app_icon_t kind, int size, const char *color)
{
        ui_widget_t *icon = app_icon_create(kind, size);

        set_paint(icon, color);
        return icon;
}

static void make_wrap(ui_widget_t *w)
{
        ui_text_set_multiline(w, true);
        st(w, "white-space", "normal");
}

static void get_exe_dir(wchar_t *out, size_t cap)
{
        wchar_t *slash;

        GetModuleFileNameW(NULL, out, (DWORD)cap);
        out[cap - 1] = L'\0';
        slash = wcsrchr(out, L'\\');
        if (slash) {
                *slash = L'\0';
        }
}

static void path_join(wchar_t *out, size_t cap, const wchar_t *a,
                      const wchar_t *b)
{
        swprintf(out, cap, L"%ls\\%ls", a, b);
}

static void set_theme_root(ui_widget_t *root)
{
        if (g_dark_theme) {
                ui_widget_add_class(root, "pp-dark");
        } else {
                ui_widget_remove_class(root, "pp-dark");
        }
        ui_widget_request_refresh_children(root);
}

static const char *theme_action_text(void)
{
        return g_dark_theme ? "切换浅色" : "切换深色";
}

static void apply_theme(bool dark)
{
        g_dark_theme = dark;
        set_theme_root(g_frame);
        if (g_ed_win && g_ed_win != g_frame) {
                set_theme_root(g_ed_win);
        }
        ui_text_set_content(g_theme_label, theme_action_text());
        app_icon_set(g_theme_icon, g_dark_theme ? ICON_SUN : ICON_MOON);
}

static bool read_dark_theme(void)
{
        wchar_t name[16];
        GetPrivateProfileStringW(L"appearance", L"theme", L"light", name,
                                 16, g_settings_path);
        return wcscmp(name, L"dark") == 0;
}

static void init_theme(void)
{
        path_join(g_settings_path, MAX_PATH + 32, g_exe_dir, L"pcassistant.ini");
        app_icons_init();
        ui_load_css_string(assistant_theme, "plugpet-assistant");
        ui_load_css_string(assistant_palette, "plugpet-palette");
        g_dark_theme = read_dark_theme();
}

static void on_toggle_theme(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)e;
        (void)arg;
        apply_theme(!g_dark_theme);
        WritePrivateProfileStringW(L"appearance", L"theme",
                                  g_dark_theme ? L"dark" : L"light",
                                  g_settings_path);
}

static void on_theme_key(ui_widget_t *w, ui_event_t *e, void *arg)
{
        if (e->key.code == KEY_ENTER || e->key.code == KEY_SPACE) {
                on_toggle_theme(w, e, arg);
                e->cancel_bubble = true;
        }
}

static ui_widget_t *make_theme_button(void)
{
        ui_widget_t *button = theme_box("pp-row");
        ui_widget_add_class(button, "pp-theme-button");
        button->tab_index = 0;
        g_theme_label = make_text(theme_action_text(), "13px", "fg-body", 1);
        st(g_theme_label, "pointer-events", "none");
        st(g_theme_label, "white-space", "nowrap");
        g_theme_icon = make_icon(g_dark_theme ? ICON_SUN : ICON_MOON, 16,
                                 "fg-accent");
        st(g_theme_icon, "margin-right", "6px");
        ui_widget_append(button, g_theme_icon);
        ui_widget_append(button, g_theme_label);
        ui_widget_on(button, "click", on_toggle_theme, NULL);
        ui_widget_on(button, "keyup", on_theme_key, NULL);
        return button;
}

/* The standalone editor and main window share the portable preference. */
static void sync_theme_on_activate(void)
{
        static bool was_active;
        bool active = GetForegroundWindow() == app_window_hwnd();
        if (active && !was_active) {
                bool dark = read_dark_theme();
                if (dark != g_dark_theme) apply_theme(dark);
        }
        was_active = active;
}

static void w_to_u8(const wchar_t *s, char *out, int cap)
{
        int n;

        if (cap <= 0) {
                return;
        }
        n = WideCharToMultiByte(CP_UTF8, 0, s, -1, out, cap - 1, NULL, NULL);
        if (n < 0) {
                n = 0;
        }
        out[n] = '\0';
}

/* 与 background-image 的 url() 保持完全相同的路径文本，
 * 否则预加载的缓存键（反斜杠路径）和部件请求的键（正斜杠）对不上。 */
static void w_to_u8_url(const wchar_t *s, char *out, size_t cap)
{
        char *p;

        w_to_u8(s, out, (int)cap);
        for (p = out; *p; p++) {
                if (*p == '\\') {
                        *p = '/';
                }
        }
}

static void set_bg_image(ui_widget_t *w, const wchar_t *path)
{
        char u8[MAX_PATH * 3];
        char css[MAX_PATH * 3 + 8];

        w_to_u8_url(path, u8, sizeof(u8));
        snprintf(css, sizeof(css), "url(%s)", u8);
        st(w, "background-image", css);
}

static void set_canvas_blank(ui_widget_t *w)
{
        st(w, "background-image", "none");
        if (w && ui_widget_has_class(w, "pp-preview")) {
                st(ui_widget_get_child(w, 0), "display", "block");
        }
}

/* 预览按设备 240x240 屏等比缩放：130x149 的图在 300px 预览框里显示为
 * 162x186，而不是拉伸铺满。box 是预览框边长（CSS px）。 */
static void set_canvas_image_240(ui_widget_t *w, const wchar_t *path,
                                 int img_w, int img_h, int box)
{
        char css[64];

        set_bg_image(w, path);
        if (w && ui_widget_has_class(w, "pp-preview")) {
                st(ui_widget_get_child(w, 0), "display", "none");
        }
        if (img_w <= 0 || img_h <= 0) {
                st(w, "background-size", "contain");
                return;
        }
        snprintf(css, sizeof(css), "%.0fpx %.0fpx",
                 (double)box * img_w / 240.0,
                 (double)box * img_h / 240.0);
        st(w, "background-size", css);
}

static ui_widget_t *make_canvas(void)
{
        ui_widget_t *w = ui_create_widget(NULL);

        st(w, "width", "300px");
        st(w, "height", "300px");
        st(w, "box-sizing", "border-box");
        st(w, "background-color", "#000000");
        st(w, "background-position", "center");
        st(w, "background-repeat", "no-repeat");
        st(w, "background-size", "contain");
        st(w, "border", "1px solid #2d3b59");
        st(w, "border-radius", "14px");
        st(w, "flex-shrink", "0");
        set_paint(w, "shadow-panel");
        return w;
}

static ui_widget_t *make_preview_canvas(const char *hint)
{
        ui_widget_t *w = make_canvas();

        ui_widget_add_class(w, "pp-preview");
        ui_widget_add_class(w, "pp-row");
        st(w, "justify-content", "center");
        ui_widget_append(w, make_text(hint, "14px", "fg-hero-muted", 0));
        return w;
}

static void style_preview_panel(ui_widget_t *panel)
{
        set_paint(panel, "fill-surface");
        set_paint(panel, "edge-panel");
        st(panel, "border-radius", "12px");
        st(panel, "margin-right", "14px");
        st(panel, "padding", "12px 10px");
        st(panel, "box-sizing", "border-box");
        st(panel, "align-items", "center");
}

static int read_int_input(ui_widget_t *w, int def)
{
        wchar_t buf[64];
        size_t n;
        wchar_t *end = NULL;
        long v;

        if (w == NULL) {
                return def;
        }
        n = ui_textinput_get_text_w(w, 0, 63, buf);
        buf[n < 63 ? n : 63] = L'\0';
        v = wcstol(buf, &end, 10);
        if (end == buf || v <= 0) {
                return def;
        }
        return (int)v;
}

static void set_int_input(ui_widget_t *w, int value)
{
        char buf[32];

        snprintf(buf, sizeof(buf), "%d", value);
        ui_textinput_set_text(w, buf);
}

static void read_input_u8(ui_widget_t *w, char *out, size_t cap)
{
        wchar_t buf[256];
        size_t n;

        n = ui_textinput_get_text_w(w, 0, 255, buf);
        buf[n < 255 ? n : 255] = L'\0';
        w_to_u8(buf, out, (int)cap);
}

static ui_widget_t *make_text_input(const char *value, const char *width,
                                    const char *placeholder)
{
        ui_widget_t *w = ui_create_widget("textinput");

        st(w, "width", width);
        st(w, "height", "34px");
        st(w, "box-sizing", "border-box");
        st(w, "padding", "4px 8px");
        set_paint(w, "edge-input");
        st(w, "border-radius", "7px");
        set_paint(w, "fill-chrome");
        st(w, "font-size", "16px");
        set_paint(w, "fg-title");
        if (value) {
                ui_textinput_set_text(w, value);
        }
        if (placeholder) {
                ui_textinput_set_placeholder(w, placeholder);
        }
        return w;
}

/* ---------------- 动作按钮 ---------------- */

static void on_action_over(ui_widget_t *w, ui_event_t *e, void *arg)
{
        action_btn_t *b = (action_btn_t *)e->data;

        (void)w;
        (void)arg;
        set_paint(b->btn, b->hover);
}

static void on_action_out(ui_widget_t *w, ui_event_t *e, void *arg)
{
        action_btn_t *b = (action_btn_t *)e->data;

        (void)w;
        (void)arg;
        set_paint(b->btn, b->base);
}

static void on_action_down(ui_widget_t *w, ui_event_t *e, void *arg)
{
        action_btn_t *b = (action_btn_t *)e->data;

        (void)w;
        (void)arg;
        set_paint(b->btn, b->press);
}

static void on_action_up(ui_widget_t *w, ui_event_t *e, void *arg)
{
        action_btn_t *b = (action_btn_t *)e->data;

        (void)w;
        (void)arg;
        set_paint(b->btn, b->hover);
}

static ui_widget_t *make_action_button_ex(const char *text,
                                          const char *base,
                                          const char *hover,
                                          const char *press,
                                          const char *fg,
                                          ui_event_handler_t click,
                                          void *click_data,
                                          ui_widget_t **label_out)
{
        action_btn_t *a;
        ui_widget_t *btn;
        ui_widget_t *label;

        if (g_action_count >= (int)(sizeof(g_actions) / sizeof(g_actions[0]))) {
                return NULL;
        }
        a = &g_actions[g_action_count++];
        a->base = base;
        a->hover = hover;
        a->press = press;

        btn = ui_create_widget(NULL);
        st(btn, "height", "38px");
        st(btn, "padding", "0px 16px");
        st(btn, "flex-shrink", "0");
        st(btn, "box-sizing", "border-box");
        st(btn, "display", "flex");
        st(btn, "align-items", "center");
        st(btn, "justify-content", "center");
        st(btn, "border-radius", "8px");
        set_paint(btn, a->base);
        st(btn, "border", "none");

        label = make_text(text, "14px", fg, 1);
        st(label, "pointer-events", "none");
        st(label, "white-space", "nowrap");
        ui_widget_append(btn, label);

        a->btn = btn;
        a->label = label;
        ui_widget_on(btn, "mouseover", on_action_over, a);
        ui_widget_on(btn, "mouseout", on_action_out, a);
        ui_widget_on(btn, "mousedown", on_action_down, a);
        ui_widget_on(btn, "mouseup", on_action_up, a);
        if (click != NULL) {
                ui_widget_on(btn, "click", click, click_data);
        }
        if (label_out) {
                *label_out = label;
        }
        return btn;
}

static ui_widget_t *make_action_button(const char *text,
                                       ui_event_handler_t click,
                                       void *click_data,
                                       ui_widget_t **label_out)
{
        return make_action_button_ex(text, "fill-secondary", "fill-secondary-hover", "fill-secondary-press",
                                     "fg-accent", click, click_data,
                                     label_out);
}

/* 删除动作按钮：与普通动作按钮同尺寸，淡红底 + “删除”文字。 */
static ui_widget_t *make_danger_button(const char *text,
                                       ui_event_handler_t click,
                                       void *click_data)
{
        return make_action_button_ex(text, "fill-danger", "fill-danger-hover", "fill-danger-press",
                                     "fg-error", click, click_data, NULL);
}

/* ---------------- 开关按钮（用户 CSS 风格） ---------------- */

/* 轨道 58x30、滑块 22x22：关 = 灰色、滑块靠左；开 = #2196F3、滑块靠右。
 * LCUI 不支持 transition/inset，这里用固定色和事件即时切换。 */
static void toggle_apply_visual(toggle_btn_t *t, bool on)
{
        if (t == NULL) {
                return;
        }
        t->on = on;
        set_paint(t->track, on ? "fill-accent" : "fill-off");
        st(t->knob, "left", on ? "32px" : "4px");
}

static void on_toggle_down(ui_widget_t *w, ui_event_t *e, void *arg)
{
        toggle_btn_t *t = (toggle_btn_t *)e->data;

        (void)w;
        (void)arg;
        /* 按下时滑块回到左侧，模拟 CSS 的 :active 手感。 */
        if (t) {
                st(t->knob, "left", "4px");
        }
}

static void on_toggle_up(ui_widget_t *w, ui_event_t *e, void *arg)
{
        toggle_btn_t *t = (toggle_btn_t *)e->data;

        (void)w;
        (void)arg;
        if (t) {
                st(t->knob, "left", t->on ? "32px" : "4px");
        }
}

static toggle_btn_t *make_toggle_ex(toggle_btn_t *pool, int *count, int max,
                                    bool on, ui_event_handler_t click,
                                    void *click_data)
{
        toggle_btn_t *t;
        ui_widget_t *track;
        ui_widget_t *knob;

        if (*count >= max) {
                return NULL;
        }
        t = &pool[(*count)++];
        memset(t, 0, sizeof(*t));

        track = ui_create_widget(NULL);
        st(track, "position", "relative");
        st(track, "width", "58px");
        st(track, "height", "30px");
        st(track, "flex-shrink", "0");
        st(track, "box-sizing", "border-box");
        st(track, "border-radius", "15px");
        set_paint(track, on ? "fill-accent" : "fill-off");

        knob = ui_create_widget(NULL);
        st(knob, "position", "absolute");
        st(knob, "top", "4px");
        st(knob, "left", on ? "32px" : "4px");
        st(knob, "width", "22px");
        st(knob, "height", "22px");
        st(knob, "border-radius", "11px");
        set_paint(knob, "fill-white");
        st(knob, "box-shadow", "0 0 8px 2px rgba(0,0,0,0.25)");
        st(knob, "pointer-events", "none");
        ui_widget_append(track, knob);

        t->track = track;
        t->knob = knob;
        t->on = on;

        ui_widget_on(track, "mousedown", on_toggle_down, t);
        ui_widget_on(track, "mouseup", on_toggle_up, t);
        if (click != NULL) {
                ui_widget_on(track, "click", click, click_data);
        }
        return t;
}

/* 页面级常驻开关（不会被 Inspector 重建覆盖）。 */
static toggle_btn_t *make_toggle(bool on, ui_event_handler_t click,
                                 void *click_data)
{
        return make_toggle_ex(g_toggles, &g_toggle_count,
                              (int)(sizeof(g_toggles) / sizeof(g_toggles[0])),
                              on, click, click_data);
}

/* Inspector 每次刷新都会重建，使用独立小池子。 */
static toggle_btn_t *make_mon_toggle(bool on, ui_event_handler_t click,
                                     void *click_data)
{
        return make_toggle_ex(g_mon_toggles, &g_mon_toggle_count,
                              (int)(sizeof(g_mon_toggles) /
                                    sizeof(g_mon_toggles[0])),
                              on, click, click_data);
}

/* ---------------- 删除按钮（用户 CSS 风格） ---------------- */

/* 参照 style/删除.css：透明图标按钮，悬停变红并在上方浮出“删除”气泡。
 * LCUI 不支持伪元素/transform，用两个子部件（图标 + 气泡）近似。 */
static void on_delete_over(ui_widget_t *w, ui_event_t *e, void *arg)
{
        ui_widget_t *icon = ui_widget_get_child(w, 0);
        ui_widget_t *tip = ui_widget_get_child(w, 1);

        (void)e;
        (void)arg;
        set_paint(w, "fill-danger");
        if (icon) {
                set_paint(icon, "fg-error");
        }
        if (tip) {
                st(tip, "display", "flex");
        }
}

static void on_delete_out(ui_widget_t *w, ui_event_t *e, void *arg)
{
        ui_widget_t *icon = ui_widget_get_child(w, 0);
        ui_widget_t *tip = ui_widget_get_child(w, 1);

        (void)e;
        (void)arg;
        set_paint(w, "fill-clear");
        if (icon) {
                set_paint(icon, "fg-subtle");
        }
        if (tip) {
                st(tip, "display", "none");
        }
}

static ui_widget_t *make_delete_button(ui_event_handler_t click, void *data)
{
        ui_widget_t *btn = ui_create_widget(NULL);
        ui_widget_t *icon;
        ui_widget_t *tip;
        ui_widget_t *tip_label;

        st(btn, "position", "relative");
        st(btn, "width", "24px");
        st(btn, "height", "24px");
        st(btn, "box-sizing", "border-box");
        st(btn, "display", "flex");
        st(btn, "align-items", "center");
        st(btn, "justify-content", "center");
        st(btn, "border-radius", "4px");
        set_paint(btn, "fill-clear");
        st(btn, "border", "none");
        st(btn, "flex-shrink", "0");

        icon = make_text("×", "18px", "fg-subtle", 0);
        st(icon, "pointer-events", "none");
        ui_widget_append(btn, icon);

        tip = ui_create_widget(NULL);
        st(tip, "position", "absolute");
        st(tip, "left", "-8px");
        st(tip, "top", "-22px");
        st(tip, "width", "40px");
        st(tip, "height", "18px");
        st(tip, "box-sizing", "border-box");
        st(tip, "display", "none");
        st(tip, "align-items", "center");
        st(tip, "justify-content", "center");
        set_paint(tip, "fill-danger-strong");
        st(tip, "border-radius", "5px");
        st(tip, "pointer-events", "none");
        tip_label = make_text("删除", "10px", "fg-white", 0);
        st(tip_label, "pointer-events", "none");
        st(tip_label, "white-space", "nowrap");
        ui_widget_append(tip, tip_label);
        ui_widget_append(btn, tip);

        ui_widget_on(btn, "mouseover", on_delete_over, NULL);
        ui_widget_on(btn, "mouseout", on_delete_out, NULL);
        if (click) {
                ui_widget_on(btn, "click", click, data);
        }
        return btn;
}

/* ---------------- Navigation ---------------- */

static bool nav_enabled(int index)
{
        return index == PAGE_LOAD || index == PAGE_TEST || g_ready;
}

static void apply_nav_style(int index, int hovered)
{
        nav_item_t *item = &g_nav[index];
        bool active = index == g_active_page;
        bool enabled = nav_enabled(index);

        set_paint(item->btn, active ? "fill-selected" : hovered && enabled ? "fill-nav-hover" : "fill-clear");
        set_paint(item->label, active ? "fg-white" : enabled ? "fg-nav" : "fg-nav-muted");
        set_paint(item->icon, active ? "fg-nav-active" : enabled ? "fg-nav-icon" : "fg-nav-muted");
        set_paint(item->marker, active ? "fill-indicator" : "fill-clear");
}

static void apply_sidebar_editor_style(void)
{
        set_paint(g_sidebar_editor_label, g_ready ? "fg-nav" : "fg-nav-muted");
        set_paint(g_sidebar_editor_icon, g_ready ? "fg-nav-icon" : "fg-nav-muted");
}

static void apply_all_nav(void)
{
        int i;

        for (i = 0; i < NAV_COUNT; i++) {
                apply_nav_style(i, 0);
        }
        apply_sidebar_editor_style();
}

static void show_page(int page);
static void refresh_checks(void);
static void update_connection_indicator(void);
static void show_anim_tab(int tab);
static int mon_reload(void);
static void mon_auto_connect(int full_scan);

static void on_nav_click(ui_widget_t *w, ui_event_t *e, void *arg)
{
        int index = (int)(intptr_t)e->data;

        (void)w;
        (void)arg;
        if (index < 0 || index >= NAV_COUNT) {
                return;
        }
        if (!nav_enabled(index)) {
                ui_text_set_content(g_load_status,
                                    "请先在工作区加载配置。");
                show_page(PAGE_LOAD);
                return;
        }
        show_page(index);
}

static void on_nav_over(ui_widget_t *w, ui_event_t *e, void *arg)
{
        int index = (int)(intptr_t)e->data;

        (void)w;
        (void)arg;
        apply_nav_style(index, 1);
}

static void on_nav_out(ui_widget_t *w, ui_event_t *e, void *arg)
{
        int index = (int)(intptr_t)e->data;

        (void)w;
        (void)arg;
        apply_nav_style(index, 0);
}

static void on_event_editor_open(ui_widget_t *w, ui_event_t *e, void *arg);

static void on_sidebar_editor_click(ui_widget_t *w, ui_event_t *e, void *arg)
{
        wchar_t exe[MAX_PATH];
        wchar_t cmd[MAX_PATH + 32];
        STARTUPINFOW si;
        PROCESS_INFORMATION pi;

        (void)w;
        (void)e;
        (void)arg;
        if (!g_ready) {
                return;
        }
        GetModuleFileNameW(NULL, exe, MAX_PATH);
        swprintf(cmd, MAX_PATH + 32, L"\"%ls\" --editor", exe);
        memset(&si, 0, sizeof(si));
        si.cb = sizeof(si);
        memset(&pi, 0, sizeof(pi));
        if (CreateProcessW(exe, cmd, NULL, NULL, FALSE, 0, NULL, g_exe_dir,
                           &si, &pi)) {
                CloseHandle(pi.hProcess);
                CloseHandle(pi.hThread);
        }
}

static void on_sidebar_editor_over(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)e;
        (void)arg;
        if (!g_ready) {
                return;
        }
        set_paint(g_sidebar_editor_btn, "fill-selected");
        set_paint(g_sidebar_editor_label, "fg-white");
        set_paint(g_sidebar_editor_icon, "fg-nav-active");
}

static void on_sidebar_editor_out(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)e;
        (void)arg;
        set_paint(g_sidebar_editor_btn, "fill-nav-button");
        apply_sidebar_editor_style();
}

static ui_widget_t *make_sidebar_editor_button(void)
{
        ui_widget_t *btn = theme_box("pp-row");
        ui_widget_t *label = make_text("指令编辑器", "14px", "fg-nav-muted", 1);
        ui_widget_t *icon = make_icon(ICON_TERMINAL, 18, "fg-nav-muted");

        st(btn, "width", "100%");
        st(btn, "height", "42px");
        st(btn, "padding", "0px 14px");
        st(btn, "border-radius", "8px");
        set_paint(btn, "fill-nav-button");
        set_paint(btn, "edge-input");
        st(label, "pointer-events", "none");
        st(label, "white-space", "nowrap");
        st(icon, "margin-right", "9px");
        ui_widget_append(btn, icon);
        ui_widget_append(btn, label);
        ui_widget_on(btn, "click", on_sidebar_editor_click, NULL);
        ui_widget_on(btn, "mouseover", on_sidebar_editor_over, NULL);
        ui_widget_on(btn, "mouseout", on_sidebar_editor_out, NULL);
        g_sidebar_editor_btn = btn;
        g_sidebar_editor_label = label;
        g_sidebar_editor_icon = icon;
        return btn;
}

static ui_widget_t *make_nav_button(int index, const char *text)
{
        ui_widget_t *btn = theme_box("pp-row");
        ui_widget_t *label = make_text(text, "15px", "fg-nav", 1);
        ui_widget_t *icon = make_icon(NAV_ICONS[index], 20, "fg-nav-muted");
        ui_widget_t *marker = ui_create_widget(NULL);
        void *data = (void *)(intptr_t)index;

        st(btn, "width", "100%");
        st(btn, "height", "44px");
        st(btn, "margin-bottom", "5px");
        st(btn, "padding", "0px 10px");
        st(btn, "border-radius", "8px");
        st(marker, "width", "3px");
        st(marker, "height", "20px");
        st(marker, "margin-right", "12px");
        st(marker, "border-radius", "2px");
        st(marker, "pointer-events", "none");
        st(icon, "margin-right", "9px");
        st(label, "pointer-events", "none");
        st(label, "white-space", "nowrap");
        ui_widget_append(btn, marker);
        ui_widget_append(btn, icon);
        ui_widget_append(btn, label);

        ui_widget_on(btn, "click", on_nav_click, data);
        ui_widget_on(btn, "mouseover", on_nav_over, data);
        ui_widget_on(btn, "mouseout", on_nav_out, data);

        g_nav[index] = (nav_item_t){ btn, label, icon, marker };
        return btn;
}

/* ---------------- 动画预览/制作 ---------------- */

static void release_preview_images(void)
{
        int i;

        for (i = 0; i < g_hold_count; i++) {
                if (g_hold_images[i]) {
                        ui_image_destroy(g_hold_images[i]);
                        g_hold_images[i] = NULL;
                }
        }
        g_hold_count = 0;
        /* 真正释放由主循环的 ui_clear_images() 在下一次更新时完成。 */
}

/* 点击播放时一次性把所有帧解码进 LCUI 图像缓存并持有引用；
 * 播放期间只切换 background-image，不再触发磁盘加载。 */
static void hold_preview_images(wchar_t (*bmps)[MAX_PATH], int count,
                                int w, int h, int box)
{
        int i;

        release_preview_images();
        g_play_img_w = w;
        g_play_img_h = h;
        g_play_box = box;
        if (count > MAX_FRAMES) {
                count = MAX_FRAMES;
        }
        for (i = 0; i < count; i++) {
                char u8[MAX_PATH * 3];

                w_to_u8_url(bmps[i], u8, sizeof(u8));
                if (u8[0] == '\0') {
                        continue;
                }
                g_hold_images[g_hold_count] = ui_image_create(u8);
                if (g_hold_images[g_hold_count]) {
                        g_hold_count++;
                }
        }
        /* 等后台图像线程把整组帧解码完再开始播放（开发助手不追求低内存/
         * 不阻塞，避免播放中边加载边切换导致大小/画面抽动）。 */
        {
                int spin;

                for (spin = 0; spin < 1000; spin++) {
                        int done = 0;

                        for (i = 0; i < g_hold_count; i++) {
                                if (g_hold_images[i] &&
                                    g_hold_images[i]->state ==
                                        UI_IMAGE_STATE_COMPLETE) {
                                        done++;
                                }
                        }
                        if (done >= g_hold_count) {
                                break;
                        }
                        Sleep(5);
                }
        }
}

static void stop_playback(void)
{
        g_playing = false;
        release_preview_images();
        if (g_anim_play_label) {
                ui_text_set_content(g_anim_play_label, "播放");
        }
        if (g_make_play_label) {
                ui_text_set_content(g_make_play_label, "播放");
        }
}

static void anim_preview_size(const anim_info_t *a, int *w, int *h)
{
        wchar_t esp[MAX_PATH];

        *w = a->w;
        *h = a->h;
        if (*w <= 0 || *h <= 0) {
                if (espcfg_frame_path(a, 0, esp, MAX_PATH)) {
                        animtools_esp_size(esp, w, h);
                }
        }
}

static void event_frame_tick(uint64_t timestamp);
static void ed_frame_tick(uint64_t timestamp);
static void mon_poll_drag(void);

static int g_win_saved_w;
static int g_win_saved_h;

static void mon_save_window_size(void)
{
        HWND hwnd = app_window_hwnd();
        RECT rc;
        float scale;
        int win_w;
        int win_h;
        wchar_t num[32];

        if (hwnd == NULL || IsZoomed(hwnd) || IsIconic(hwnd) ||
            !GetClientRect(hwnd, &rc) || rc.right <= 0 || rc.bottom <= 0) {
                return;
        }
        scale = ui_get_actual_scale();
        if (scale <= 0) {
                scale = 1.0f;
        }
        win_w = (int)(rc.right / scale + 0.5f);
        win_h = (int)(rc.bottom / scale + 0.5f);
        if (win_w < 920) win_w = 920;
        if (win_w > 3000) win_w = 3000;
        if (win_h < 640) win_h = 640;
        if (win_h > 2000) win_h = 2000;
        if (win_w == g_win_saved_w && win_h == g_win_saved_h) {
                return;
        }
        g_win_saved_w = win_w;
        g_win_saved_h = win_h;

        swprintf(num, 32, L"%d", win_w);
        WritePrivateProfileStringW(L"window", L"width", num, g_settings_path);
        swprintf(num, 32, L"%d", win_h);
        WritePrivateProfileStringW(L"window", L"height", num, g_settings_path);
}

static void on_frame(uint64_t timestamp, void *data)
{
        (void)data;
        sync_theme_on_activate();
        event_frame_tick(timestamp);
        ed_frame_tick(timestamp);
        mon_poll_drag();
        static uint64_t last_serial_check;
        if (timestamp - last_serial_check >= 1000) {
                last_serial_check = timestamp;
                if (!esp_link_check()) {
                        mon_update_conn_ui();
                }
        }
        mon_runtime_frame();
        mon_touch_frame();
        if (g_win_max_icon) {
                bool maximized = IsZoomed(app_window_hwnd()) != 0;

                if (maximized != g_win_maximized) {
                        g_win_maximized = maximized;
                        app_icon_set(g_win_max_icon, maximized ? ICON_RESTORE : ICON_MAXIMIZE);
                }
        }
        mon_save_window_size();
        if (!g_playing || g_play_count <= 0 || g_play_canvas == NULL ||
            g_play_bmps == NULL) {
                return;
        }
        if (g_play_last == 0) {
                g_play_last = timestamp;
                return;
        }
        if (timestamp - g_play_last < (uint64_t)g_play_interval) {
                return;
        }
        g_play_last = timestamp;
        g_play_frame = (g_play_frame + 1) % g_play_count;
        set_canvas_image_240(g_play_canvas, g_play_bmps[g_play_frame],
                             g_play_img_w, g_play_img_h, g_play_box);
}

static void start_playback(ui_widget_t *canvas,
                           wchar_t (*bmps)[MAX_PATH], int count, int interval,
                           int img_w, int img_h, int box, ui_widget_t *label)
{
        if (count <= 0) {
                return;
        }
        if (interval < 10) {
                interval = 10;
        } else if (interval > 10000) {
                interval = 10000;
        }
        g_play_canvas = canvas;
        g_play_bmps = bmps;
        g_play_count = count;
        g_play_interval = interval;
        g_play_frame = 0;
        g_play_last = 0;
        hold_preview_images(bmps, count, img_w, img_h, box);
        g_playing = true;
        set_canvas_image_240(canvas, bmps[0], img_w, img_h, box);
        if (g_anim_play_label) {
                ui_text_set_content(g_anim_play_label, "播放");
        }
        if (g_make_play_label) {
                ui_text_set_content(g_make_play_label, "播放");
        }
        if (label) {
                ui_text_set_content(label, "停止");
        }
}

/* 参照 style/右边栏单选.css：圆形单选 + 文字。
 * 未选 #666；悬停 #f33195（半透明圆点）；选中 #127acf（实心圆点）。 */
static void apply_radio_style(ui_widget_t *radio, ui_widget_t *dot,
                              ui_widget_t *label, int active, int hovered)
{
        if (radio == NULL || dot == NULL || label == NULL) {
                return;
        }
        if (hovered) {
                set_paint(radio, "edge-hover");
                set_paint(label, "fg-hover");
                st(dot, "display", "block");
                set_paint(dot, active ? "fill-radio-hover" : "fill-radio-soft");
        } else if (active) {
                set_paint(radio, "edge-accent");
                set_paint(label, "fg-accent");
                st(dot, "display", "block");
                set_paint(dot, "fill-wire");
        } else {
                set_paint(radio, "edge-muted");
                set_paint(label, "fg-muted");
                st(dot, "display", "none");
        }
        /* 文字颜色变化后强制重排/重绘，避免局部脏矩形只重绘部分字形，
         * 旧颜色的文字残留在屏幕上。 */
        ui_widget_request_reflow(label);
}

static void apply_anim_item_style(int i, int hovered)
{
        const anim_info_t *a = espcfg_anim(i);
        bool active = a != NULL && a->index == g_sel_index;

        if (g_anim_items[i] == NULL) {
                return;
        }
        apply_radio_style(g_anim_item_radios[i], g_anim_item_dots[i],
                          g_anim_item_labels[i], active, hovered);
}

static void refresh_anim_list(void)
{
        int i;
        int count = espcfg_anim_count();

        for (i = 0; i < ESPCFG_MAX_ANIMS; i++) {
                if (g_anim_items[i]) {
                        st(g_anim_items[i], "display", "none");
                }
        }
        for (i = 0; i < count && i < ESPCFG_MAX_ANIMS; i++) {
                char buf[128];
                const anim_info_t *a = espcfg_anim(i);

                snprintf(buf, sizeof(buf), "动画%d  %s", a->index, a->name);
                ui_text_set_content(g_anim_item_labels[i], buf);
                st(g_anim_items[i], "display", "flex");
                apply_anim_item_style(i, 0);
        }
        if (g_anim_list_empty) {
                st(g_anim_list_empty, "display", count == 0 ? "block" : "none");
        }
        if (g_sel_index >= 0 && espcfg_find_anim(g_sel_index) < 0) {
                g_sel_index = -1;
                g_sel_arr = -1;
                if (g_anim_label_value) {
                        ui_text_set_content(g_anim_label_value, "-");
                        ui_text_set_content(g_anim_size_value, "-");
                }
                if (g_preview_canvas) {
                        set_canvas_blank(g_preview_canvas);
                }
        }
}

static void select_anim(int arr)
{
        const anim_info_t *a = espcfg_anim(arr);
        char buf[64];
        char err[512];
        int k;
        int made = 0;
        int aw = 0, ah = 0;

        if (a == NULL) {
                return;
        }
        stop_playback();
        g_sel_arr = arr;
        g_sel_index = a->index;
        ui_text_set_content(g_anim_label_value, a->name);
        snprintf(buf, sizeof(buf), "%d x %d", a->w, a->h);
        ui_text_set_content(g_anim_size_value, buf);
        set_int_input(g_anim_interval_input, a->t);
        ui_text_set_content(g_anim_status, "");

        g_anim_bmp_count = 0;
        for (k = 0; k < a->frames && k < MAX_FRAMES; k++) {
                wchar_t esp[MAX_PATH];
                wchar_t bmp[MAX_PATH];

                if (!espcfg_frame_path(a, k, esp, MAX_PATH)) {
                        break;
                }
                swprintf(bmp, MAX_PATH, L"%ls\\a%u_%d.bmp", g_preview_dir,
                         ++g_bmp_seq, k);
                if (!animtools_esp_to_bmp(esp, bmp, err, sizeof(err))) {
                        ui_text_set_content(g_anim_status, err);
                        break;
                }
                wcsncpy(g_anim_bmps[k], bmp, MAX_PATH - 1);
                g_anim_bmps[k][MAX_PATH - 1] = L'\0';
                made++;
        }
        g_anim_bmp_count = made;
        if (made > 0) {
                anim_preview_size(a, &aw, &ah);
                set_canvas_image_240(g_preview_canvas, g_anim_bmps[0],
                                     aw, ah, 300);
                g_play_canvas = g_preview_canvas;
                g_play_bmps = g_anim_bmps;
                g_play_count = made;
                g_play_interval = a->t;
        } else {
                set_canvas_blank(g_preview_canvas);
                ui_text_set_content(g_anim_status, "未能读取动画帧。");
        }
        refresh_anim_list();
}

static void on_anim_item_click(ui_widget_t *w, ui_event_t *e, void *arg)
{
        int arr = (int)(intptr_t)e->data;

        (void)w;
        (void)arg;
        select_anim(arr);
}

/* 预览框跟随鼠标：优先放在鼠标右侧；窗口右边缘放不下时放左侧。
 * 鼠标在窗口上半区时放到下方，下半区时放到上方，避免遮挡鼠标和被边框裁切。 */
static void position_tooltip(void)
{
        const float tw = 210.0f;
        const float th = 240.0f;
        const float gap = 14.0f;
        POINT pt;
        HWND hwnd = app_window_hwnd();
        float scale = ui_get_actual_scale();
        int win_w = 1000;
        int win_h = 700;
        float mx, my, tx, ty;
        char buf[32];

        if (g_tooltip == NULL || hwnd == NULL) {
                return;
        }
        if (!GetCursorPos(&pt)) {
                return;
        }
        ScreenToClient(hwnd, &pt);
        if (scale <= 0.01f) {
                scale = 1.0f;
        }
        mx = (float)pt.x / scale;
        my = (float)pt.y / scale;
        app_window_get_client_size(&win_w, &win_h);
        if (win_w <= 0 || win_h <= 0) {
                win_w = 1000;
                win_h = 700;
        }

        /* 上半区 -> 鼠标下方；下半区 -> 鼠标上方 */
        if (my < (float)win_h / 2.0f) {
                ty = my + gap;
        } else {
                ty = my - th - gap;
        }
        if (ty < 6.0f) {
                ty = 6.0f;
        }
        if (ty + th > (float)win_h - 6.0f) {
                ty = (float)win_h - th - 6.0f;
        }
        if (ty < 0.0f) {
                ty = 0.0f;
        }

        /* 优先右侧，放不下改左侧 */
        tx = mx + gap;
        if (tx + tw > (float)win_w - 6.0f) {
                tx = mx - tw - gap;
        }
        if (tx < 6.0f) {
                tx = 6.0f;
        }
        if (tx + tw > (float)win_w) {
                tx = (float)win_w - tw;
        }

        snprintf(buf, sizeof(buf), "%.0fpx", tx);
        st(g_tooltip, "left", buf);
        snprintf(buf, sizeof(buf), "%.0fpx", ty);
        st(g_tooltip, "top", buf);
}

static void show_tooltip(int arr)
{
        const anim_info_t *a = espcfg_anim(arr);
        wchar_t esp[MAX_PATH];
        wchar_t bmp[MAX_PATH];
        char err[512];
        char buf[128];
        int iw, ih;

        if (a == NULL || g_tooltip == NULL) {
                return;
        }
        if (!espcfg_frame_path(a, 0, esp, MAX_PATH)) {
                return;
        }
        swprintf(bmp, MAX_PATH, L"%ls\\h%u.bmp", g_preview_dir, ++g_bmp_seq);
        if (!animtools_esp_to_bmp(esp, bmp, err, sizeof(err))) {
                return;
        }
        iw = a->w;
        ih = a->h;
        if (iw <= 0 || ih <= 0) {
                animtools_esp_size(esp, &iw, &ih);
        }
        set_canvas_image_240(g_tooltip_img, bmp, iw, ih, 170);
        snprintf(buf, sizeof(buf), "动画%d\n%s", a->index, a->name);
        ui_text_set_content(g_tooltip_label, buf);
        position_tooltip();
        st(g_tooltip, "display", "flex");
        g_tooltip_visible = true;
        g_tooltip_owner = arr;
}

static void hide_tooltip(void)
{
        if (g_tooltip) {
                st(g_tooltip, "display", "none");
        }
        g_tooltip_visible = false;
        g_tooltip_owner = -1;
}

static void on_anim_item_over(ui_widget_t *w, ui_event_t *e, void *arg)
{
        int arr = (int)(intptr_t)e->data;

        (void)w;
        (void)arg;
        if (arr >= 0 && arr < espcfg_anim_count()) {
                apply_anim_item_style(arr, 1);
                show_tooltip(arr);
        }
}

static void on_anim_item_move(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)e;
        (void)arg;
        if (g_tooltip_visible) {
                position_tooltip();
        }
}

static void on_anim_item_out(ui_widget_t *w, ui_event_t *e, void *arg)
{
        int arr = (int)(intptr_t)e->data;

        (void)w;
        (void)arg;
        apply_anim_item_style(arr, 0);
        /* LCUI 在切换同层部件时先发新项的 mouseover，再发旧项的 mouseout；
         * 只在移出的正是当前预览的所有者时才隐藏，避免把新预览一起关掉。 */
        if (g_tooltip_owner == arr) {
                hide_tooltip();
        }
}

static void on_anim_play(ui_widget_t *w, ui_event_t *e, void *arg)
{
        const anim_info_t *a;
        int interval;
        int aw = 0, ah = 0;

        (void)w;
        (void)e;
        (void)arg;
        if (g_sel_index < 0 || g_anim_bmp_count <= 0) {
                ui_text_set_content(g_anim_status, "请先选择左侧动画。");
                return;
        }
        if (g_playing && g_play_canvas == g_preview_canvas) {
                stop_playback();
                return;
        }
        interval = read_int_input(g_anim_interval_input, 100);
        a = espcfg_anim(g_sel_arr);
        if (a != NULL) {
                anim_preview_size(a, &aw, &ah);
        }
        start_playback(g_preview_canvas, g_anim_bmps, g_anim_bmp_count,
                       interval, aw, ah, 300, g_anim_play_label);
}

static void on_anim_save(ui_widget_t *w, ui_event_t *e, void *arg)
{
        char msg[512];
        int t;

        (void)w;
        (void)e;
        (void)arg;
        if (g_sel_index < 0) {
                ui_text_set_content(g_anim_status, "请先选择动画。");
                return;
        }
        t = read_int_input(g_anim_interval_input, 100);
        if (t < 10) {
                t = 10;
        } else if (t > 10000) {
                t = 10000;
        }
        espcfg_save_interval(g_sel_index, t, msg, sizeof(msg));
        ui_text_set_content(g_anim_status, msg);
        if (g_play_canvas == g_preview_canvas) {
                g_play_interval = t;
        }
}

static void on_anim_delete(ui_widget_t *w, ui_event_t *e, void *arg)
{
        char msg[512];
        wchar_t text[256];

        (void)w;
        (void)e;
        (void)arg;
        if (g_sel_index < 0) {
                ui_text_set_content(g_anim_status, "请先选择动画。");
                return;
        }
        swprintf(text, 256,
                 L"确定删除 [anim:%d] 的文件夹和 config.txt 配置项吗？",
                 g_sel_index);
        if (MessageBoxW(app_window_hwnd(), text, L"删除动画",
                        MB_YESNO | MB_ICONWARNING) != IDYES) {
                return;
        }
        stop_playback();
        espcfg_delete_anim(g_sel_index, msg, sizeof(msg));
        g_sel_index = -1;
        g_sel_arr = -1;
        ui_text_set_content(g_anim_label_value, "-");
        ui_text_set_content(g_anim_size_value, "-");
        set_canvas_blank(g_preview_canvas);
        ui_text_set_content(g_anim_status, msg);
        refresh_anim_list();
}

/* ---------------- 动画制作 ---------------- */

static void on_make_select_gif(ui_widget_t *w, ui_event_t *e, void *arg)
{
        char err[1024];
        char buf[64];
        anim_build_t b;

        (void)w;
        (void)e;
        (void)arg;
        memset(&b, 0, sizeof(b));
        if (!animtools_select_gif(&b, err, sizeof(err))) {
                ui_text_set_content(g_make_status, err);
                return;
        }
        g_build = b;
        g_build_valid = true;
        ui_textinput_set_text(g_make_name_input, b.name);
        snprintf(buf, sizeof(buf), "%dx%d", b.w, b.h);
        ui_textinput_set_text(g_make_size_input, buf);
        set_int_input(g_make_interval_input, b.t);
        snprintf(buf, sizeof(buf), "%d", b.frames);
        ui_text_set_content(g_make_frames_value, buf);
        stop_playback();
        g_make_bmp_count = animtools_build_bmps(
            &g_build, g_make_bmps, MAX_FRAMES, err, sizeof(err));
        if (g_make_bmp_count > 0) {
                set_canvas_image_240(g_make_canvas, g_make_bmps[0],
                                     b.w, b.h, MAKE_PREVIEW_SIZE);
                g_play_canvas = g_make_canvas;
                g_play_bmps = g_make_bmps;
                g_play_count = g_make_bmp_count;
                g_play_interval = b.t;
        } else {
                set_canvas_blank(g_make_canvas);
        }
        snprintf(buf, sizeof(buf), "已选择 GIF：%d 帧 %dx%d t=%d ms。",
                 b.frames, b.w, b.h, b.t);
        ui_text_set_content(g_make_status, buf);
}

static void on_make_select_sprite(ui_widget_t *w, ui_event_t *e, void *arg)
{
        char err[1024];
        char buf[64];
        int t;
        anim_build_t b;

        (void)w;
        (void)e;
        (void)arg;
        t = read_int_input(g_make_interval_input, 100);
        memset(&b, 0, sizeof(b));
        if (!animtools_select_sprite(&b, t, err, sizeof(err))) {
                ui_text_set_content(g_make_status, err);
                return;
        }
        g_build = b;
        g_build_valid = true;
        ui_textinput_set_text(g_make_name_input, b.name);
        snprintf(buf, sizeof(buf), "%dx%d", b.w, b.h);
        ui_textinput_set_text(g_make_size_input, buf);
        set_int_input(g_make_interval_input, b.t);
        snprintf(buf, sizeof(buf), "%d", b.frames);
        ui_text_set_content(g_make_frames_value, buf);
        stop_playback();
        g_make_bmp_count = animtools_build_bmps(
            &g_build, g_make_bmps, MAX_FRAMES, err, sizeof(err));
        if (g_make_bmp_count > 0) {
                set_canvas_image_240(g_make_canvas, g_make_bmps[0],
                                     b.w, b.h, MAKE_PREVIEW_SIZE);
                g_play_canvas = g_make_canvas;
                g_play_bmps = g_make_bmps;
                g_play_count = g_make_bmp_count;
                g_play_interval = b.t;
        } else {
                set_canvas_blank(g_make_canvas);
        }
        snprintf(buf, sizeof(buf), "已选择精灵：%d 帧 %dx%d t=%d ms。",
                 b.frames, b.w, b.h, b.t);
        ui_text_set_content(g_make_status, buf);
}

static void on_make_play(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)e;
        (void)arg;
        if (!g_build_valid || g_make_bmp_count <= 0) {
                ui_text_set_content(g_make_status, "请先选择 GIF 或精灵资源。");
                return;
        }
        if (g_playing && g_play_canvas == g_make_canvas) {
                stop_playback();
                return;
        }
        start_playback(g_make_canvas, g_make_bmps, g_make_bmp_count,
                       read_int_input(g_make_interval_input, g_build.t),
                       g_build.w, g_build.h, MAKE_PREVIEW_SIZE,
                       g_make_play_label);
}

static void on_make_clear(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)e;
        (void)arg;
        stop_playback();
        g_build_valid = false;
        g_make_bmp_count = 0;
        set_canvas_blank(g_make_canvas);
        ui_textinput_set_text(g_make_name_input, "");
        ui_textinput_set_text(g_make_size_input, "");
        set_int_input(g_make_interval_input, 100);
        ui_text_set_content(g_make_frames_value, "0");
        ui_text_set_content(g_make_status, "已清除当前选择。");
}

static void on_make_export(ui_widget_t *w, ui_event_t *e, void *arg)
{
        char raw[128];
        char name[64];
        char msg[1024];
        wchar_t wname[64];
        int t;
        int index;
        int arr;

        (void)w;
        (void)e;
        (void)arg;
        if (!g_build_valid) {
                ui_text_set_content(g_make_status, "请先选择 GIF 或精灵资源。");
                return;
        }
        read_input_u8(g_make_name_input, raw, sizeof(raw));
        if (raw[0] == '\0') {
                snprintf(raw, sizeof(raw), "%s", g_build.name);
        }
        {
                wchar_t wraw[128];
                MultiByteToWideChar(CP_UTF8, 0, raw, -1, wraw, 128);
                animtools_sanitize_name(wraw, name, sizeof(name));
        }
        MultiByteToWideChar(CP_UTF8, 0, name, -1, wname, 64);
        t = read_int_input(g_make_interval_input, g_build.t);
        if (!animtools_export(&g_build, g_sdcard, wname, msg, sizeof(msg))) {
                ui_text_set_content(g_make_status, msg);
                return;
        }
        index = espcfg_add_anim(name, g_build.frames, g_build.w, g_build.h, t,
                                msg, sizeof(msg));
        if (index < 0) {
                ui_text_set_content(g_make_status, msg);
                return;
        }
        ui_textinput_set_text(g_make_name_input, name);
        ui_text_set_content(g_make_status, msg);
        refresh_anim_list();
        arr = espcfg_find_anim(index);
        if (arr >= 0) {
                g_anim_tab = -1;
                show_anim_tab(0);
                select_anim(arr);
        }
}

/* ---------------- UI 预览 ---------------- */

static void apply_ui_item_style(int i, int hovered)
{
        const ui_info_t *u = espcfg_ui(i);
        bool active = u != NULL && u->index == g_ui_sel_index;

        if (g_ui_items[i] == NULL) {
                return;
        }
        apply_radio_style(g_ui_item_radios[i], g_ui_item_dots[i],
                          g_ui_item_labels[i], active, hovered);
}

static void ui_clear_preview(void)
{
        g_ui_sel = -1;
        g_ui_sel_index = -1;
        if (g_ui_canvas) {
                set_canvas_blank(g_ui_canvas);
        }
        if (g_ui_name_value) {
                ui_text_set_content(g_ui_name_value, "-");
        }
        if (g_ui_file_value) {
                ui_text_set_content(g_ui_file_value, "-");
        }
}

static void refresh_ui_list(void)
{
        int i;
        int count = espcfg_ui_count();

        for (i = 0; i < ESPCFG_MAX_UIS; i++) {
                if (g_ui_items[i]) {
                        st(g_ui_items[i], "display", "none");
                }
        }
        for (i = 0; i < count && i < ESPCFG_MAX_UIS; i++) {
                const ui_info_t *u = espcfg_ui(i);
                char buf[160];

                snprintf(buf, sizeof(buf), "UI%d  %s", u->index,
                         u->name[0] ? u->name : "未命名");
                ui_text_set_content(g_ui_item_labels[i], buf);
                st(g_ui_items[i], "display", "flex");
                apply_ui_item_style(i, 0);
        }
        if (g_ui_sel_index >= 0) {
                int arr = espcfg_find_ui(g_ui_sel_index);

                if (arr < 0) {
                        ui_clear_preview();
                } else {
                        g_ui_sel = arr;
                }
        }
}

static void render_ui(int arr)
{
        const ui_info_t *u = espcfg_ui(arr);
        wchar_t bmp[MAX_PATH];
        wchar_t desc[MAX_PATH];
        wchar_t wlab[128];
        char err[1024];
        char buf[256];
        float scale;
        int pixel;

        if (u == NULL || g_ui_canvas == NULL) {
                return;
        }
        scale = ui_get_actual_scale();
        if (scale <= 0.01f) {
                scale = 1.0f;
        }
        pixel = (int)(300.0f * scale + 0.5f);
        swprintf(bmp, MAX_PATH, L"%ls\\u%u.bmp", g_preview_dir, ++g_ui_seq);
        err[0] = '\0';
        if (u->dir[0] != '\0') {
                if (!espcfg_ui_file_path(u, desc, MAX_PATH)) {
                        set_canvas_blank(g_ui_canvas);
                        ui_text_set_content(g_ui_status, "无法解析描述文件路径。");
                        return;
                }
                if (!uipreview_render(desc, NULL, espcfg_sdcard(), pixel, bmp,
                                      err, sizeof(err))) {
                        set_canvas_blank(g_ui_canvas);
                        ui_text_set_content(g_ui_status, err);
                        return;
                }
        } else if (u->lab[0] != '\0') {
                MultiByteToWideChar(CP_UTF8, 0, u->lab, -1, wlab, 128);
                if (!uipreview_render(NULL, wlab, espcfg_sdcard(), pixel, bmp,
                                      err, sizeof(err))) {
                        set_canvas_blank(g_ui_canvas);
                        ui_text_set_content(g_ui_status, err);
                        return;
                }
        } else {
                set_canvas_blank(g_ui_canvas);
                ui_text_set_content(g_ui_status, "该 UI 没有 dir= 或 lab=。");
                return;
        }
        set_canvas_image_240(g_ui_canvas, bmp, 240, 240, 300);
        ui_text_set_content(g_ui_name_value, u->name[0] ? u->name : "-");
        ui_text_set_content(g_ui_file_value,
                            u->dir[0] ? u->dir : "(legacy lab)");
        snprintf(buf, sizeof(buf), "已预览 [ui:%d] %s。", u->index,
                 u->name[0] ? u->name : "未命名");
        ui_text_set_content(g_ui_status, buf);
}

static void select_ui(int arr)
{
        const ui_info_t *u = espcfg_ui(arr);
        int i;

        if (u == NULL) {
                return;
        }
        g_ui_sel = arr;
        g_ui_sel_index = u->index;
        for (i = 0; i < ESPCFG_MAX_UIS; i++) {
                apply_ui_item_style(i, 0);
        }
        render_ui(arr);
}

static void on_ui_item_click(ui_widget_t *w, ui_event_t *e, void *arg)
{
        int arr = (int)(intptr_t)e->data;

        (void)w;
        (void)arg;
        if (arr >= 0 && arr < espcfg_ui_count()) {
                select_ui(arr);
        }
}

static void on_ui_item_over(ui_widget_t *w, ui_event_t *e, void *arg)
{
        int arr = (int)(intptr_t)e->data;

        (void)w;
        (void)arg;
        apply_ui_item_style(arr, 1);
}

static void on_ui_item_out(ui_widget_t *w, ui_event_t *e, void *arg)
{
        int arr = (int)(intptr_t)e->data;

        (void)w;
        (void)arg;
        apply_ui_item_style(arr, 0);
}

static void on_ui_reset(ui_widget_t *w, ui_event_t *e, void *arg)
{
        char msg[1024];
        int keep = g_ui_sel_index;

        (void)w;
        (void)e;
        (void)arg;
        if (!espcfg_load(espcfg_sdcard(), msg, sizeof(msg))) {
                ui_text_set_content(g_ui_status, msg);
                return;
        }
        refresh_ui_list();
        if (keep >= 0 && espcfg_find_ui(keep) >= 0) {
                select_ui(espcfg_find_ui(keep));
        } else {
                ui_clear_preview();
        }
        ui_text_set_content(g_ui_status,
                            "已重载：重新读取 config.txt 并刷新预览。");
}

static void on_ui_delete(ui_widget_t *w, ui_event_t *e, void *arg)
{
        char msg[1024];
        wchar_t text[512];
        int old_arr = g_ui_sel;
        int arr;

        (void)w;
        (void)e;
        (void)arg;
        if (g_ui_sel_index < 0) {
                ui_text_set_content(g_ui_status, "请先在右侧选择一个 UI。");
                return;
        }
        swprintf(text, 512, L"确定删除 [ui:%d] 及其描述文件吗？",
                 g_ui_sel_index);
        if (MessageBoxW(app_window_hwnd(), text, L"删除 UI",
                        MB_YESNO | MB_ICONWARNING) != IDYES) {
                return;
        }
        if (!espcfg_delete_ui(g_ui_sel_index, msg, sizeof(msg))) {
                ui_text_set_content(g_ui_status, msg);
                return;
        }
        g_ui_sel = -1;
        g_ui_sel_index = -1;
        refresh_ui_list();
        if (espcfg_ui_count() > 0) {
                arr = old_arr;
                if (arr >= espcfg_ui_count()) {
                        arr = espcfg_ui_count() - 1;
                }
                if (arr < 0) {
                        arr = 0;
                }
                select_ui(arr);
        } else {
                ui_clear_preview();
        }
        ui_text_set_content(g_ui_status, msg);
}

/* ---------------- 用户事件配置 ---------------- */

static int event_command_count(const char *value)
{
        int n = 0;

        for (; value && *value; value++) {
                if (*value == '[') {
                        n++;
                }
        }
        return n;
}

static void event_set_status(const char *text)
{
        if (g_event_status) {
                ui_text_set_content(g_event_status, text);
        }
}

static ui_widget_t *event_make_input(const char *cmd)
{
        ui_widget_t *inp = make_text_input(cmd, "300px", "");

        st(inp, "height", "26px");
        st(inp, "font-size", "12px");
        st(inp, "padding", "2px 6px");
        st(inp, "margin-top", "0px");
        st(inp, "width", "auto");
        st(inp, "flex-grow", "1");
        st(inp, "min-width", "0");
        return inp;
}

static void event_input_text(ui_widget_t *inp, char *out, size_t cap)
{
        wchar_t wbuf[256];
        size_t n;

        out[0] = '\0';
        if (inp == NULL) {
                return;
        }
        n = ui_textinput_get_text_w(inp, 0, 255, wbuf);
        wbuf[n < 255 ? n : 255] = L'\0';
        if (n > 0) {
                WideCharToMultiByte(CP_UTF8, 0, wbuf, -1, out, (int)cap, NULL,
                                    NULL);
        }
}

/* 把某个事件的输入框内容拼成 [cmd],[cmd] 形式；skip>=0 时跳过一条。 */
static void event_value_from_inputs(int i, int skip, char *value, size_t cap)
{
        int k;
        char u8[700];
        char one[240];

        if (value == NULL || cap == 0) {
                return;
        }
        value[0] = '\0';
        for (k = 0; k < g_event_input_count[i]; k++) {
                if (k == skip) {
                        continue;
                }
                event_input_text(g_event_inputs[i][k], u8, sizeof(u8));
                if (u8[0] == '\0') {
                        continue;
                }
                snprintf(one, sizeof(one), "[%s]", u8);
                if (strlen(value) + strlen(one) + 2 >= cap) {
                        break;
                }
                if (value[0]) {
                        strncat(value, ",", cap - strlen(value) - 1);
                }
                strncat(value, one, cap - strlen(value) - 1);
        }
}

static void on_event_del_cmd(ui_widget_t *w, ui_event_t *e, void *arg)
{
        int code = (int)(intptr_t)e->data;
        int i = code >> 4;
        int k = code & 0xF;
        char value[640];
        char msg[512];

        (void)w;
        (void)arg;
        if (i < 0 || i >= ESPCFG_EVENT_COUNT || g_event_play_mode) {
                return;
        }
        if (k < 0 || k >= g_event_input_count[i]) {
                return;
        }
        event_value_from_inputs(i, k, value, sizeof(value));
        if (!espcfg_event_set(i, value, msg, sizeof(msg))) {
                event_set_status(msg);
                return;
        }
        refresh_event_list();
        event_set_status("已删除一条指令（已保存）。");
}

static ui_widget_t *event_make_cmd_row(int i, int cmd_index, const char *cmd,
                                       ui_widget_t **input_out)
{
        ui_widget_t *row = ui_create_widget(NULL);
        ui_widget_t *inp = event_make_input(cmd);
        ui_widget_t *del = make_delete_button(
            on_event_del_cmd, (void *)(intptr_t)((i << 4) | cmd_index));

        st(row, "display", "flex");
        st(row, "flex-direction", "row");
        st(row, "align-items", "center");
        st(row, "width", "100%");
        st(row, "margin-top", "4px");
        ui_widget_append(row, inp);
        st(del, "margin-left", "6px");
        ui_widget_append(row, del);
        if (input_out) {
                *input_out = inp;
        }
        return row;
}

static void on_event_add_cmd(ui_widget_t *w, ui_event_t *e, void *arg)
{
        int i = (int)(intptr_t)e->data;
        ui_widget_t *inp;

        (void)w;
        (void)arg;
        if (i < 0 || i >= ESPCFG_EVENT_COUNT || g_event_play_mode) {
                return;
        }
        if (g_event_input_count[i] >= 4) {
                event_set_status("每个事件最多 4 条指令。");
                return;
        }
        if (g_event_add_rows[i] == NULL) {
                return;
        }
        {
                int idx = g_event_input_count[i];
                ui_widget_t *row = event_make_cmd_row(i, idx, "", &inp);

                ui_widget_append(g_event_add_rows[i], row);
        }
        g_event_inputs[i][g_event_input_count[i]++] = inp;
        if (g_event_add_btns[i]) {
                st(g_event_add_btns[i], "display",
                   g_event_input_count[i] >= 4 ? "none" : "flex");
        }
        ui_set_focus(inp);
        ui_widget_request_reflow(g_event_add_rows[i]);
}

static void event_body_fill(int i)
{
        ui_widget_t *body = g_event_bodies[i];
        ui_widget_t *rows;
        const event_info_t *e = espcfg_event(i);
        const char *p;

        if (body == NULL) {
                return;
        }
        ui_widget_empty(body);
        g_event_add_rows[i] = NULL;
        g_event_add_btns[i] = NULL;
        g_event_input_count[i] = 0;
        rows = ui_create_widget(NULL);
        st(rows, "display", "flex");
        st(rows, "flex-direction", "column");
        st(rows, "width", "100%");
        ui_widget_append(body, rows);
        g_event_add_rows[i] = rows;

        p = e ? e->value : NULL;
        while (p && *p && g_event_input_count[i] < 4) {
                const char *a = strchr(p, '[');
                const char *b = a ? strchr(a, ']') : NULL;
                char cmd[200];
                size_t len;
                ui_widget_t *inp;

                if (a == NULL || b == NULL) {
                        break;
                }
                len = (size_t)(b - a - 1);
                if (len >= sizeof(cmd)) {
                        len = sizeof(cmd) - 1;
                }
                memcpy(cmd, a + 1, len);
                cmd[len] = '\0';
                {
                        int idx = g_event_input_count[i];
                        ui_widget_t *row =
                            event_make_cmd_row(i, idx, cmd, &inp);

                        ui_widget_append(rows, row);
                }
                g_event_inputs[i][g_event_input_count[i]++] = inp;
                p = b + 1;
        }

        if (g_event_input_count[i] < 4) {
                ui_widget_t *btn = ui_create_widget(NULL);
                ui_widget_t *lab =
                    make_text("＋ 添加指令", "12px", "fg-accent", 0);

                st(btn, "height", "24px");
                st(btn, "width", "120px");
                st(btn, "padding", "0 8px");
                st(btn, "box-sizing", "border-box");
                st(btn, "display", "flex");
                st(btn, "align-items", "center");
                st(btn, "justify-content", "center");
                st(btn, "border-radius", "6px");
                set_paint(btn, "fill-secondary");
                set_paint(btn, "edge-accent");
                st(btn, "margin-top", "4px");
                st(lab, "pointer-events", "none");
                ui_widget_append(btn, lab);
                ui_widget_on(btn, "click", on_event_add_cmd,
                             (void *)(intptr_t)i);
                ui_widget_append(body, btn);
                g_event_add_btns[i] = btn;
        }
}

static void event_collect_inputs(char *msg, size_t cap)
{
        int i;
        char value[640];

        for (i = 0; i < ESPCFG_EVENT_COUNT; i++) {
                const event_info_t *e = espcfg_event(i);

                if (e == NULL || g_event_input_count[i] <= 0) {
                        continue;
                }
                event_value_from_inputs(i, -1, value, sizeof(value));
                if (!espcfg_event_set(i, value, msg, cap)) {
                        return;
                }
        }
        if (msg && cap) {
                snprintf(msg, cap, "已保存用户事件配置。");
        }
}

static void apply_event_item_style(int i)
{
        ui_widget_t *item = g_event_items[i];

        if (item == NULL) {
                return;
        }
        if (g_event_play_mode) {
                set_paint(item, "fill-raised");
                set_paint(item, "edge-panel");
        } else if (i == g_event_sel) {
                set_paint(item, "fill-secondary-press");
                set_paint(item, "edge-accent");
        } else if (g_event_open[i]) {
                set_paint(item, "fill-raised");
                set_paint(item, "edge-accent");
        } else {
                set_paint(item, "fill-raised");
                set_paint(item, "edge-panel");
        }
}

static void event_list_clamp_scroll(void)
{
        float view_h, content_h, max_scroll;
        char top[32];

        if (g_event_list_view == NULL || g_event_list_content == NULL) {
                return;
        }
        ui_widget_reflow(g_event_list_view);
        view_h = g_event_list_view->content_box.height;
        content_h = g_event_list_content->border_box.height;
        max_scroll = content_h - view_h;
        if (max_scroll < 0) {
                max_scroll = 0;
        }
        if (g_event_scroll < 0) {
                g_event_scroll = 0;
        } else if (g_event_scroll > max_scroll) {
                g_event_scroll = max_scroll;
        }
        snprintf(top, sizeof(top), "%.0fpx", -g_event_scroll);
        st(g_event_list_content, "top", top);
}

static void on_event_list_wheel(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)arg;
        if (e->wheel.delta_y == 0) {
                return;
        }
        /* ptk 的滚轮 delta 是 ±120/格，这里按约 40px/格滚动 */
        g_event_scroll -= e->wheel.delta_y / 3.0f;
        event_list_clamp_scroll();
        e->cancel_bubble = true;
}

static void refresh_event_list(void)
{
        int i;

        for (i = 0; i < ESPCFG_EVENT_COUNT; i++) {
                const event_info_t *e = espcfg_event(i);
                char buf[256];
                int n;

                if (e == NULL || g_event_items[i] == NULL) {
                        continue;
                }
                n = event_command_count(e->value);
                snprintf(buf, sizeof(buf), "%s   [%d 条]", e->label, n);
                if (g_event_value_labels[i]) {
                        ui_text_set_content(g_event_value_labels[i], buf);
                }
                if (g_event_bodies[i]) {
                        bool open = g_event_open[i];

                        st(g_event_bodies[i], "display", open ? "flex" : "none");
                        if (open) {
                                event_body_fill(i);
                        }
                }
                apply_event_item_style(i);
        }
        event_list_clamp_scroll();
}

static void on_event_item_click(ui_widget_t *w, ui_event_t *e, void *arg)
{
        int arr = (int)(intptr_t)e->data;

        (void)w;
        (void)arg;
        if (arr < 0 || arr >= ESPCFG_EVENT_COUNT || g_event_play_mode) {
                return;
        }
        g_event_sel = arr;
        g_event_open[arr] = !g_event_open[arr];
        refresh_event_list();
}

static void event_preview_clear(void)
{
        g_ev_playing = false;
        if (g_event_preview) {
                set_canvas_blank(g_event_preview);
        }
        g_ev_cur_class[0] = '\0';
        g_ev_cur_num = -1;
}

static int event_preview_anim(const anim_info_t *a)
{
        wchar_t esp[MAX_PATH];
        wchar_t bmp[MAX_PATH];
        char err[512];
        int k;
        int made = 0;

        if (a == NULL || g_event_preview == NULL) {
                return 0;
        }
        g_ev_bmp_count = 0;
        for (k = 0; k < 1; k++) {
                if (!espcfg_frame_path(a, k, esp, MAX_PATH)) {
                        break;
                }
                swprintf(bmp, MAX_PATH, L"%ls\\ev%u_%d.bmp", g_preview_dir,
                         ++g_ev_bmp_seq, k);
                if (!animtools_esp_to_bmp(esp, bmp, err, sizeof(err))) {
                        break;
                }
                wcsncpy(g_ev_bmps[made], bmp, MAX_PATH - 1);
                g_ev_bmps[made][MAX_PATH - 1] = L'\0';
                made++;
        }
        g_ev_bmp_count = made;
        if (made <= 0) {
                return 0;
        }
        g_ev_playing = false;
        g_ev_frame = 0;
        g_ev_last = 0;
        g_ev_interval = a->t > 0 ? a->t : 100;
        g_ev_iw = a->w > 0 ? a->w : 80;
        g_ev_ih = a->h > 0 ? a->h : 80;
        set_canvas_image_240(g_event_preview, g_ev_bmps[0], g_ev_iw, g_ev_ih,
                             300);
        snprintf(g_ev_cur_class, sizeof(g_ev_cur_class), "anim");
        g_ev_cur_num = a->index;
        return 1;
}

static int event_preview_ui(int ui_index)
{
        int arr = espcfg_find_ui(ui_index);
        const ui_info_t *u = espcfg_ui(arr);
        wchar_t bmp[MAX_PATH];
        wchar_t desc[MAX_PATH];
        char err[512];
        float scale;
        int pixel;

        if (u == NULL || g_event_preview == NULL) {
                return 0;
        }
        scale = ui_get_actual_scale();
        if (scale <= 0.01f) {
                scale = 1.0f;
        }
        pixel = (int)(300.0f * scale + 0.5f);
        swprintf(bmp, MAX_PATH, L"%ls\\evu%u.bmp", g_preview_dir,
                 ++g_ev_bmp_seq);
        if (u->dir[0]) {
                if (!espcfg_ui_file_path(u, desc, MAX_PATH)) {
                        return 0;
                }
                if (!uipreview_render(desc, NULL, espcfg_sdcard(), pixel, bmp,
                                      err, sizeof(err))) {
                        return 0;
                }
        } else if (u->lab[0]) {
                wchar_t wlab[128];
                MultiByteToWideChar(CP_UTF8, 0, u->lab, -1, wlab, 128);
                if (!uipreview_render(NULL, wlab, espcfg_sdcard(), pixel, bmp,
                                      err, sizeof(err))) {
                        return 0;
                }
        } else {
                return 0;
        }
        g_ev_playing = false;
        set_canvas_image_240(g_event_preview, bmp, 240, 240, 300);
        snprintf(g_ev_cur_class, sizeof(g_ev_cur_class), "ui");
        g_ev_cur_num = ui_index;
        return 1;
}

/* 取事件里的第一条可视指令（sa/su/ul:all）做画面预览。 */
static void event_preview_run(int ev_idx)
{
        const event_info_t *e = espcfg_event(ev_idx);
        const char *p;
        char shown[160];
        int did = 0;

        shown[0] = '\0';
        if (e == NULL) {
                return;
        }
        p = e->value;
        while (*p) {
                const char *a = strchr(p, '[');
                const char *b = a ? strchr(a, ']') : NULL;
                char cmd[160];
                size_t len;
                int idx;

                if (a == NULL || b == NULL) {
                        break;
                }
                len = (size_t)(b - a - 1);
                if (len >= sizeof(cmd)) {
                        len = sizeof(cmd) - 1;
                }
                memcpy(cmd, a + 1, len);
                cmd[len] = '\0';
                if (sscanf(cmd, "sa:%d", &idx) == 1) {
                        int arr = espcfg_find_anim(idx);

                        if (arr >= 0 &&
                            event_preview_anim(espcfg_anim(arr))) {
                                snprintf(shown, sizeof(shown), "播放动画 %d",
                                         idx);
                                did = 1;
                        }
                        continue;
                }
                if (sscanf(cmd, "su:%d", &idx) == 1) {
                        if (event_preview_ui(idx)) {
                                snprintf(shown, sizeof(shown), "显示 UI %d",
                                         idx);
                                did = 1;
                        }
                        continue;
                }
                if (strcmp(cmd, "ul:all") == 0) {
                        if (g_ev_cur_num >= 0 &&
                            espcfg_is_pinned(g_ev_cur_class, g_ev_cur_num)) {
                                snprintf(shown, sizeof(shown),
                                         "ul:all 保留常加载项 %s:%d",
                                         g_ev_cur_class, g_ev_cur_num);
                                did = 1;
                        } else {
                                event_preview_clear();
                                snprintf(shown, sizeof(shown),
                                         "清空画面（ul:all）");
                                did = 1;
                        }
                        continue;
                }
                if (strncmp(cmd, "ul:", 3) == 0 &&
                    strncmp(cmd, "ul:n,", 5) != 0) {
                        char cls[8] = {0};
                        int num = -1;

                        if (sscanf(cmd, "ul:%7[a-z],%d", cls, &num) == 2 &&
                            g_ev_cur_num >= 0 &&
                            strcmp(cls, g_ev_cur_class) == 0 &&
                            num == g_ev_cur_num) {
                                if (espcfg_is_pinned(cls, num)) {
                                        snprintf(shown, sizeof(shown),
                                                 "ul:%s,%d 为常加载项，保留",
                                                 cls, num);
                                } else {
                                        event_preview_clear();
                                        snprintf(shown, sizeof(shown),
                                                 "卸载 %s:%d", cls, num);
                                }
                                did = 1;
                        }
                        continue;
                }
                if (strncmp(cmd, "ul:n,", 5) == 0) {
                        char cls[8] = {0};
                        int num = -1;

                        if (sscanf(cmd, "ul:n,%7[a-z],%d", cls, &num) == 2) {
                                if (g_ev_cur_num >= 0 &&
                                    strcmp(cls, g_ev_cur_class) == 0 &&
                                    num == g_ev_cur_num) {
                                        snprintf(shown, sizeof(shown),
                                                 "保留 %s:%d", cls, num);
                                } else if (g_ev_cur_num >= 0 &&
                                           espcfg_is_pinned(g_ev_cur_class,
                                                            g_ev_cur_num)) {
                                        snprintf(shown, sizeof(shown),
                                                 "保留常加载项 %s:%d",
                                                 g_ev_cur_class,
                                                 g_ev_cur_num);
                                } else {
                                        event_preview_clear();
                                        snprintf(shown, sizeof(shown),
                                                 "ul:n 清空非常驻资源");
                                }
                                did = 1;
                        }
                        continue;
                }
        }
        if (!did) {
                event_set_status(
                    "该事件没有可预览的 sa / su 指令（保持当前画面）。");
        } else {
                event_set_status(shown);
        }
}

static int event_parse_visual(int ev, int *idx, int *mirror, int *times,
                              int *stopv, int *cleanv, int *backv)
{
        const event_info_t *e = espcfg_event(ev);
        const char *p;

        *idx = -1;
        *mirror = 0;
        *times = 1;
        *stopv = 0;
        *cleanv = 0;
        *backv = 0;
        if (e == NULL) {
                return 0;
        }
        p = e->value;
        while (*p) {
                const char *a = strchr(p, '[');
                const char *b = a ? strchr(a, ']') : NULL;
                char cmd[200];
                size_t len;

                if (a == NULL || b == NULL) {
                        break;
                }
                len = (size_t)(b - a - 1);
                if (len >= sizeof(cmd)) {
                        len = sizeof(cmd) - 1;
                }
                memcpy(cmd, a + 1, len);
                cmd[len] = '\0';
                if (cmd[2] == ',' &&
                    (strncmp(cmd, "sa", 2) == 0 ||
                     strncmp(cmd, "su", 2) == 0 ||
                     strncmp(cmd, "pl", 2) == 0 ||
                     strncmp(cmd, "ul", 2) == 0)) {
                        cmd[2] = ':';
                }
                if (strncmp(cmd, "sa:", 3) == 0) {
                        char fields[8][64];
                        int n = 0;
                        const char *q = cmd + 3;
                        int i = 0;

                        memset(fields, 0, sizeof(fields));
                        while (*q && n < 8) {
                                i = 0;
                                while (*q && *q != ',' && i < 63) {
                                        fields[n][i++] = *q++;
                                }
                                fields[n][i] = '\0';
                                n++;
                                if (*q == ',') {
                                        q++;
                                }
                        }
                        if (n > 0) {
                                *idx = atoi(fields[0]);
                                if (n > 3) {
                                        if (strcmp(fields[3], "x") == 0) {
                                                *mirror = 1;
                                        } else if (strcmp(fields[3], "y") == 0) {
                                                *mirror = 2;
                                        } else if (strcmp(fields[3], "xy") == 0) {
                                                *mirror = 3;
                                        }
                                }
                                *times = n > 4 && fields[4][0] ? atoi(fields[4]) : 0;
                                *stopv = n > 5 && fields[5][0] ? atoi(fields[5]) : 0;
                                *cleanv = n > 6 && fields[6][0] ? atoi(fields[6]) : 0;
                                *backv = n > 7 && fields[7][0] ? 1 : 0;
                        }
                        return 1;
                }
                if (strncmp(cmd, "su:", 3) == 0) {
                        *idx = atoi(cmd + 3);
                        return 2;
                }
                p = b + 1;
        }
        return 0;
}

static void event_stop_player(void)
{
        g_ev_playing = false;
        g_ev_play_owner = 0;
}

static void event_release_prepared(void)
{
        int i, k;

        for (i = 0; i < ESPCFG_EVENT_COUNT; i++) {
                for (k = 0; k < g_ev_prep[i].count; k++) {
                        if (g_ev_prep[i].imgs[k]) {
                                ui_image_destroy(g_ev_prep[i].imgs[k]);
                        }
                }
                memset(&g_ev_prep[i], 0, sizeof(g_ev_prep[i]));
        }
}

static void event_apply_pin_state(void)
{
        int i;

        for (i = 0; i < 3; i++) {
                if (!g_pin_btns[i]) {
                        continue;
                }
                set_paint(g_pin_btns[i], g_event_play_mode ? "fill-secondary" : "fill-raised");
                set_paint(g_pin_btns[i], g_event_play_mode ? "edge-accent"
                                     : "edge-panel");
                if (g_pin_labels[i]) {
                        set_paint(g_pin_labels[i], g_event_play_mode ? "fg-title" : "fg-subtle");
                }
        }
}

static int event_prepare_all(char *err, size_t cap)
{
        float scale = ui_get_actual_scale();
        int pixel;
        int i, k;
        int count = 0;
        FILE *log;
        wchar_t logpath[MAX_PATH];

        event_release_prepared();
        if (scale <= 0.01f) {
                scale = 1.0f;
        }
        pixel = (int)(300.0f * scale + 0.5f);
        swprintf(logpath, MAX_PATH, L"%ls\\ev_prep.txt", g_preview_dir);
        log = _wfopen(logpath, L"w");
        for (i = 0; i < ESPCFG_EVENT_COUNT; i++) {
                int idx = -1, mirror = 0, times = 1;
                int stopv = 0, cleanv = 0, backv = 0;
                int kind = event_parse_visual(i, &idx, &mirror, &times,
                                              &stopv, &cleanv, &backv);

                if (log) {
                        fprintf(log, "%d kind=%d idx=%d m=%d times=%d\n", i,
                                kind, idx, mirror, times);
                }
                if (kind == 1) {
                        int arr = espcfg_find_anim(idx);
                        const anim_info_t *a = espcfg_anim(arr);
                        wchar_t esp[MAX_PATH];
                        wchar_t bmp[MAX_PATH];
                        char e2[512];
                        char u8[MAX_PATH * 3];

                        if (a == NULL) {
                                continue;
                        }
                        g_ev_prep[i].kind = 1;
                        g_ev_prep[i].w = a->w > 0 ? a->w : 80;
                        g_ev_prep[i].h = a->h > 0 ? a->h : 80;
                        g_ev_prep[i].t = a->t > 0 ? a->t : 100;
                        g_ev_prep[i].mirror = mirror;
                        g_ev_prep[i].times = times;
                        g_ev_prep[i].stop_f = stopv;
                        g_ev_prep[i].clean_f = cleanv;
                        g_ev_prep[i].back = backv;
                        for (k = 0; k < a->frames && k < MAX_FRAMES; k++) {
                                if (!espcfg_frame_path(a, k, esp, MAX_PATH)) {
                                        break;
                                }
                                swprintf(bmp, MAX_PATH,
                                         L"%ls\\pf%u_%d_%d.bmp",
                                         g_preview_dir, ++g_ev_bmp_seq, i, k);
                                if (!animtools_esp_to_bmp_mirror(
                                        esp, bmp, mirror, e2, sizeof(e2))) {
                                        break;
                                }
                                wcsncpy(g_ev_prep[i].bmps[k], bmp,
                                        MAX_PATH - 1);
                                g_ev_prep[i].bmps[k][MAX_PATH - 1] = L'\0';
                                w_to_u8_url(bmp, u8, sizeof(u8));
                                g_ev_prep[i].imgs[k] = ui_image_create(u8);
                                g_ev_prep[i].count++;
                        }
                        if (g_ev_prep[i].count > 0) {
                                count++;
                        }
                } else if (kind == 2) {
                        int arr = espcfg_find_ui(idx);
                        const ui_info_t *u = espcfg_ui(arr);
                        wchar_t bmp[MAX_PATH];
                        wchar_t desc[MAX_PATH];
                        char e2[512];
                        char u8[MAX_PATH * 3];

                        if (u == NULL) {
                                continue;
                        }
                        swprintf(bmp, MAX_PATH, L"%ls\\pu%u_%d.bmp",
                                 g_preview_dir, ++g_ev_bmp_seq, i);
                        if (u->dir[0]) {
                                if (!espcfg_ui_file_path(u, desc, MAX_PATH) ||
                                    !uipreview_render(desc, NULL,
                                                      espcfg_sdcard(), pixel,
                                                      bmp, e2, sizeof(e2))) {
                                        if (log) {
                                                fprintf(log, "  ui render fail\n");
                                        }
                                        continue;
                                }
                        } else if (u->lab[0]) {
                                wchar_t wlab[128];
                                MultiByteToWideChar(CP_UTF8, 0, u->lab, -1,
                                                    wlab, 128);
                                if (!uipreview_render(NULL, wlab,
                                                      espcfg_sdcard(), pixel,
                                                      bmp, e2, sizeof(e2))) {
                                        continue;
                                }
                        } else {
                                continue;
                        }
                        g_ev_prep[i].kind = 2;
                        g_ev_prep[i].w = 240;
                        g_ev_prep[i].h = 240;
                        g_ev_prep[i].count = 1;
                        wcsncpy(g_ev_prep[i].bmps[0], bmp, MAX_PATH - 1);
                        g_ev_prep[i].bmps[0][MAX_PATH - 1] = L'\0';
                        w_to_u8_url(bmp, u8, sizeof(u8));
                        g_ev_prep[i].imgs[0] = ui_image_create(u8);
                        count++;
                }
        }
        if (log) {
                for (i = 0; i < ESPCFG_EVENT_COUNT; i++) {
                        if (g_ev_prep[i].kind) {
                                fprintf(log, "prep %d kind=%d count=%d\n", i,
                                        g_ev_prep[i].kind,
                                        g_ev_prep[i].count);
                        }
                }
                fclose(log);
        }
        if (count > 0) {
                int spin;

                for (spin = 0; spin < 1000; spin++) {
                        int done = 0, total = 0;

                        for (i = 0; i < ESPCFG_EVENT_COUNT; i++) {
                                for (k = 0; k < g_ev_prep[i].count; k++) {
                                        if (!g_ev_prep[i].imgs[k]) {
                                                continue;
                                        }
                                        total++;
                                        if (g_ev_prep[i].imgs[k]->state ==
                                            UI_IMAGE_STATE_COMPLETE) {
                                                done++;
                                        }
                                }
                        }
                        if (done >= total) {
                                break;
                        }
                        Sleep(5);
                }
        }
        if (err && cap) {
                snprintf(err, cap, "%d 个事件已准备。", count);
        }
        return count;
}

static void event_set_stage_status(int pin, int stage)
{
        int ev = pin * 4 + (stage == 0 ? 1 : stage == 1 ? 0 : stage == 2 ? 2 : 3);
        const event_info_t *e = espcfg_event(ev);
        char buf[320];
        static const char *stage_name[4] = {"按下", "抬起", "返回", "结束"};
        static const char *pin_name[3] = {"左键", "中键", "右键"};

        if (e == NULL) {
                return;
        }
        snprintf(buf, sizeof(buf), "%s %s -> %s   %s", pin_name[pin],
                 stage_name[stage], e->label,
                 e->value[0] ? e->value : "（未绑定）");
        event_set_status(buf);
}

static void event_start_b(int pin);
static void event_start_over(int pin);
static void event_try_b(void);

static int event_start_anim(int ev, int owner)
{
        ev_prep_t *p = &g_ev_prep[ev];

        if (p->kind != 1 || p->count <= 0) {
                return 0;
        }
        g_ev_playing = true;
        g_ev_play_ev = ev;
        g_ev_play_frame = 0;
        g_ev_play_played = 0;
        g_ev_play_total = p->times > 0 ? p->count * p->times : 0;
        g_ev_play_last = 0;
        g_ev_play_owner = owner;
        g_ev_interval = p->t > 0 ? p->t : 100;
        g_ev_iw = p->w;
        g_ev_ih = p->h;
        set_canvas_image_240(g_event_canvas, p->bmps[0], p->w, p->h, 300);
        return 1;
}

static int event_show_stage(int ev, int owner)
{
        ev_prep_t *p = &g_ev_prep[ev];

        if (p->kind == 1) {
                return event_start_anim(ev, owner);
        }
        event_stop_player();
        if (p->kind == 2) {
                set_canvas_image_240(g_event_canvas, p->bmps[0], p->w, p->h,
                                     300);
        }
        return 0;
}

/* B 阶段：B 带 back 才等它播完再 O；否则立即 O */
static void event_start_b(int pin)
{
        int ev = pin * 4 + 2;
        ev_prep_t *p = &g_ev_prep[ev];
        bool wait_back = p->kind == 1 && p->count > 0 && p->back;

        event_set_stage_status(pin, 2);
        if (wait_back) {
                g_pin_state = 3;
                event_show_stage(ev, 3);
        } else {
                g_pin_state = 0;
                event_show_stage(ev, 3);
                event_start_over(pin);
        }
}

/* O 阶段：执行结束动作后序列结束（O 自己的动画继续播放） */
static void event_start_over(int pin)
{
        g_pin_state = 0;
        g_pin_u_seen = false;
        g_pin_d_back = false;
        g_pin_u_back = false;
        event_set_stage_status(pin, 3);
        event_show_stage(pin * 4 + 3, 4);
}

/* D/U 全部完成（已抬起，且带 back 的动画都播完）后才进入 B */
static void event_try_b(void)
{
        if (!g_event_play_mode) {
                return;
        }
        if (g_pin_state != 2 || !g_pin_u_seen) {
                return;
        }
        if (g_pin_d_back || g_pin_u_back) {
                return;
        }
        event_start_b(g_play_pin);
}

static void event_anim_done(void)
{
        int owner = g_ev_play_owner;

        g_ev_playing = false;
        g_ev_play_owner = 0;
        if (!g_event_play_mode) {
                return;
        }
        if (owner == 1) {
                /* D 的 back 播完；未抬起时继续循环 D 动画，避免停在最后一帧 */
                g_pin_d_back = false;
                if (g_pin_state == 1) {
                        event_start_anim(g_play_pin * 4 + 1, 1);
                } else if (g_pin_state == 2) {
                        event_try_b();
                }
        } else if (owner == 2) {
                g_pin_u_back = false;
                event_try_b();
        } else if (owner == 3) {
                event_start_over(g_play_pin);
        }
}

static void on_pin_down(ui_widget_t *w, ui_event_t *e, void *arg)
{
        int pin = (int)(intptr_t)e->data;
        ev_prep_t *p;

        (void)w;
        (void)arg;
        if (!g_event_play_mode) {
                return;
        }
        event_stop_player();
        g_pin_pressed = pin;
        g_play_pin = pin;
        g_pin_state = 1;
        g_pin_u_seen = false;
        g_pin_u_back = false;
        p = &g_ev_prep[pin * 4 + 1];
        /* D 带 back 时，播完也不能进入 B，必须等抬起 */
        g_pin_d_back = p->kind == 1 && p->count > 0 && p->back;
        event_set_stage_status(pin, 0);
        event_show_stage(pin * 4 + 1, 1);
}

static void on_pin_up(ui_widget_t *w, ui_event_t *e, void *arg)
{
        int pin = (int)(intptr_t)e->data;
        ev_prep_t *p;

        (void)w;
        (void)arg;
        if (!g_event_play_mode || g_pin_pressed != pin) {
                return;
        }
        g_pin_pressed = -1;
        g_pin_u_seen = true;
        g_pin_state = 2;
        event_set_stage_status(pin, 1);
        p = &g_ev_prep[pin * 4 + 0];
        g_pin_u_back = p->kind == 1 && p->count > 0 && p->back;
        if (p->kind != 0) {
                /* U 的画面会顶掉 D 的动画；D 的 back 不会再到来 */
                if (g_pin_d_back) {
                        g_pin_d_back = false;
                }
                event_show_stage(pin * 4 + 0, 2);
        }
        /* U 无画面时保持 D 动画继续播；无 back 的 D 直接进 B */
        event_try_b();
}

static void on_event_play(ui_widget_t *w, ui_event_t *e, void *arg)
{
        char msg[256];

        (void)w;
        (void)e;
        (void)arg;
        if (g_event_play_mode) {
                g_event_play_mode = false;
                event_stop_player();
                g_pin_state = 0;
                event_release_prepared();
                event_apply_pin_state();
                refresh_event_list();
                if (g_event_play_label) {
                        ui_text_set_content(g_event_play_label, "播放");
                }
                event_set_status("已退出播放模式，右侧配置已解锁。");
                return;
        }
        event_collect_inputs(msg, sizeof(msg));
        if (event_prepare_all(msg, sizeof(msg)) <= 0) {
                event_set_status("没有可预览的 sa / su 事件，无法进入播放模式。");
                return;
        }
        g_event_play_mode = true;
        g_pin_state = 0;
        g_ev_playing = false;
        event_apply_pin_state();
        refresh_event_list();
        if (g_event_play_label) {
                ui_text_set_content(g_event_play_label, "停止");
        }
        event_set_status("播放模式：按住/松开 L/M/R 模拟事件；右侧配置已锁定。");
}

static void on_event_reload(ui_widget_t *w, ui_event_t *e, void *arg)
{
        char msg[1024];

        (void)w;
        (void)e;
        (void)arg;
        if (g_event_play_mode) {
                g_event_play_mode = false;
                event_stop_player();
                g_pin_state = 0;
                event_release_prepared();
                if (g_event_play_label) {
                        ui_text_set_content(g_event_play_label, "播放");
                }
        }
        if (!espcfg_load(espcfg_sdcard(), msg, sizeof(msg))) {
                event_set_status(msg);
                return;
        }
        g_event_sel = -1;
        refresh_event_list();
        event_apply_pin_state();
        event_set_status("已重载 config.txt 中的用户事件。");
}

static void on_event_save(ui_widget_t *w, ui_event_t *e, void *arg)
{
        char msg[1024];

        (void)w;
        (void)e;
        (void)arg;
        event_collect_inputs(msg, sizeof(msg));
        refresh_event_list();
        event_set_status(msg);
}

static void event_frame_tick(uint64_t timestamp);
static void ed_frame_tick(uint64_t timestamp);







/* 预览框跟随鼠标：优先放在鼠标右侧；窗口右边缘放不下时放左侧。
 * 鼠标在窗口上半区时放到下方，下半区时放到上方，避免遮挡鼠标和被边框裁切。 */









/* ---------------- 动画制作 ---------------- */






/* ---------------- UI 预览 ---------------- */

static void event_frame_tick(uint64_t timestamp)
{
        g_last_frame_time = timestamp;
        if (g_ev_playing && g_event_canvas && g_ev_play_ev >= 0) {
                ev_prep_t *p = &g_ev_prep[g_ev_play_ev];

                if (p->count > 0) {
                        if (g_ev_play_last == 0) {
                                g_ev_play_last = timestamp;
                        } else if (timestamp - g_ev_play_last >=
                                   (uint64_t)g_ev_interval) {
                                g_ev_play_last = timestamp;
                                g_ev_play_frame =
                                    (g_ev_play_frame + 1) % p->count;
                                g_ev_play_played++;
                                set_canvas_image_240(g_event_canvas,
                                                     p->bmps[g_ev_play_frame],
                                                     p->w, p->h, 300);
                                if (g_ev_play_total > 0 &&
                                    g_ev_play_played >= g_ev_play_total) {
                                        if (p->back &&
                                            g_ev_play_owner != 4) {
                                                event_anim_done();
                                        } else if (p->clean_f > 0) {
                                                set_canvas_blank(
                                                    g_event_canvas);
                                                g_ev_playing = false;
                                        } else if (p->stop_f > 0) {
                                                int sf = p->stop_f;
                                                if (sf >= p->count) {
                                                        sf = p->count - 1;
                                                }
                                                set_canvas_image_240(
                                                    g_event_canvas,
                                                    p->bmps[sf], p->w,
                                                    p->h, 300);
                                                g_ev_playing = false;
                                        } else {
                                                g_ev_play_played = 0;
                                        }
                                }
                        }
                }
        }
}

static void on_event_editor_open(ui_widget_t *w, ui_event_t *e, void *arg);

/* ---------------- 指令编辑器（浮窗） ---------------- */

static void ed_rebuild(void);
static void ed_build_sa(void);
static void ed_build_ml(void);
static void ed_build_su(void);
static void ed_build_res(void);
static void ed_build_cn(void);
static void ed_build_misc(void);
static void ed_update_canvas(void);
static void ed_reset_inputs(void);
static void ed_defaults(void);

static void on_ed_btn_over(ui_widget_t *w, ui_event_t *e, void *arg)
{
        int primary = (int)(intptr_t)e->data;

        (void)arg;
        set_paint(w, primary ? "fill-accent-hover" : "fill-secondary-hover");
}

static void on_ed_btn_out(ui_widget_t *w, ui_event_t *e, void *arg)
{
        int primary = (int)(intptr_t)e->data;

        (void)arg;
        set_paint(w, primary ? "fill-accent" : "fill-secondary");
}

static ui_widget_t *ed_button(const char *text, ui_event_handler_t cb,
                              void *data, int primary)
{
        ui_widget_t *b = ui_create_widget(NULL);
        ui_widget_t *l = make_text(text, "15px",
                                   primary ? "fg-white" : "fg-title", 0);

        st(b, "height", "32px");
        st(b, "padding", "0 18px");
        st(b, "box-sizing", "border-box");
        st(b, "display", "flex");
        st(b, "align-items", "center");
        st(b, "justify-content", "center");
        st(b, "border-radius", "4px");
        set_paint(b, primary ? "fill-accent" : "fill-secondary");
        st(b, "border", "none");
        st(l, "pointer-events", "none");
        ui_widget_append(b, l);
        if (cb) {
                ui_widget_on(b, "click", cb, data);
        }
        ui_widget_on(b, "mouseover", on_ed_btn_over,
                     (void *)(intptr_t)primary);
        ui_widget_on(b, "mouseout", on_ed_btn_out,
                     (void *)(intptr_t)primary);
        return b;
}

static ui_widget_t *ed_row(void)
{
        ui_widget_t *row = ui_create_widget(NULL);

        st(row, "display", "flex");
        st(row, "flex-direction", "row");
        st(row, "align-items", "center");
        st(row, "margin-top", "6px");
        return row;
}

static void ed_labeled_input(ui_widget_t *row, const char *label,
                             const char *value, const char *width,
                             ui_widget_t **input_out)
{
        ui_widget_t *lab = make_text(label, "14px", "fg-body", 0);

        st(lab, "width", "86px");
        st(lab, "flex-shrink", "0");
        ui_widget_append(row, lab);
        *input_out = make_text_input(value, width, "");
        st(*input_out, "flex-shrink", "0");
        ui_widget_append(row, *input_out);
}

static void on_ed_close(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)e;
        (void)arg;
        g_ed_open = false;
        if (g_editor_standalone) {
                app_window_close();
                return;
        }
        if (g_ed_window) {
                ptk_window_hide(g_ed_window);
        }
}

static void on_ed_back(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)e;
        (void)arg;
        if (g_ed_step == ED_STEP_RESULT) {
                g_ed_step = ED_STEP_PARAMS;
        } else if (g_ed_step == ED_STEP_PARAMS) {
                g_ed_step = ED_STEP_KIND;
        } else {
                on_ed_close(w, e, arg);
                return;
        }
        ed_rebuild();
}

static void copy_clipboard(const char *utf8)
{
        wchar_t *w = NULL;
        int n;

        n = MultiByteToWideChar(CP_UTF8, 0, utf8 ? utf8 : "", -1, NULL, 0);
        if (n <= 0) {
                return;
        }
        w = (wchar_t *)malloc(sizeof(wchar_t) * (size_t)n);
        if (w == NULL) {
                return;
        }
        MultiByteToWideChar(CP_UTF8, 0, utf8, -1, w, n);
        if (OpenClipboard(app_window_hwnd())) {
                HGLOBAL h;
                void *p;

                EmptyClipboard();
                h = GlobalAlloc(GMEM_MOVEABLE,
                                sizeof(wchar_t) * (size_t)n);
                if (h) {
                        p = GlobalLock(h);
                        if (p) {
                                memcpy(p, w, sizeof(wchar_t) * (size_t)n);
                                GlobalUnlock(h);
                                SetClipboardData(CF_UNICODETEXT, h);
                        }
                }
                CloseClipboard();
        }
        free(w);
}

static void on_ed_copy(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)e;
        (void)arg;
        copy_clipboard(g_ed_cmd);
        ui_text_set_content(g_ed_status, "已复制指令到剪贴板。");
}

static void on_ed_bind(ui_widget_t *w, ui_event_t *e, void *arg)
{
        char msg[1024];

        (void)w;
        (void)e;
        (void)arg;
        if (g_event_sel < 0) {
                ui_text_set_content(g_ed_status,
                                    "请先在页面选择一个用户事件。");
                return;
        }
        if (espcfg_event_append(g_event_sel, g_ed_cmd, msg, sizeof(msg))) {
                refresh_event_list();
                ui_text_set_content(g_ed_status, msg);
        } else {
                ui_text_set_content(g_ed_status, msg);
        }
}

static void on_ed_kind_click(ui_widget_t *w, ui_event_t *e, void *arg)
{
        int kind = (int)(intptr_t)e->data;

        (void)w;
        (void)arg;
        g_ed_kind = kind;
        g_ed_step = ED_STEP_PARAMS;
        ed_rebuild();
}

static void ed_build_kind_step(void)
{
        static const char *names[6] = {
            "动画播放  sa", "LVGL 组件  ml", "显示 UI  su",
            "资源预加载/卸载  pl/ul", "系统指令  cn", "其它  ef/sa/sr/ev",
        };
        ui_widget_t *title;
        ui_widget_t *hint;
        ui_widget_t *grid;
        int i;

        title = make_text("选择指令类型", "20px", "fg-title", 1);
        ui_widget_append(g_ed_body, title);
        hint = make_text("选择类型后按协议填写参数；动画/组件可拖动定位，"
                         "最后生成指令并复制或绑定。",
                         "14px", "fg-body", 0);
        make_wrap(hint);
        st(hint, "width", "100%");
        st(hint, "margin-top", "8px");
        ui_widget_append(g_ed_body, hint);

        grid = ui_create_widget(NULL);
        st(grid, "display", "flex");
        st(grid, "flex-direction", "column");
        st(grid, "margin-top", "14px");
        ui_widget_append(g_ed_body, grid);
        for (i = 0; i < 6; i++) {
                ui_widget_t *b =
                    ed_button(names[i], on_ed_kind_click,
                              (void *)(intptr_t)i, i == 0);
                st(b, "width", "100%");
                st(b, "height", "42px");
                st(b, "flex-shrink", "0");
                st(b, "margin-bottom", "8px");
                ui_widget_append(grid, b);
        }
}

static void ed_build_result_step(void)
{
        ui_widget_t *title;
        ui_widget_t *box;
        ui_widget_t *code;
        ui_widget_t *row;
        ui_widget_t *note;
        char buf[256];
        const event_info_t *ev = espcfg_event(g_event_sel);

        title = make_text("生成的指令", "20px", "fg-title", 1);
        ui_widget_append(g_ed_body, title);

        box = ui_create_widget(NULL);
        st(box, "width", "100%");
        st(box, "box-sizing", "border-box");
        st(box, "margin-top", "10px");
        st(box, "padding", "12px");
        set_paint(box, "edge-input");
        st(box, "border-radius", "8px");
        set_paint(box, "fill-raised");
        ui_widget_append(g_ed_body, box);
        code = make_text(g_ed_cmd, "17px", "fg-accent", 1);
        make_wrap(code);
        st(code, "width", "100%");
        ui_widget_append(box, code);

        row = ed_row();
        st(row, "margin-top", "14px");
        ui_widget_append(g_ed_body, row);
        ui_widget_append(row, ed_button("复制指令", on_ed_copy, NULL, 1));
        {
                ui_widget_t *b = ed_button("绑定到选中事件", on_ed_bind, NULL, 0);
                st(b, "margin-left", "10px");
                ui_widget_append(row, b);
        }

        if (ev) {
                snprintf(buf, sizeof(buf), "绑定目标：%s  %s", ev->key,
                         ev->label);
        } else {
                snprintf(buf, sizeof(buf), "绑定目标：未选择事件");
        }
        note = make_text(buf, "14px", "fg-body", 0);
        st(note, "margin-top", "12px");
        ui_widget_append(g_ed_body, note);
        note = make_text(
            "提示：固件每个事件最多 4 条动作，单条动作上限 80 字符；"
            "超过时请复制指令后通过其它方式使用。",
            "13px", "fg-subtle", 0);
        make_wrap(note);
        st(note, "width", "100%");
        st(note, "margin-top", "6px");
        ui_widget_append(g_ed_body, note);
}

static void on_ed_title_down(ui_widget_t *w, ui_event_t *e, void *arg);
static void on_ed_title_move(ui_widget_t *w, ui_event_t *e, void *arg);
static void on_ed_title_up(ui_widget_t *w, ui_event_t *e, void *arg);
static void on_ed_min(ui_widget_t *w, ui_event_t *e, void *arg);

static void on_titlebar_drag(ui_widget_t *w, ui_event_t *e, void *arg);

static void ed_build_chrome(void)
{
        ui_widget_t *titlebar;
        ui_widget_t *title_drag;
        ui_widget_t *btns;
        ui_widget_t *title;
        ui_widget_t *back;
        ui_widget_t *min_btn;
        ui_widget_t *close;

        titlebar = ui_create_widget(NULL);
        st(titlebar, "height", "44px");
        st(titlebar, "width", "100%");
        st(titlebar, "flex-shrink", "0");
        st(titlebar, "box-sizing", "border-box");
        st(titlebar, "display", "flex");
        st(titlebar, "align-items", "center");
        st(titlebar, "padding", "0 10px");
        set_paint(titlebar, "fill-chrome");
        set_paint(titlebar, "bottom-divider");
        st(titlebar, "border-radius", "0px");
        st(titlebar, "position", "relative");
        ui_widget_append(g_ed_win, titlebar);

        st(titlebar, "justify-content", "space-between");
        title_drag = ui_create_widget(NULL);
        st(title_drag, "display", "flex");
        st(title_drag, "align-items", "center");
        st(title_drag, "height", "100%");
        st(title_drag, "flex-grow", "1");
        st(title_drag, "min-width", "0");
        st(title_drag, "padding-left", "8px");
        title = make_text("指令编辑器", "18px", "fg-title", 1);
        st(title, "pointer-events", "none");
        ui_widget_append(title_drag, title);
        if (g_editor_standalone) {
                ui_widget_on(title_drag, "mousedown", on_titlebar_drag, NULL);
        } else {
                ui_widget_on(title_drag, "mousedown", on_ed_title_down, NULL);
                ui_widget_on(title_drag, "mousemove", on_ed_title_move, NULL);
                ui_widget_on(title_drag, "mouseup", on_ed_title_up, NULL);
        }
        ui_widget_append(titlebar, title_drag);
        btns = ui_create_widget(NULL);
        st(btns, "display", "flex");
        st(btns, "align-items", "center");
        st(btns, "flex-shrink", "0");
        ui_widget_append(titlebar, btns);
        if (g_editor_standalone) {
                ui_widget_append(btns, make_theme_button());
        }
        back = ed_button("后退", on_ed_back, NULL, 0);
        st(back, "height", "32px");
        st(back, "margin-right", "8px");
        st(back, "display", "none");
        st(back, "flex-shrink", "0");
        ui_widget_append(btns, back);
        g_ed_back_btn = back;
        min_btn = theme_box("pp-editor-control");
        ui_widget_append(min_btn, make_icon(ICON_MINIMIZE, 15, "fg-title"));
        ui_widget_on(min_btn, "click", on_ed_min, NULL);
        ui_widget_append(btns, min_btn);
        close = theme_box("pp-editor-control");
        ui_widget_add_class(close, "pp-editor-close");
        ui_widget_append(close, make_icon(ICON_CLOSE, 16, "fg-title"));
        ui_widget_on(close, "click", on_ed_close, NULL);
        ui_widget_append(btns, close);

        g_ed_body = ui_create_widget(NULL);
        st(g_ed_body, "display", "flex");
        st(g_ed_body, "flex-direction", "column");
        st(g_ed_body, "width", "100%");
        st(g_ed_body, "height", "520px");
        st(g_ed_body, "flex-shrink", "0");
        st(g_ed_body, "box-sizing", "border-box");
        st(g_ed_body, "padding", "14px 16px");
        ui_widget_append(g_ed_win, g_ed_body);

        g_ed_status = make_text("", "13px", "fg-body", 0);
        make_wrap(g_ed_status);
        st(g_ed_status, "width", "100%");
        st(g_ed_status, "height", "46px");
        st(g_ed_status, "box-sizing", "border-box");
        st(g_ed_status, "padding", "8px 14px");
        set_paint(g_ed_status, "top-divider");
        st(g_ed_status, "flex-shrink", "0");
        ui_widget_append(g_ed_win, g_ed_status);
}

static void ed_build_content(void)
{
        ui_widget_empty(g_ed_body);
        g_ed_playing = false;
        ed_reset_inputs();
        g_ed_canvas = NULL;
        g_ed_res = NULL;
        g_ed_res_text = NULL;
        g_ed_coord = NULL;
        if (g_ed_back_btn) {
                st(g_ed_back_btn, "display",
                   g_ed_step == ED_STEP_KIND ? "none" : "flex");
        }
        if (g_ed_step == ED_STEP_KIND) {
                ed_build_kind_step();
        } else if (g_ed_step == ED_STEP_RESULT) {
                ed_build_result_step();
        } else {
                switch (g_ed_kind) {
                case ED_K_SA:
                        ed_build_sa();
                        break;
                case ED_K_ML:
                        ed_build_ml();
                        break;
                case ED_K_SU:
                        ed_build_su();
                        break;
                case ED_K_RES:
                        ed_build_res();
                        break;
                case ED_K_CN:
                        ed_build_cn();
                        break;
                default:
                        ed_build_misc();
                        break;
                }
        }

        if (g_ed_body) {
                ui_widget_request_refresh_children(g_ed_body);
        }
        if (g_ed_status) {
                if (g_ed_step == ED_STEP_KIND) {
                        ui_text_set_content(g_ed_status, "选择指令类型。");
                } else if (g_ed_step == ED_STEP_RESULT) {
                        ui_text_set_content(g_ed_status,
                                            "已生成指令，可复制或绑定到选中事件。");
                } else {
                        ui_text_set_content(g_ed_status,
                                            "填写参数，生成指令后可复制或绑定。");
                }
        }
}

static LRESULT CALLBACK ed_wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

static void ed_recreate_window(void)
{
        float scale = ui_get_actual_scale();
        int w, h;
        HWND hwnd;

        if (g_ed_window) {
                ptk_window_get_position(g_ed_window, &g_ed_win_x, &g_ed_win_y);
                /* 销毁旧窗口/控件树在某些 LCUI 状态下会闪退；隐藏旧窗口，
                 * 新建一个窗口承载当前步骤，旧窗口留待进程退出时回收。 */
                ptk_window_hide(g_ed_window);
                g_ed_window = NULL;
                g_ed_win = NULL;
        }
        if (scale <= 0.01f) {
                scale = 1.0f;
        }
        w = (int)(860.0f * scale + 0.5f);
        h = (int)(650.0f * scale + 0.5f);
        g_ed_window = ptk_window_create(L"指令编辑器", g_ed_win_x,
                                        g_ed_win_y, w, h, NULL);
        if (g_ed_window == NULL) {
                return;
        }
        g_ed_win = ui_create_widget(NULL);
        set_theme_root(g_ed_win);
        st(g_ed_win, "width", "860px");
        st(g_ed_win, "height", "650px");
        st(g_ed_win, "box-sizing", "border-box");
        st(g_ed_win, "display", "flex");
        st(g_ed_win, "flex-direction", "column");
        set_paint(g_ed_win, "fill-surface");
        set_paint(g_ed_win, "edge-window");
        ed_build_chrome();
        ed_build_content();
        ui_server_connect(g_ed_win, g_ed_window);
        ptk_window_set_size(g_ed_window, w, h);
        hwnd = (HWND)ptk_window_get_handle(g_ed_window);
        if (hwnd) {
                LONG_PTR style;
                LONG_PTR ex_style;

                style = GetWindowLongPtrW(hwnd, GWL_STYLE);
                style &= ~(WS_CAPTION | WS_BORDER | WS_DLGFRAME |
                           WS_OVERLAPPED);
                style |= WS_POPUP | WS_THICKFRAME | WS_MINIMIZEBOX |
                         WS_MAXIMIZEBOX | WS_SYSMENU | WS_CLIPCHILDREN;
                SetWindowLongPtrW(hwnd, GWL_STYLE, style);
                ex_style = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
                ex_style |= WS_EX_APPWINDOW;
                ex_style &= ~(WS_EX_TOOLWINDOW | WS_EX_WINDOWEDGE |
                              WS_EX_CLIENTEDGE | WS_EX_DLGMODALFRAME);
                SetWindowLongPtrW(hwnd, GWL_EXSTYLE, ex_style);
                g_ed_old_proc = (WNDPROC)SetWindowLongPtrW(
                    hwnd, GWLP_WNDPROC, (LONG_PTR)ed_wndproc);
                SetWindowPos(hwnd, NULL, 0, 0, 0, 0,
                             SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER |
                                 SWP_NOACTIVATE | SWP_FRAMECHANGED);
                SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0,
                             SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        }
        ptk_window_show(g_ed_window);
        ptk_window_activate(g_ed_window);
}

static void ed_rebuild(void)
{
        if (g_editor_standalone) {
                ed_build_content();
                return;
        }
        g_ed_rebuild_pending = true;
        if (g_ed_window == NULL) {
                g_ed_rebuild_pending = false;
                ed_recreate_window();
        }
}

static void ed_open(void)
{
        if (g_event_sel < 0 && espcfg_event_count() > 0) {
                g_event_sel = 0;
                refresh_event_list();
        }
        g_ed_open = true;
        g_ed_step = ED_STEP_KIND;
        g_ed_cmd[0] = '\0';
        ed_defaults();
        if (g_ed_status) {
                ui_text_set_content(g_ed_status, "");
        }
        if (g_ed_window) {
                ptk_window_hide(g_ed_window);
        }
        ed_rebuild();
}

static void on_event_editor_open(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)e;
        (void)arg;
        ed_open();
}

/* ---------------- 指令编辑器：参数/画布 ---------------- */

static void ed_reset_inputs(void)
{
        g_ed_in_x = g_ed_in_y = NULL;
        g_ed_in_times = g_ed_in_stop = g_ed_in_clean = NULL;
        g_ed_in_num = g_ed_in_text = g_ed_in_color = NULL;
        g_ed_in_bg = g_ed_in_src = g_ed_in_points = NULL;
        g_ed_in_w = g_ed_in_h = g_ed_in_font = g_ed_in_radius = NULL;
        g_ed_in_dx = g_ed_in_dy = g_ed_in_ms = NULL;
        g_ed_in_delay = g_ed_in_repeat = g_ed_in_akms = NULL;
        g_ed_in_rtc = g_ed_in_ev = NULL;
}

static ui_widget_t *ed_choice(const char *text, int selected,
                              ui_event_handler_t cb, void *data)
{
        ui_widget_t *b = ed_button(text, cb, data, selected);

        st(b, "height", "27px");
        st(b, "padding", "0 8px");
        st(b, "margin-right", "5px");
        st(b, "margin-bottom", "4px");
        st(b, "flex-shrink", "0");
        return b;
}

static void ed_cur_size(int *w, int *h)
{
        if (g_ed_kind == ED_K_SA) {
                const anim_info_t *a = espcfg_anim(g_ed_sa_anim);

                *w = a && a->w > 0 ? a->w : 80;
                *h = a && a->h > 0 ? a->h : 80;
        } else if (g_ed_kind == ED_K_ML) {
                *w = g_ed_ml_w > 0 ? g_ed_ml_w : 80;
                *h = g_ed_ml_h > 0 ? g_ed_ml_h : 40;
        } else {
                *w = 80;
                *h = 80;
        }
}

static void ed_sa_center(void)
{
        const anim_info_t *a = espcfg_anim(g_ed_sa_anim);
        int w = a && a->w > 0 ? a->w : 80;
        int h = a && a->h > 0 ? a->h : 80;

        g_ed_x = (240 - w) / 2;
        g_ed_y = (240 - h) / 2;
        if (g_ed_x < 0) g_ed_x = 0;
        if (g_ed_y < 0) g_ed_y = 0;
}

static void ed_prepare_sa_frames(void)
{
        const anim_info_t *a = espcfg_anim(g_ed_sa_anim);
        wchar_t esp[MAX_PATH];
        wchar_t bmp[MAX_PATH];
        char err[512];
        int k;
        int made = 0;

        g_ed_sa_bmp[0] = L'\0';
        g_ed_frame_count = 0;
        if (a == NULL) {
                return;
        }
        for (k = 0; k < a->frames && k < MAX_FRAMES; k++) {
                if (!espcfg_frame_path(a, k, esp, MAX_PATH)) {
                        break;
                }
                swprintf(bmp, MAX_PATH, L"%ls\\e%u_%d.bmp", g_preview_dir,
                         ++g_ed_bmp_seq, k);
                if (!animtools_esp_to_bmp(esp, bmp, err, sizeof(err))) {
                        break;
                }
                wcsncpy(g_ed_frames[made], bmp, MAX_PATH - 1);
                g_ed_frames[made][MAX_PATH - 1] = L'\0';
                made++;
        }
        g_ed_frame_count = made;
        if (made > 0) {
                wcsncpy(g_ed_sa_bmp, g_ed_frames[0], MAX_PATH - 1);
                g_ed_sa_bmp[MAX_PATH - 1] = L'\0';
        }
}

static float ed_path_value(int path, float p)
{
        if (p < 0) p = 0;
        if (p > 1) p = 1;
        switch (path % 7) {
        case 1:
                return p * p;
        case 2:
                return 1.0f - (1.0f - p) * (1.0f - p);
        case 3:
                return p < 0.5f ? 2.0f * p * p
                                : 1.0f - 2.0f * (1.0f - p) * (1.0f - p);
        case 4:
                return 1.0f + 2.70158f * (p - 1) * (p - 1) * (p - 1) +
                       1.70158f * (p - 1) * (p - 1);
        case 5: {
                float t = p;
                if (t < 1.0f / 2.75f) {
                        return 7.5625f * t * t;
                } else if (t < 2.0f / 2.75f) {
                        t -= 1.5f / 2.75f;
                        return 7.5625f * t * t + 0.75f;
                } else if (t < 2.5f / 2.75f) {
                        t -= 2.25f / 2.75f;
                        return 7.5625f * t * t + 0.9375f;
                }
                t -= 2.625f / 2.75f;
                return 7.5625f * t * t + 0.984375f;
        }
        case 6:
                return p < 1.0f ? 0.0f : 1.0f;
        default:
                return p;
        }
}

static void ed_frame_tick(uint64_t timestamp)
{
        if (g_ed_rebuild_pending) {
                g_ed_rebuild_pending = false;
                ed_recreate_window();
        }
        char buf[32];

        if (!g_ed_playing || g_ed_res == NULL) {
                return;
        }
        if (g_ed_kind == ED_K_SA) {
                const anim_info_t *a = espcfg_anim(g_ed_sa_anim);
                int t = a && a->t > 0 ? a->t : 100;

                if (g_ed_frame_count <= 0) {
                        return;
                }
                if (g_ed_play_last == 0) {
                        g_ed_play_last = timestamp;
                        return;
                }
                if (timestamp - g_ed_play_last < (uint64_t)t) {
                        return;
                }
                g_ed_play_last = timestamp;
                g_ed_play_frame =
                    (g_ed_play_frame + 1) % g_ed_frame_count;
                set_bg_image(g_ed_res, g_ed_frames[g_ed_play_frame]);
                st(g_ed_res, "background-size", "100% 100%");
        } else if (g_ed_kind == ED_K_ML) {
                float elapsed;
                float p;
                float q;
                int nx, ny;

                if (g_ed_ml_mov == 0) {
                        return;
                }
                if (g_ed_ml_play_start == 0) {
                        g_ed_ml_play_start = timestamp;
                        g_ed_ml_play_x = g_ed_x;
                        g_ed_ml_play_y = g_ed_y;
                        return;
                }
                elapsed = (float)(timestamp - g_ed_ml_play_start) -
                          (float)g_ed_ml_delay;
                if (elapsed < 0) {
                        return;
                }
                p = g_ed_ml_ms > 0 ? elapsed / (float)g_ed_ml_ms : 1.0f;
                if (p > 1.0f) {
                        p = 1.0f;
                }
                q = ed_path_value(g_ed_ml_path, p);
                if (g_ed_ml_mov == 1) {
                        nx = g_ed_ml_play_x + (int)(g_ed_ml_dx * q);
                        ny = g_ed_ml_play_y + (int)(g_ed_ml_dy * q);
                } else {
                        nx = g_ed_ml_play_x +
                             (int)((g_ed_ml_dx - g_ed_ml_play_x) * q);
                        ny = g_ed_ml_play_y +
                             (int)((g_ed_ml_dy - g_ed_ml_play_y) * q);
                }
                snprintf(buf, sizeof(buf), "%.1fpx", nx * 1.25f);
                st(g_ed_res, "left", buf);
                snprintf(buf, sizeof(buf), "%.1fpx", ny * 1.25f);
                st(g_ed_res, "top", buf);
                if (p >= 1.0f) {
                        if (g_ed_ml_repeat <= 0) {
                                g_ed_ml_play_start = timestamp;
                                g_ed_ml_play_x = g_ed_x;
                                g_ed_ml_play_y = g_ed_y;
                        } else {
                                g_ed_playing = false;
                        }
                }
        }
}

static void on_ed_play_preview(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)e;
        (void)arg;
        if (g_ed_playing) {
                g_ed_playing = false;
                ed_update_canvas();
                ui_text_set_content(g_ed_status, "预览已停止。");
                return;
        }
        if (g_ed_kind == ED_K_SA) {
                if (g_ed_frame_count <= 0) {
                        ed_prepare_sa_frames();
                }
                if (g_ed_frame_count <= 0) {
                        ui_text_set_content(g_ed_status, "没有可预览的动画帧。");
                        return;
                }
                g_ed_playing = true;
                g_ed_play_frame = 0;
                g_ed_play_last = 0;
                set_bg_image(g_ed_res, g_ed_frames[0]);
                st(g_ed_res, "background-size", "100% 100%");
                ui_text_set_content(g_ed_status,
                                    "动画预览中，再次点击停止。");
        } else if (g_ed_kind == ED_K_ML) {
                if (g_ed_ml_mov == 0) {
                        ui_text_set_content(g_ed_status,
                                            "mov=none，无移动可预览。");
                        return;
                }
                g_ed_playing = true;
                g_ed_ml_play_start = 0;
                g_ed_ml_play_x = g_ed_x;
                g_ed_ml_play_y = g_ed_y;
                ui_text_set_content(g_ed_status,
                                    "mov 预览中，再次点击停止。");
        }
}

static void ed_update_canvas(void)
{
        int w, h;
        float sc = 300.0f / 240.0f;
        char buf[96];

        if (g_ed_res == NULL) {
                return;
        }
        ed_cur_size(&w, &h);
        snprintf(buf, sizeof(buf), "%.1fpx", g_ed_x * sc);
        st(g_ed_res, "left", buf);
        snprintf(buf, sizeof(buf), "%.1fpx", g_ed_y * sc);
        st(g_ed_res, "top", buf);
        snprintf(buf, sizeof(buf), "%.1fpx", w * sc);
        st(g_ed_res, "width", buf);
        snprintf(buf, sizeof(buf), "%.1fpx", h * sc);
        st(g_ed_res, "height", buf);

        if (g_ed_kind == ED_K_SA) {
                if (g_ed_sa_bmp[0]) {
                        set_bg_image(g_ed_res, g_ed_sa_bmp);
                        st(g_ed_res, "background-size", "100% 100%");
                        st(g_ed_res, "background-color", "transparent");
                } else {
                        st(g_ed_res, "background-image", "none");
                        st(g_ed_res, "background-color", "#334455");
                }
        } else {
                static const char *kinds[] = {
                    "label", "rect", "image", "bar",
                    "arc",   "line", "button",
                };
                const char *k = g_ed_ml_kind >= 0 && g_ed_ml_kind < 7
                                    ? kinds[g_ed_ml_kind]
                                    : "rect";
                char bg[32];

                snprintf(bg, sizeof(bg), "#%s", g_ed_ml_bg);
                st(g_ed_res, "background-image", "none");
                if (g_ed_ml_kind == 0) {
                        st(g_ed_res, "background-color", "transparent");
                } else if (g_ed_ml_kind == 1 || g_ed_ml_kind == 6) {
                        st(g_ed_res, "background-color", bg);
                } else if (g_ed_ml_kind == 4) {
                        st(g_ed_res, "background-color", "#2c3846");
                } else if (g_ed_ml_kind == 5) {
                        st(g_ed_res, "background-color", "#4aa3ff");
                } else {
                        st(g_ed_res, "background-color", "#2c3846");
                }
                if (g_ed_ml_kind == 4) {
                        snprintf(buf, sizeof(buf), "%.1fpx",
                                 (w < h ? w : h) * sc / 2);
                        st(g_ed_res, "border-radius", buf);
                } else {
                        st(g_ed_res, "border-radius", "6px");
                }
                (void)k;
        }
        if (g_ed_coord) {
                snprintf(buf, sizeof(buf), "x=%d   y=%d", g_ed_x, g_ed_y);
                ui_text_set_content(g_ed_coord, buf);
        }
        if (g_ed_res_text) {
                const char *label = "";
                if (g_ed_kind == ED_K_SA) {
                        label = "";
                } else if (g_ed_ml_kind == 0 || g_ed_ml_kind == 6) {
                        label = g_ed_ml_text;
                } else if (g_ed_ml_kind == 2) {
                        label = "image";
                } else {
                        static const char *names[] = {
                            "", "", "image", "bar", "arc", "line", "",
                        };
                        label = names[g_ed_ml_kind % 7];
                }
                ui_text_set_content(g_ed_res_text, label);
                st(g_ed_res_text, "display", label[0] ? "block" : "none");
        }
}

static void ed_canvas_local(ui_event_t *e, float *lx, float *ly)
{
        float ox = 0, oy = 0;

        ui_widget_get_offset(g_ed_canvas, NULL, &ox, &oy);
        *lx = e->mouse.x - ox;
        *ly = e->mouse.y - oy;
}

static void on_ed_canvas_down(ui_widget_t *w, ui_event_t *e, void *arg)
{
        float lx, ly;
        float dev_x, dev_y;

        (void)w;
        (void)arg;
        if (g_ed_canvas == NULL) {
                return;
        }
        ed_canvas_local(e, &lx, &ly);
        dev_x = lx * 240.0f / 300.0f;
        dev_y = ly * 240.0f / 300.0f;
        g_ed_drag = true;
        g_ed_drag_dx = dev_x - (float)g_ed_x;
        g_ed_drag_dy = dev_y - (float)g_ed_y;
}

static void on_ed_canvas_move(ui_widget_t *w, ui_event_t *e, void *arg)
{
        float lx, ly;
        float dev_x, dev_y;

        (void)w;
        (void)arg;
        if (!g_ed_drag || g_ed_canvas == NULL) {
                return;
        }
        ed_canvas_local(e, &lx, &ly);
        dev_x = lx * 240.0f / 300.0f - g_ed_drag_dx;
        dev_y = ly * 240.0f / 300.0f - g_ed_drag_dy;
        if (dev_x < 0) dev_x = 0;
        if (dev_x > 240) dev_x = 240;
        if (dev_y < 0) dev_y = 0;
        if (dev_y > 240) dev_y = 240;
        g_ed_x = (int)(dev_x + 0.5f);
        g_ed_y = (int)(dev_y + 0.5f);
        if (g_ed_in_x) set_int_input(g_ed_in_x, g_ed_x);
        if (g_ed_in_y) set_int_input(g_ed_in_y, g_ed_y);
        ed_update_canvas();
}

static void on_ed_canvas_up(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)e;
        (void)arg;
        g_ed_drag = false;
}

static ui_widget_t *ed_make_canvas(void)
{
        ui_widget_t *canvas = ui_create_widget(NULL);
        ui_widget_t *res;

        st(canvas, "width", "300px");
        st(canvas, "height", "300px");
        st(canvas, "box-sizing", "border-box");
        st(canvas, "position", "relative");
        st(canvas, "background-color", "#000000");
        st(canvas, "border", "1px solid #444444");
        st(canvas, "border-radius", "10px");
        st(canvas, "flex-shrink", "0");

        res = ui_create_widget(NULL);
        st(res, "position", "absolute");
        st(res, "left", "0px");
        st(res, "top", "0px");
        st(res, "width", "60px");
        st(res, "height", "60px");
        st(res, "pointer-events", "none");
        st(res, "border", "1px dashed #7fb0ff");
        st(res, "box-sizing", "border-box");
        ui_widget_append(canvas, res);
        g_ed_res = res;
        g_ed_res_text = make_text("", "12px", "fg-white", 0);
        st(g_ed_res_text, "position", "absolute");
        st(g_ed_res_text, "left", "4px");
        st(g_ed_res_text, "top", "2px");
        st(g_ed_res_text, "pointer-events", "none");
        ui_widget_append(res, g_ed_res_text);

        ui_widget_on(canvas, "mousedown", on_ed_canvas_down, NULL);
        ui_widget_on(canvas, "mousemove", on_ed_canvas_move, NULL);
        ui_widget_on(canvas, "mouseup", on_ed_canvas_up, NULL);
        g_ed_canvas = canvas;
        return canvas;
}

static void ed_collect_sa(void)
{
        if (g_ed_in_x) g_ed_x = read_int_input(g_ed_in_x, g_ed_x);
        if (g_ed_in_y) g_ed_y = read_int_input(g_ed_in_y, g_ed_y);
        if (g_ed_in_times) read_input_u8(g_ed_in_times, g_ed_times,
                                         sizeof(g_ed_times));
        if (g_ed_in_stop) read_input_u8(g_ed_in_stop, g_ed_stop,
                                        sizeof(g_ed_stop));
        if (g_ed_in_clean) read_input_u8(g_ed_in_clean, g_ed_clean,
                                         sizeof(g_ed_clean));
}

static void ed_collect_ml(void)
{
        if (g_ed_in_x) g_ed_x = read_int_input(g_ed_in_x, g_ed_x);
        if (g_ed_in_y) g_ed_y = read_int_input(g_ed_in_y, g_ed_y);
        if (g_ed_in_num) g_ed_ml_num = read_int_input(g_ed_in_num, g_ed_ml_num);
        if (g_ed_in_text) read_input_u8(g_ed_in_text, g_ed_ml_text,
                                        sizeof(g_ed_ml_text));
        if (g_ed_in_color) read_input_u8(g_ed_in_color, g_ed_ml_color,
                                         sizeof(g_ed_ml_color));
        if (g_ed_in_bg) read_input_u8(g_ed_in_bg, g_ed_ml_bg,
                                      sizeof(g_ed_ml_bg));
        if (g_ed_in_src) read_input_u8(g_ed_in_src, g_ed_ml_src,
                                       sizeof(g_ed_ml_src));
        if (g_ed_in_points) read_input_u8(g_ed_in_points, g_ed_ml_points,
                                          sizeof(g_ed_ml_points));
        if (g_ed_in_w) g_ed_ml_w = read_int_input(g_ed_in_w, g_ed_ml_w);
        if (g_ed_in_h) g_ed_ml_h = read_int_input(g_ed_in_h, g_ed_ml_h);
        if (g_ed_in_font) g_ed_ml_font = read_int_input(g_ed_in_font,
                                                        g_ed_ml_font);
        if (g_ed_in_radius) g_ed_ml_radius = read_int_input(g_ed_in_radius,
                                                            g_ed_ml_radius);
        if (g_ed_in_dx) g_ed_ml_dx = read_int_input(g_ed_in_dx, g_ed_ml_dx);
        if (g_ed_in_dy) g_ed_ml_dy = read_int_input(g_ed_in_dy, g_ed_ml_dy);
        if (g_ed_in_ms) g_ed_ml_ms = read_int_input(g_ed_in_ms, g_ed_ml_ms);
        if (g_ed_in_delay) g_ed_ml_delay = read_int_input(g_ed_in_delay,
                                                          g_ed_ml_delay);
        if (g_ed_in_repeat) {
                g_ed_ml_repeat = read_int_input(g_ed_in_repeat,
                                                g_ed_ml_repeat);
        }
        if (g_ed_in_akms) g_ed_ml_ak_ms = read_int_input(g_ed_in_akms,
                                                         g_ed_ml_ak_ms);
}

static void ed_cmd_sa(void)
{
        const anim_info_t *a = espcfg_anim(g_ed_sa_anim);
        static const char *mir[4] = {"", "x", "y", "xy"};
        char times[16];
        char stop[16];
        char clean[16];

        snprintf(times, sizeof(times), "%s", g_ed_times[0] ? g_ed_times : "0");
        snprintf(stop, sizeof(stop), "%s", g_ed_stop);
        snprintf(clean, sizeof(clean), "%s", g_ed_clean);
        snprintf(g_ed_cmd, sizeof(g_ed_cmd), "sa:%d,%d,%d,%s,%s,%s,%s",
                 a ? a->index : 0, g_ed_x, g_ed_y, mir[g_ed_mirror], times,
                 stop, clean);
        if (g_ed_back) {
                strncat(g_ed_cmd, ",b",
                        sizeof(g_ed_cmd) - strlen(g_ed_cmd) - 1);
        }
}

static void ed_cmd_ml(void)
{
        static const char *kinds[] = {
            "label", "rect", "image", "bar", "arc", "line", "button",
        };
        static const char *paths[] = {
            "linear", "ease_in", "ease_out", "ease_in_out",
            "overshoot", "bounce", "step",
        };
        char text[80];
        char lab[360];
        char mov[160];
        char ak[32];
        const char *kind;
        size_t i;
        int n;

        snprintf(text, sizeof(text), "%s", g_ed_ml_text);
        for (i = 0; text[i]; i++) {
                if (text[i] == ',' || text[i] == ';') {
                        text[i] = ' ';
                }
        }
        kind = g_ed_ml_kind >= 0 && g_ed_ml_kind < 7 ? kinds[g_ed_ml_kind]
                                                      : "label";
        n = snprintf(lab, sizeof(lab),
                     "x=%d,y=%d,w=%d,h=%d", g_ed_x, g_ed_y, g_ed_ml_w,
                     g_ed_ml_h);
        if (g_ed_ml_kind == 0) {
                n += snprintf(lab + n, sizeof(lab) - (size_t)n,
                              ",text=%s,font=%d,color=%s", text,
                              g_ed_ml_font, g_ed_ml_color);
        } else if (g_ed_ml_kind == 1) {
                n += snprintf(lab + n, sizeof(lab) - (size_t)n,
                              ",bg=%s,radius=%d", g_ed_ml_bg,
                              g_ed_ml_radius);
        } else if (g_ed_ml_kind == 2) {
                n += snprintf(lab + n, sizeof(lab) - (size_t)n, ",src=%s",
                              g_ed_ml_src);
        } else if (g_ed_ml_kind == 3) {
                n += snprintf(lab + n, sizeof(lab) - (size_t)n, ",bg=%s",
                              g_ed_ml_bg);
        } else if (g_ed_ml_kind == 4) {
                n += snprintf(lab + n, sizeof(lab) - (size_t)n,
                              ",bg=%s,width=8", g_ed_ml_bg);
        } else if (g_ed_ml_kind == 5) {
                n += snprintf(lab + n, sizeof(lab) - (size_t)n,
                              ",points=%s,color=%s,width=2",
                              g_ed_ml_points, g_ed_ml_color);
        } else {
                n += snprintf(lab + n, sizeof(lab) - (size_t)n,
                              ",text=%s,font=%d,color=%s,bg=%s,radius=%d",
                              text, g_ed_ml_font, g_ed_ml_color, g_ed_ml_bg,
                              g_ed_ml_radius);
        }
        if (g_ed_ml_mov == 0) {
                snprintf(mov, sizeof(mov), "none");
        } else {
                snprintf(mov, sizeof(mov), "%s,%d,%d,%d,%d,%s,%d",
                         g_ed_ml_mov == 1 ? "line" : "to", g_ed_ml_dx,
                         g_ed_ml_dy, g_ed_ml_ms, g_ed_ml_delay,
                         paths[g_ed_ml_path % 7], g_ed_ml_repeat);
        }
        if (g_ed_ml_ak == 0) {
                snprintf(ak, sizeof(ak), "none");
        } else if (g_ed_ml_ak == 1) {
                snprintf(ak, sizeof(ak), "move");
        } else {
                snprintf(ak, sizeof(ak), "ms,%d", g_ed_ml_ak_ms);
        }
        snprintf(g_ed_cmd, sizeof(g_ed_cmd),
                 "ml:c,%d,%s,(%s),(%s),%d,%s", g_ed_ml_num, kind, lab, mov,
                 g_ed_ml_lv, ak);
}

static void ed_cmd_su(void)
{
        if (g_ed_su_use_cfg) {
                snprintf(g_ed_cmd, sizeof(g_ed_cmd), "su:%d", g_ed_su_idx);
        } else {
                snprintf(g_ed_cmd, sizeof(g_ed_cmd), "su:%d,%d", g_ed_su_idx,
                         g_ed_su_lv);
        }
}

static void ed_cmd_res(void)
{
        static const char *classes[] = {"anim", "img", "ui"};

        if (g_ed_ul_mode == 2) {
                snprintf(g_ed_cmd, sizeof(g_ed_cmd), "ul:all");
        } else if (g_ed_ul_mode == 3) {
                snprintf(g_ed_cmd, sizeof(g_ed_cmd), "ul:n,%s,%d",
                         classes[g_ed_res_class % 3], g_ed_res_num);
        } else {
                snprintf(g_ed_cmd, sizeof(g_ed_cmd), "%s:%s,%d",
                         g_ed_ul_mode == 0 ? "pl" : "ul",
                         classes[g_ed_res_class % 3], g_ed_res_num);
        }
}

static void ed_cmd_cn(void)
{
        static const char *names[] = {"esp", "ram", "sdr", "sdd", "rtc"};

        if (g_ed_cn_kind == 4) {
                snprintf(g_ed_cmd, sizeof(g_ed_cmd), "cn:rtc,%s", g_ed_rtc);
        } else {
                snprintf(g_ed_cmd, sizeof(g_ed_cmd), "cn:%s",
                         names[g_ed_cn_kind % 5]);
        }
}

static void ed_cmd_misc(void)
{
        static const char *fixed[] = {
            "ef:1,rtc", "ef:0,rtc", "sa:stop", "sa:list", "sr", "help",
        };

        if (g_ed_misc_kind == 6) {
                snprintf(g_ed_cmd, sizeof(g_ed_cmd), "ev:%d", g_ed_ev_num);
        } else {
                snprintf(g_ed_cmd, sizeof(g_ed_cmd), "%s",
                         fixed[g_ed_misc_kind % 6]);
        }
}

static void ed_go_result(void)
{
        switch (g_ed_kind) {
        case ED_K_SA:
                ed_cmd_sa();
                break;
        case ED_K_ML:
                ed_cmd_ml();
                break;
        case ED_K_SU:
                ed_cmd_su();
                break;
        case ED_K_RES:
                ed_cmd_res();
                break;
        case ED_K_CN:
                ed_cmd_cn();
                break;
        default:
                ed_cmd_misc();
                break;
        }
        g_ed_step = ED_STEP_RESULT;
        ed_rebuild();
}

static void on_ed_sa_pick(ui_widget_t *w, ui_event_t *e, void *arg)
{
        int arr = (int)(intptr_t)e->data;

        (void)w;
        (void)arg;
        ed_collect_sa();
        g_ed_sa_anim = arr;
        ed_sa_center();
        ed_prepare_sa_frames();
        ed_rebuild();
}

static void on_ed_sa_mirror(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        ed_collect_sa();
        g_ed_mirror = (int)(intptr_t)e->data;
        ed_rebuild();
}

static void on_ed_sa_back(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        ed_collect_sa();
        g_ed_back = (int)(intptr_t)e->data;
        ed_rebuild();
}

static void on_ed_sa_make(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)e;
        (void)arg;
        ed_collect_sa();
        ed_go_result();
}

static void on_ed_ml_kind(ui_widget_t *w, ui_event_t *e, void *arg)
{
        int kind = (int)(intptr_t)e->data;

        (void)w;
        ed_collect_ml();
        g_ed_ml_kind = kind;
        if (kind == 0) {
                g_ed_ml_w = 120;
                g_ed_ml_h = 32;
        } else if (kind == 1) {
                g_ed_ml_w = 100;
                g_ed_ml_h = 50;
        } else if (kind == 2) {
                g_ed_ml_w = 80;
                g_ed_ml_h = 80;
        } else if (kind == 3) {
                g_ed_ml_w = 100;
                g_ed_ml_h = 12;
        } else if (kind == 4) {
                g_ed_ml_w = 64;
                g_ed_ml_h = 64;
        } else if (kind == 5) {
                g_ed_ml_w = 60;
                g_ed_ml_h = 34;
        } else {
                g_ed_ml_w = 80;
                g_ed_ml_h = 36;
        }
        ed_rebuild();
}

static void on_ed_ml_choice(ui_widget_t *w, ui_event_t *e, void *arg)
{
        int v = (int)(intptr_t)e->data;

        (void)w;
        ed_collect_ml();
        if (v >= 0 && v <= 1) {
                g_ed_ml_lv = v;
        } else if (v >= 10 && v <= 12) {
                g_ed_ml_mov = v - 10;
        } else if (v >= 20 && v <= 22) {
                g_ed_ml_ak = v - 20;
        } else if (v >= 30 && v <= 36) {
                g_ed_ml_path = v - 30;
        }
        ed_rebuild();
}

static void on_ed_ml_path(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)e;
        (void)arg;
        ed_collect_ml();
        g_ed_ml_path = (g_ed_ml_path + 1) % 7;
        ed_rebuild();
}

static void on_ed_ml_make(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)e;
        (void)arg;
        ed_collect_ml();
        ed_go_result();
}

static void on_ed_su_pick(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        g_ed_su_idx = (int)(intptr_t)e->data;
        ed_rebuild();
}

static void on_ed_su_choice(ui_widget_t *w, ui_event_t *e, void *arg)
{
        int v = (int)(intptr_t)e->data;

        (void)w;
        if (v == 0) {
                g_ed_su_use_cfg = 1;
        } else {
                g_ed_su_use_cfg = 0;
                g_ed_su_lv = v - 1;
        }
        ed_rebuild();
}

static void on_ed_su_make(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)e;
        (void)arg;
        ed_go_result();
}

static void on_ed_res_mode(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        g_ed_ul_mode = (int)(intptr_t)e->data;
        ed_rebuild();
}

static void on_ed_res_class(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        g_ed_res_class = (int)(intptr_t)e->data;
        ed_rebuild();
}

static void on_ed_res_make(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)e;
        (void)arg;
        if (g_ed_in_num) {
                g_ed_res_num = read_int_input(g_ed_in_num, g_ed_res_num);
        }
        ed_go_result();
}

static void on_ed_cn_kind(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        g_ed_cn_kind = (int)(intptr_t)e->data;
        ed_rebuild();
}

static void on_ed_cn_make(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)e;
        (void)arg;
        if (g_ed_in_rtc) {
                read_input_u8(g_ed_in_rtc, g_ed_rtc, sizeof(g_ed_rtc));
        }
        ed_go_result();
}

static void on_ed_misc_kind(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        g_ed_misc_kind = (int)(intptr_t)e->data;
        ed_rebuild();
}

static void on_ed_misc_make(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)e;
        (void)arg;
        if (g_ed_in_ev) {
                g_ed_ev_num = read_int_input(g_ed_in_ev, g_ed_ev_num);
        }
        ed_go_result();
}

static void ed_defaults(void)
{
        g_ed_sa_anim = 0;
        g_ed_x = g_ed_y = 0;
        g_ed_mirror = 0;
        snprintf(g_ed_times, sizeof(g_ed_times), "0");
        g_ed_stop[0] = '\0';
        g_ed_clean[0] = '\0';
        g_ed_back = 0;
        g_ed_sa_bmp[0] = L'\0';
        if (espcfg_anim_count() > 0) {
                ed_sa_center();
                ed_prepare_sa_frames();
        }
        g_ed_ml_num = 0;
        g_ed_ml_kind = 0;
        snprintf(g_ed_ml_text, sizeof(g_ed_ml_text), "HELLO");
        snprintf(g_ed_ml_color, sizeof(g_ed_ml_color), "FFFFFF");
        snprintf(g_ed_ml_bg, sizeof(g_ed_ml_bg), "2D6CDF");
        snprintf(g_ed_ml_src, sizeof(g_ed_ml_src),
                 "anim/neco_idle/neco_idle_0.espimg");
        snprintf(g_ed_ml_points, sizeof(g_ed_ml_points), "0,0;60,0;60,34");
        g_ed_ml_w = 120;
        g_ed_ml_h = 32;
        g_ed_ml_font = 20;
        g_ed_ml_radius = 8;
        g_ed_ml_lv = 0;
        g_ed_ml_mov = 0;
        g_ed_ml_dx = 0;
        g_ed_ml_dy = 320;
        g_ed_ml_ms = 1000;
        g_ed_ml_delay = 0;
        g_ed_ml_path = 0;
        g_ed_ml_repeat = 1;
        g_ed_ml_ak = 0;
        g_ed_ml_ak_ms = 1500;
        g_ed_su_idx = 0;
        g_ed_su_use_cfg = 1;
        g_ed_su_lv = 0;
        g_ed_res_class = 0;
        g_ed_res_num = 0;
        g_ed_ul_mode = 0;
        g_ed_cn_kind = 0;
        snprintf(g_ed_rtc, sizeof(g_ed_rtc), "2026,11,30,10,09,00");
        g_ed_misc_kind = 0;
        g_ed_ev_num = 0;
}

static void ed_build_sa(void)
{
        const int n = espcfg_anim_count();
        ui_widget_t *row;
        ui_widget_t *left;
        ui_widget_t *right;
        ui_widget_t *title;
        ui_widget_t *hint;
        ui_widget_t *r;
        ui_widget_t *lab;
        ui_widget_t *b;
        char buf[64];
        int i;

        if (g_ed_sa_anim < 0 || g_ed_sa_anim >= n) {
                g_ed_sa_anim = 0;
        }
        row = ui_create_widget(NULL);
        st(row, "display", "flex");
        st(row, "flex-direction", "row");
        st(row, "width", "100%");
        st(row, "flex-grow", "1");
        st(row, "min-height", "0");
        ui_widget_append(g_ed_body, row);

        left = ui_create_widget(NULL);
        st(left, "display", "flex");
        st(left, "flex-direction", "column");
        st(left, "width", "320px");
        st(left, "flex-shrink", "0");
        ui_widget_append(row, left);
        ui_widget_append(left, ed_make_canvas());
        g_ed_coord = make_text("x=0   y=0", "15px", "fg-title", 1);
        st(g_ed_coord, "margin-top", "6px");
        ui_widget_append(left, g_ed_coord);
        hint = make_text("在画布上拖动动画设置 x/y，也可直接输入。", "13px",
                         "fg-muted", 0);
        make_wrap(hint);
        st(hint, "width", "100%");
        st(hint, "margin-top", "4px");
        ui_widget_append(left, hint);
        {
                ui_widget_t *sp = ui_create_widget(NULL);
                st(sp, "height", "150px");
                st(sp, "flex-shrink", "0");
                ui_widget_append(left, sp);
        }

        right = ui_create_widget(NULL);
        st(right, "display", "flex");
        st(right, "flex-direction", "row");
        st(right, "flex-grow", "1");
        st(right, "flex-basis", "0");
        st(right, "min-width", "0");
        st(right, "padding-left", "14px");
        ui_widget_append(row, right);

        {
                ui_widget_t *listcol = ui_create_widget(NULL);
                ui_widget_t *setcol = ui_create_widget(NULL);

                st(listcol, "display", "flex");
                st(listcol, "flex-direction", "column");
                st(listcol, "width", "150px");
                st(listcol, "flex-shrink", "0");
                ui_widget_append(right, listcol);
                title = make_text("动画列表", "14px", "fg-title", 1);
                st(title, "margin-bottom", "2px");
                ui_widget_append(listcol, title);
                for (i = 0; i < n; i++) {
                        const anim_info_t *a = espcfg_anim(i);

                        snprintf(buf, sizeof(buf), "%d %s", a->index, a->name);
                        b = ed_button(buf, on_ed_sa_pick,
                                      (void *)(intptr_t)i,
                                      i == g_ed_sa_anim);
                        st(b, "width", "100%");
                        st(b, "height", "24px");
                        st(b, "margin-bottom", "1px");
                        ui_widget_append(listcol, b);
                }
                if (n == 0) {
                        ui_widget_append(listcol,
                                         make_text("（无动画）", "13px",
                                                   "fg-subtle", 0));
                }

                st(setcol, "display", "flex");
                st(setcol, "flex-direction", "column");
                st(setcol, "flex-grow", "1");
                st(setcol, "min-width", "0");
                st(setcol, "padding-left", "10px");
                ui_widget_append(right, setcol);

                r = ed_row();
                st(r, "margin-top", "0px");
                ui_widget_append(setcol, r);
                lab = make_text("x", "14px", "fg-body", 0);
                st(lab, "width", "18px");
                ui_widget_append(r, lab);
                snprintf(buf, sizeof(buf), "%d", g_ed_x);
                g_ed_in_x = make_text_input(buf, "46px", "");
                ui_widget_append(r, g_ed_in_x);
                lab = make_text("y", "14px", "fg-body", 0);
                st(lab, "width", "18px");
                st(lab, "margin-left", "6px");
                ui_widget_append(r, lab);
                snprintf(buf, sizeof(buf), "%d", g_ed_y);
                g_ed_in_y = make_text_input(buf, "46px", "");
                ui_widget_append(r, g_ed_in_y);

                r = ed_row();
                ui_widget_append(setcol, r);
                lab = make_text("镜像", "14px", "fg-body", 0);
                st(lab, "width", "40px");
                ui_widget_append(r, lab);
                ui_widget_append(r, ed_choice("无", g_ed_mirror == 0,
                                              on_ed_sa_mirror, (void *)0));
                ui_widget_append(r, ed_choice("x", g_ed_mirror == 1,
                                              on_ed_sa_mirror, (void *)1));
                ui_widget_append(r, ed_choice("y", g_ed_mirror == 2,
                                              on_ed_sa_mirror, (void *)2));
                ui_widget_append(r, ed_choice("xy", g_ed_mirror == 3,
                                              on_ed_sa_mirror, (void *)3));

                r = ed_row();
                ui_widget_append(setcol, r);
                lab = make_text("次数", "14px", "fg-body", 0);
                st(lab, "width", "40px");
                ui_widget_append(r, lab);
                g_ed_in_times = make_text_input(g_ed_times, "50px", "");
                ui_widget_append(r, g_ed_in_times);

                r = ed_row();
                ui_widget_append(setcol, r);
                lab = make_text("stop", "14px", "fg-body", 0);
                st(lab, "width", "34px");
                ui_widget_append(r, lab);
                g_ed_in_stop = make_text_input(g_ed_stop, "48px", "");
                ui_widget_append(r, g_ed_in_stop);
                lab = make_text("clean", "14px", "fg-body", 0);
                st(lab, "width", "42px");
                st(lab, "margin-left", "6px");
                ui_widget_append(r, lab);
                g_ed_in_clean = make_text_input(g_ed_clean, "48px", "");
                ui_widget_append(r, g_ed_in_clean);

                r = ed_row();
                ui_widget_append(setcol, r);
                lab = make_text("返回", "14px", "fg-body", 0);
                st(lab, "width", "40px");
                ui_widget_append(r, lab);
                ui_widget_append(r, ed_choice("不返回", g_ed_back == 0,
                                              on_ed_sa_back, (void *)0));
                ui_widget_append(r, ed_choice("返回 b", g_ed_back == 1,
                                              on_ed_sa_back, (void *)1));

                r = ed_row();
                st(r, "margin-top", "8px");
                ui_widget_append(setcol, r);
                ui_widget_append(r, ed_button("播放预览", on_ed_play_preview,
                                              NULL, 0));
                {
                        ui_widget_t *gb =
                            ed_button("生成指令", on_ed_sa_make, NULL, 1);
                        st(gb, "margin-left", "6px");
                        ui_widget_append(r, gb);
                }
        }

        ed_update_canvas();
}

static void ed_build_ml(void)
{
        static const char *kind_names[7] = {
            "文本", "矩形", "图片", "进度条", "圆弧", "折线", "按钮",
        };
        static const char *path_names[7] = {
            "linear", "ease_in", "ease_out", "ease_in_out",
            "overshoot", "bounce", "step",
        };
        ui_widget_t *row;
        ui_widget_t *left;
        ui_widget_t *right;
        ui_widget_t *r;
        ui_widget_t *lab;
        ui_widget_t *wrap;
        char buf[128];
        int i;

        row = ui_create_widget(NULL);
        st(row, "display", "flex");
        st(row, "flex-direction", "row");
        st(row, "width", "100%");
        st(row, "flex-grow", "1");
        st(row, "min-height", "0");
        ui_widget_append(g_ed_body, row);

        left = ui_create_widget(NULL);
        st(left, "display", "flex");
        st(left, "flex-direction", "column");
        st(left, "width", "320px");
        st(left, "flex-shrink", "0");
        ui_widget_append(row, left);
        ui_widget_append(left, ed_make_canvas());
        g_ed_coord = make_text("x=0   y=0", "15px", "fg-title", 1);
        st(g_ed_coord, "margin-top", "6px");
        ui_widget_append(left, g_ed_coord);
        lab = make_text("拖动占位组件设置 x/y；文本值里不能含逗号/分号。",
                        "13px", "fg-muted", 0);
        make_wrap(lab);
        st(lab, "width", "100%");
        st(lab, "margin-top", "4px");
        ui_widget_append(left, lab);
        {
                ui_widget_t *sp = ui_create_widget(NULL);
                st(sp, "height", "120px");
                st(sp, "flex-shrink", "0");
                ui_widget_append(left, sp);
        }

        right = ui_create_widget(NULL);
        st(right, "display", "flex");
        st(right, "flex-direction", "column");
        st(right, "flex-grow", "1");
        st(right, "flex-basis", "0");
        st(right, "min-width", "0");
        st(right, "padding-left", "14px");
        ui_widget_append(row, right);

        wrap = ui_create_widget(NULL);
        st(wrap, "display", "flex");
        st(wrap, "flex-direction", "row");
        st(wrap, "flex-shrink", "0");
        ui_widget_append(right, wrap);
        for (i = 0; i < 4; i++) {
                ui_widget_append(wrap, ed_choice(kind_names[i],
                                                 g_ed_ml_kind == i,
                                                 on_ed_ml_kind,
                                                 (void *)(intptr_t)i));
        }
        r = ed_row();
        st(r, "margin-top", "0px");
        st(r, "flex-shrink", "0");
        ui_widget_append(right, r);
        for (i = 4; i < 7; i++) {
                ui_widget_append(r, ed_choice(kind_names[i],
                                              g_ed_ml_kind == i,
                                              on_ed_ml_kind,
                                              (void *)(intptr_t)i));
        }

        r = ed_row();
        ui_widget_append(right, r);
        snprintf(buf, sizeof(buf), "%d", g_ed_ml_num);
        ed_labeled_input(r, "num", buf, "46px", &g_ed_in_num);
        snprintf(buf, sizeof(buf), "%d", g_ed_x);
        ed_labeled_input(r, "x", buf, "46px", &g_ed_in_x);
        snprintf(buf, sizeof(buf), "%d", g_ed_y);
        ed_labeled_input(r, "y", buf, "46px", &g_ed_in_y);

        r = ed_row();
        ui_widget_append(right, r);
        ed_labeled_input(r, "文本", g_ed_ml_text, "190px", &g_ed_in_text);
        r = ed_row();
        ui_widget_append(right, r);
        ed_labeled_input(r, "图片src", g_ed_ml_src, "260px", &g_ed_in_src);
        r = ed_row();
        ui_widget_append(right, r);
        ed_labeled_input(r, "折线点", g_ed_ml_points, "240px",
                         &g_ed_in_points);

        r = ed_row();
        ui_widget_append(right, r);
        ed_labeled_input(r, "颜色", g_ed_ml_color, "62px", &g_ed_in_color);
        ed_labeled_input(r, "背景", g_ed_ml_bg, "62px", &g_ed_in_bg);
        snprintf(buf, sizeof(buf), "%d", g_ed_ml_font);
        ed_labeled_input(r, "字号", buf, "40px", &g_ed_in_font);

        r = ed_row();
        ui_widget_append(right, r);
        snprintf(buf, sizeof(buf), "%d", g_ed_ml_w);
        ed_labeled_input(r, "宽", buf, "46px", &g_ed_in_w);
        snprintf(buf, sizeof(buf), "%d", g_ed_ml_h);
        ed_labeled_input(r, "高", buf, "46px", &g_ed_in_h);
        snprintf(buf, sizeof(buf), "%d", g_ed_ml_radius);
        ed_labeled_input(r, "圆角", buf, "40px", &g_ed_in_radius);

        r = ed_row();
        ui_widget_append(right, r);
        lab = make_text("图层 lv", "14px", "fg-body", 0);
        st(lab, "width", "86px");
        ui_widget_append(r, lab);
        ui_widget_append(r, ed_choice("0", g_ed_ml_lv == 0,
                                      on_ed_ml_choice, (void *)0));
        ui_widget_append(r, ed_choice("1", g_ed_ml_lv == 1,
                                      on_ed_ml_choice, (void *)1));

        r = ed_row();
        ui_widget_append(right, r);
        lab = make_text("移动", "14px", "fg-body", 0);
        st(lab, "width", "86px");
        ui_widget_append(r, lab);
        ui_widget_append(r, ed_choice("无", g_ed_ml_mov == 0,
                                      on_ed_ml_choice, (void *)10));
        ui_widget_append(r, ed_choice("line", g_ed_ml_mov == 1,
                                      on_ed_ml_choice, (void *)11));
        ui_widget_append(r, ed_choice("to", g_ed_ml_mov == 2,
                                      on_ed_ml_choice, (void *)12));

        r = ed_row();
        ui_widget_append(right, r);
        snprintf(buf, sizeof(buf), "%d", g_ed_ml_dx);
        ed_labeled_input(r, "dx/x", buf, "46px", &g_ed_in_dx);
        snprintf(buf, sizeof(buf), "%d", g_ed_ml_dy);
        ed_labeled_input(r, "dy/y", buf, "46px", &g_ed_in_dy);
        snprintf(buf, sizeof(buf), "%d", g_ed_ml_ms);
        ed_labeled_input(r, "ms", buf, "54px", &g_ed_in_ms);

        r = ed_row();
        ui_widget_append(right, r);
        snprintf(buf, sizeof(buf), "%d", g_ed_ml_delay);
        ed_labeled_input(r, "delay", buf, "44px", &g_ed_in_delay);
        snprintf(buf, sizeof(buf), "%d", g_ed_ml_repeat);
        ed_labeled_input(r, "repeat", buf, "40px", &g_ed_in_repeat);
        snprintf(buf, sizeof(buf), "路径:%s", path_names[g_ed_ml_path % 7]);
        ui_widget_append(r, ed_choice(buf, 0, on_ed_ml_path, NULL));

        r = ed_row();
        ui_widget_append(right, r);
        lab = make_text("自动销毁", "14px", "fg-body", 0);
        st(lab, "width", "86px");
        ui_widget_append(r, lab);
        ui_widget_append(r, ed_choice("无", g_ed_ml_ak == 0,
                                      on_ed_ml_choice, (void *)20));
        ui_widget_append(r, ed_choice("move", g_ed_ml_ak == 1,
                                      on_ed_ml_choice, (void *)21));
        ui_widget_append(r, ed_choice("定时", g_ed_ml_ak == 2,
                                      on_ed_ml_choice, (void *)22));
        snprintf(buf, sizeof(buf), "%d", g_ed_ml_ak_ms);
        g_ed_in_akms = make_text_input(buf, "54px", "");
        ui_widget_append(r, g_ed_in_akms);

        r = ed_row();
        st(r, "margin-top", "8px");
        ui_widget_append(right, r);
        ui_widget_append(r, ed_button("播放预览", on_ed_play_preview, NULL, 0));
        {
                ui_widget_t *gb =
                    ed_button("生成指令", on_ed_ml_make, NULL, 1);
                st(gb, "margin-left", "6px");
                ui_widget_append(r, gb);
        }

        ed_update_canvas();
}

static int ed_su_render(void)
{
        const ui_info_t *u = espcfg_ui(g_ed_su_idx);
        wchar_t bmp[MAX_PATH];
        wchar_t desc[MAX_PATH];
        char err[512];
        float scale;
        int pixel;

        if (u == NULL || g_ed_canvas == NULL) {
                return 0;
        }
        scale = ui_get_actual_scale();
        if (scale <= 0.01f) {
                scale = 1.0f;
        }
        pixel = (int)(300.0f * scale + 0.5f);
        swprintf(bmp, MAX_PATH, L"%ls\\edu%u.bmp", g_preview_dir,
                 ++g_ed_bmp_seq);
        if (u->dir[0]) {
                if (!espcfg_ui_file_path(u, desc, MAX_PATH) ||
                    !uipreview_render(desc, NULL, espcfg_sdcard(), pixel, bmp,
                                      err, sizeof(err))) {
                        return 0;
                }
        } else if (u->lab[0]) {
                wchar_t wlab[128];
                MultiByteToWideChar(CP_UTF8, 0, u->lab, -1, wlab, 128);
                if (!uipreview_render(NULL, wlab, espcfg_sdcard(), pixel, bmp,
                                      err, sizeof(err))) {
                        return 0;
                }
        } else {
                return 0;
        }
        set_canvas_image_240(g_ed_canvas, bmp, 240, 240, 300);
        return 1;
}

static void ed_build_su(void)
{
        const int n = espcfg_ui_count();
        ui_widget_t *row;
        ui_widget_t *left;
        ui_widget_t *right;
        ui_widget_t *title;
        ui_widget_t *r;
        ui_widget_t *b;
        char buf[128];
        int i;

        if (g_ed_su_idx < 0 || g_ed_su_idx >= n) {
                g_ed_su_idx = 0;
        }
        row = ui_create_widget(NULL);
        st(row, "display", "flex");
        st(row, "flex-direction", "row");
        st(row, "width", "100%");
        st(row, "flex-grow", "1");
        ui_widget_append(g_ed_body, row);

        left = ui_create_widget(NULL);
        st(left, "display", "flex");
        st(left, "flex-direction", "column");
        st(left, "width", "320px");
        st(left, "flex-shrink", "0");
        ui_widget_append(row, left);
        ui_widget_append(left, ed_make_canvas());
        if (g_ed_res) {
                st(g_ed_res, "display", "none");
        }

        right = ui_create_widget(NULL);
        st(right, "display", "flex");
        st(right, "flex-direction", "column");
        st(right, "flex-grow", "1");
        st(right, "flex-basis", "0");
        st(right, "min-width", "0");
        st(right, "padding-left", "16px");
        ui_widget_append(row, right);
        title = make_text("UI 列表", "16px", "fg-title", 1);
        st(title, "margin-bottom", "6px");
        ui_widget_append(right, title);
        for (i = 0; i < n; i++) {
                const ui_info_t *u = espcfg_ui(i);

                snprintf(buf, sizeof(buf), "UI%d  %s", u->index,
                         u->name[0] ? u->name : "未命名");
                b = ed_button(buf, on_ed_su_pick, (void *)(intptr_t)i,
                              i == g_ed_su_idx);
                st(b, "width", "300px");
                st(b, "height", "28px");
                st(b, "margin-bottom", "3px");
                ui_widget_append(right, b);
        }
        if (n == 0) {
                ui_widget_append(right,
                                 make_text("（没有可用的 [ui:X]）", "14px",
                                           "fg-subtle", 0));
        }

        title = make_text("图层", "16px", "fg-title", 1);
        st(title, "margin-top", "10px");
        st(title, "margin-bottom", "6px");
        ui_widget_append(right, title);
        r = ed_row();
        ui_widget_append(right, r);
        ui_widget_append(r, ed_choice("用配置 lv", g_ed_su_use_cfg,
                                      on_ed_su_choice, (void *)0));
        ui_widget_append(r, ed_choice("lv=0", !g_ed_su_use_cfg &&
                                                 g_ed_su_lv == 0,
                                      on_ed_su_choice, (void *)1));
        ui_widget_append(r, ed_choice("lv=1", !g_ed_su_use_cfg &&
                                                 g_ed_su_lv == 1,
                                      on_ed_su_choice, (void *)2));
        r = ed_row();
        st(r, "margin-top", "12px");
        ui_widget_append(right, r);
        ui_widget_append(r, ed_button("生成指令", on_ed_su_make, NULL, 1));

        ed_su_render();
}

static void ed_build_res(void)
{
        static const char *modes[4] = {"pl 预加载", "ul 卸载", "ul:all 全卸载",
                                       "ul:n 反选卸载"};
        static const char *classes[3] = {"anim", "img", "ui"};
        ui_widget_t *r;
        ui_widget_t *title;
        ui_widget_t *wrap;
        char buf[32];
        int i;

        title = make_text("资源操作", "16px", "fg-title", 1);
        ui_widget_append(g_ed_body, title);
        wrap = ui_create_widget(NULL);
        st(wrap, "display", "flex");
        st(wrap, "flex-direction", "row");
        st(wrap, "flex-wrap", "wrap");
        st(wrap, "margin-top", "8px");
        ui_widget_append(g_ed_body, wrap);
        for (i = 0; i < 4; i++) {
                ui_widget_append(wrap, ed_choice(modes[i],
                                                 g_ed_ul_mode == i,
                                                 on_ed_res_mode,
                                                 (void *)(intptr_t)i));
        }
        r = ed_row();
        ui_widget_append(g_ed_body, r);
        {
                ui_widget_t *lab = make_text("资源类", "14px", "fg-body", 0);
                st(lab, "width", "86px");
                ui_widget_append(r, lab);
        }
        for (i = 0; i < 3; i++) {
                ui_widget_append(r, ed_choice(classes[i],
                                              g_ed_res_class == i,
                                              on_ed_res_class,
                                              (void *)(intptr_t)i));
        }
        r = ed_row();
        ui_widget_append(g_ed_body, r);
        snprintf(buf, sizeof(buf), "%d", g_ed_res_num);
        ed_labeled_input(r, "编号", buf, "60px", &g_ed_in_num);
        r = ed_row();
        st(r, "margin-top", "10px");
        ui_widget_append(g_ed_body, r);
        ui_widget_append(r, ed_button("生成指令", on_ed_res_make, NULL, 1));
}

static void ed_build_cn(void)
{
        static const char *names[5] = {"esp 握手", "ram PSRAM", "sdr 开始更新",
                                       "sdd 结束更新", "rtc 设置时间"};
        ui_widget_t *wrap;
        ui_widget_t *r;
        ui_widget_t *title;
        int i;

        title = make_text("系统指令", "16px", "fg-title", 1);
        ui_widget_append(g_ed_body, title);
        wrap = ui_create_widget(NULL);
        st(wrap, "display", "flex");
        st(wrap, "flex-direction", "row");
        st(wrap, "flex-wrap", "wrap");
        st(wrap, "margin-top", "8px");
        ui_widget_append(g_ed_body, wrap);
        for (i = 0; i < 5; i++) {
                ui_widget_append(wrap, ed_choice(names[i],
                                                 g_ed_cn_kind == i,
                                                 on_ed_cn_kind,
                                                 (void *)(intptr_t)i));
        }
        if (g_ed_cn_kind == 4) {
                r = ed_row();
                ui_widget_append(g_ed_body, r);
                ed_labeled_input(r, "rtc", g_ed_rtc, "300px",
                                 &g_ed_in_rtc);
        }
        r = ed_row();
        st(r, "margin-top", "10px");
        ui_widget_append(g_ed_body, r);
        ui_widget_append(r, ed_button("生成指令", on_ed_cn_make, NULL, 1));
}

static void ed_build_misc(void)
{
        static const char *names[7] = {
            "ef:1,rtc 开时钟", "ef:0,rtc 关时钟", "sa:stop 停动画",
            "sa:list 动画列表", "sr 重载配置", "help 帮助", "ev:N 触发事件",
        };
        ui_widget_t *wrap;
        ui_widget_t *r;
        ui_widget_t *title;
        char buf[32];
        int i;

        title = make_text("其它指令", "16px", "fg-title", 1);
        ui_widget_append(g_ed_body, title);
        wrap = ui_create_widget(NULL);
        st(wrap, "display", "flex");
        st(wrap, "flex-direction", "row");
        st(wrap, "flex-wrap", "wrap");
        st(wrap, "margin-top", "8px");
        ui_widget_append(g_ed_body, wrap);
        for (i = 0; i < 7; i++) {
                ui_widget_append(wrap, ed_choice(names[i],
                                                 g_ed_misc_kind == i,
                                                 on_ed_misc_kind,
                                                 (void *)(intptr_t)i));
        }
        if (g_ed_misc_kind == 6) {
                r = ed_row();
                ui_widget_append(g_ed_body, r);
                snprintf(buf, sizeof(buf), "%d", g_ed_ev_num);
                ed_labeled_input(r, "事件编号 0..12", buf, "60px",
                                 &g_ed_in_ev);
        }
        r = ed_row();
        st(r, "margin-top", "10px");
        ui_widget_append(g_ed_body, r);
        ui_widget_append(r, ed_button("生成指令", on_ed_misc_make, NULL, 1));
}

static void update_workspace_counts(void)
{
        int bound_events = 0;
        int counts[3];
        char value[32];
        int i;

        for (i = 0; g_ready && i < espcfg_event_count(); i++) {
                const event_info_t *event = espcfg_event(i);

                if (event && event->value[0]) {
                        bound_events++;
                }
        }
        counts[0] = espcfg_anim_count();
        counts[1] = espcfg_ui_count();
        counts[2] = bound_events;
        for (i = 0; i < 3; i++) {
                if (g_ready) {
                        snprintf(value, sizeof(value), "%d", counts[i]);
                } else {
                        strcpy(value, "—");
                }
                ui_text_set_content(g_workspace_counts[i], value);
        }
}

static void update_workspace_preview(void)
{
        wchar_t frame[MAX_PATH] = { 0 };
        char error[128];
        int width, height;

        set_canvas_blank(g_workspace_screen);
        st(g_workspace_screen_label, "display", "block");
        if (g_workspace_bmp[0]) {
                DeleteFileW(g_workspace_bmp);
                g_workspace_bmp[0] = L'\0';
        }
        if (g_ready) {
                const anim_info_t *anim = espcfg_anim(0);

                if (!anim || anim->frames <= 0 ||
                    !espcfg_frame_path(anim, 0, frame, MAX_PATH)) {
                        return;
                }
        } else if (!g_load_attempted) {
                path_join(frame, MAX_PATH, g_sdcard,
                          L"anim\\neco_idle\\neco_idle_0.espimg");
        } else {
                return;
        }
        if (!animtools_esp_size(frame, &width, &height)) {
                return;
        }

        CreateDirectoryW(g_preview_dir, NULL);
        swprintf(g_workspace_bmp, MAX_PATH, L"%ls\\workspace_%lu_%u.bmp",
                 g_preview_dir, (unsigned long)GetCurrentProcessId(), ++g_bmp_seq);
        if (animtools_esp_to_bmp(frame, g_workspace_bmp, error, sizeof(error))) {
                set_canvas_image_240(g_workspace_screen, g_workspace_bmp,
                                     width, height, 148);
                st(g_workspace_screen_label, "display", "none");
        }
}

static void complete_workspace_load(const char *message)
{
        g_load_attempted = true;
        ui_text_set_content(g_load_status, g_ready ? "已加载，可使用侧栏工具。" : message);
        set_paint(g_load_status, g_ready ? "fg-success" : "fg-error");
        ui_text_set_content(g_load_button_label, g_ready ? "重新加载" : "加载配置");
        update_workspace_counts();
        update_workspace_preview();
        apply_all_nav();
}

static void on_open_workspace(ui_widget_t *w, ui_event_t *e, void *arg)
{
        DWORD attributes = GetFileAttributesW(g_sdcard);

        (void)w;
        (void)e;
        (void)arg;
        if (attributes == INVALID_FILE_ATTRIBUTES ||
            !(attributes & FILE_ATTRIBUTE_DIRECTORY)) {
                ui_text_set_content(g_load_status, "未找到 SD 工作目录，可通过重置创建基础模板。");
                set_paint(g_load_status, "fg-error");
                return;
        }
        if ((INT_PTR)ShellExecuteW(app_window_hwnd(), L"open", g_sdcard,
                                   NULL, NULL, SW_SHOWNORMAL) <= 32) {
                ui_text_set_content(g_load_status, "无法在文件资源管理器打开工作目录。");
                set_paint(g_load_status, "fg-error");
        }
}

/* ---------------- 加载/重置 ---------------- */

static void do_load(void)
{
        char msg[1024];

        g_ready = espcfg_load(g_sdcard, msg, sizeof(msg)) && espcfg_ready();
        complete_workspace_load(msg);
        g_sel_index = -1;
        g_sel_arr = -1;
        if (g_preview_canvas) {
                set_canvas_blank(g_preview_canvas);
        }
        refresh_anim_list();
        ui_clear_preview();
        refresh_ui_list();
        g_event_sel = -1;
        refresh_event_list();
}

static void on_load_click(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)e;
        (void)arg;
        do_load();
}

static void on_reset_click(ui_widget_t *w, ui_event_t *e, void *arg)
{
        char msg[1024];
        wchar_t text[512];

        (void)w;
        (void)e;
        (void)arg;
        swprintf(text, 512,
                 L"确定删除此目录并重新生成基础模板吗？\n%ls", g_sdcard);
        if (MessageBoxW(app_window_hwnd(), text, L"重置配置",
                        MB_YESNO | MB_ICONWARNING) != IDYES) {
                return;
        }
        g_ready = espcfg_reset(g_sdcard, msg, sizeof(msg)) && espcfg_ready();
        complete_workspace_load(msg);
        refresh_anim_list();
        stop_playback();
        g_sel_index = -1;
        g_sel_arr = -1;
        if (g_preview_canvas) {
                set_canvas_blank(g_preview_canvas);
        }
        ui_clear_preview();
        refresh_ui_list();
        g_event_sel = -1;
        refresh_event_list();
}

/* ---------------- 页面构建 ---------------- */

static void show_anim_tab(int tab);

static void show_page(int page)
{
        int i;

        if (!nav_enabled(page)) {
                page = PAGE_LOAD;
        }
        if (page != g_active_page) {
                stop_playback();
        }
        if (page != PAGE_MON) {
                mon_uninstall_key_hook();
                if (monrun_active()) {
                        monrun_stop();
                }
        }
        if (page != PAGE_MON && g_mon_sim_popup) {
                st(g_mon_sim_popup, "display", "none");
        }
        for (i = 0; i < NAV_COUNT; i++) {
                if (g_pages[i]) {
                        st(g_pages[i], "display", i == page ? "flex" : "none");
                }
        }
        g_active_page = page;
        hide_tooltip();
        apply_all_nav();
        if (page == PAGE_LOAD) {
                update_workspace_counts();
        } else if (page == PAGE_TEST) {
                refresh_checks();
        } else if (page == PAGE_ANIM) {
                refresh_anim_list();
        } else if (page == PAGE_UI) {
                refresh_ui_list();
                if (g_ui_sel >= 0) {
                        render_ui(g_ui_sel);
                } else {
                        ui_clear_preview();
                }
        } else if (page == PAGE_RES) {
                if (g_event_sel < 0 && espcfg_event_count() > 0) {
                        g_event_sel = 0;
                }
                refresh_event_list();
        } else if (page == PAGE_MON) {
                /* 第一次进入（或 config 尚未读取）时自动读取 PC_Monitor。 */
                if (!g_mon_loaded) {
                        mon_reload();
                }
                /* 首次进入页面自动尝试 cn:esp 连接（只试上次/默认 COM 口）。 */
                if (!esp_link_is_open() && !g_mon_auto_tried) {
                        g_mon_auto_tried = 1;
                        mon_auto_connect(0);
                }
        }
}

static void on_tab_click(ui_widget_t *w, ui_event_t *e, void *arg)
{
        int tab = (int)(intptr_t)e->data;

        (void)w;
        (void)arg;
        show_anim_tab(tab);
}

/* 参照 style/顶部单选样式.css：浅色轨道 + 选中白色胶囊（阴影、加粗）。 */
static void apply_tab_style(void)
{
        int i;

        for (i = 0; i < 2; i++) {
                bool active = (i == g_anim_tab);
                bool hovered = (i == g_tab_hover && !active);

                if (g_tab_labels[i]) {
                        set_paint(g_tab_labels[i], active || hovered ? "fg-accent" : "fg-muted");
                        st(g_tab_labels[i], "font-weight",
                           active ? "bold" : "normal");
                }
                if (g_tab_btns[i]) {
                        set_paint(g_tab_btns[i], active ? "fill-surface"
                                  : (hovered ? "fill-hover"
                                             : "fill-clear"));
                        st(g_tab_btns[i], "box-shadow",
                           active ? "0 2px 8px rgba(0,0,0,0.10)" : "none");
                }
        }
}

static void show_anim_tab(int tab)
{
        if (tab != 0 && tab != 1) {
                tab = 0;
        }
        g_anim_tab = tab;
        if (g_anim_preview_page) {
                st(g_anim_preview_page, "display", tab == 0 ? "flex" : "none");
        }
        if (g_anim_make_page) {
                st(g_anim_make_page, "display", tab == 1 ? "flex" : "none");
        }
        hide_tooltip();
        stop_playback();
        apply_tab_style();
}

static void on_tab_over(ui_widget_t *w, ui_event_t *e, void *arg)
{
        int index = (int)(intptr_t)e->data;

        (void)w;
        (void)arg;
        g_tab_hover = index;
        apply_tab_style();
}

static void on_tab_out(ui_widget_t *w, ui_event_t *e, void *arg)
{
        int index = (int)(intptr_t)e->data;

        (void)w;
        (void)arg;
        if (g_tab_hover == index) {
                g_tab_hover = -1;
        }
        apply_tab_style();
}

static ui_widget_t *make_tab_button(int index, const char *text)
{
        ui_widget_t *btn = ui_create_widget(NULL);
        ui_widget_t *label = make_text(text, "15px", "fg-muted", 0);
        void *data = (void *)(intptr_t)index;

        st(btn, "flex-grow", "1");
        st(btn, "flex-basis", "0");
        st(btn, "padding", "8px 0");
        st(btn, "box-sizing", "border-box");
        st(btn, "display", "flex");
        st(btn, "align-items", "center");
        st(btn, "justify-content", "center");
        st(btn, "border-radius", "8px");
        set_paint(btn, "fill-clear");
        st(label, "pointer-events", "none");
        ui_widget_append(btn, label);
        ui_widget_on(btn, "click", on_tab_click, data);
        ui_widget_on(btn, "mouseover", on_tab_over, data);
        ui_widget_on(btn, "mouseout", on_tab_out, data);

        g_tab_btns[index] = btn;
        g_tab_labels[index] = label;
        return btn;
}

static void build_load_page(ui_widget_t *page)
{
        static const char *labels[] = { "动画", "设备界面", "已配置事件" };
        ui_widget_t *hero = theme_box("pp-row");
        ui_widget_t *copy = theme_box("pp-column");
        ui_widget_t *screen = theme_box("pp-column");
        ui_widget_t *buttons = theme_box("pp-row");
        ui_widget_t *stats = theme_box("pp-row");
        ui_widget_t *workspace = theme_box("pp-column");
        ui_widget_t *work_head = theme_box("pp-row");
        ui_widget_t *label;
        ui_widget_t *btn;
        char folder[MAX_PATH * 4];
        int i;

        ui_widget_add_class(page, "pp-column");
        ui_widget_add_class(page, "pp-page");
        ui_widget_add_class(hero, "pp-hero");
        ui_widget_add_class(copy, "pp-fill");
        ui_widget_add_class(copy, "pp-hero-copy");
        st(copy, "padding-right", "16px");
        st(screen, "align-items", "center");

        label = make_text("SD 工作区", "34px", "fg-white", 1);
        ui_widget_append(copy, label);
        label = make_text("加载设备配置，管理动画、界面与触摸事件。",
                          "15px", "fg-hero-muted", 0);
        make_wrap(label);
        st(label, "margin-top", "10px");
        ui_widget_append(copy, label);

        st(buttons, "margin-top", "22px");
        btn = make_action_button_ex("加载配置", "fill-primary", "fill-primary-hover", "fill-primary-press",
                                    "fg-primary", on_load_click, NULL, &g_load_button_label);
        ui_widget_append(buttons, btn);
        btn = make_action_button_ex("打开目录", "fill-hero-button", "fill-hero-hover", "fill-hero-press",
                                    "fg-white", on_open_workspace, NULL, NULL);
        st(btn, "margin-left", "10px");
        ui_widget_append(buttons, btn);
        ui_widget_append(copy, buttons);
        ui_widget_append(hero, copy);

        g_workspace_screen = theme_box("pp-row");
        ui_widget_add_class(g_workspace_screen, "pp-screen");
        g_workspace_screen_label = make_text("240 × 240", "20px", "fg-hero-muted", 1);
        ui_widget_append(g_workspace_screen, g_workspace_screen_label);
        ui_widget_append(screen, g_workspace_screen);
        label = make_text("设备屏幕 · 240 × 240", "12px", "fg-hero-muted", 0);
        st(label, "margin-top", "8px");
        ui_widget_append(screen, label);
        ui_widget_append(hero, screen);
        ui_widget_append(page, hero);

        st(stats, "width", "100%");
        st(stats, "margin-top", "16px");
        st(stats, "flex-shrink", "0");
        for (i = 0; i < 3; i++) {
                ui_widget_t *card = theme_box("pp-panel");

                ui_widget_add_class(card, "pp-column");
                ui_widget_add_class(card, "pp-stat");
                if (i > 0) {
                        st(card, "margin-left", "12px");
                }
                g_workspace_counts[i] = make_text("—", "26px", "fg-accent", 1);
                ui_widget_append(card, g_workspace_counts[i]);
                ui_widget_append(card, make_text(labels[i], "14px", "fg-muted", 0));
                ui_widget_append(stats, card);
        }
        ui_widget_append(page, stats);

        ui_widget_add_class(workspace, "pp-panel");
        st(workspace, "margin-top", "16px");
        st(workspace, "padding", "14px 16px");
        label = make_text("工作目录", "16px", "fg-title", 1);
        ui_widget_add_class(label, "pp-fill");
        ui_widget_append(work_head, label);
        btn = make_danger_button("重置配置", on_reset_click, NULL);
        st(btn, "height", "32px");
        ui_widget_append(work_head, btn);
        ui_widget_append(workspace, work_head);

        w_to_u8(g_sdcard, folder, sizeof(folder));
        label = make_text(folder, "13px", "fg-muted", 0);
        make_wrap(label);
        st(label, "margin-top", "8px");
        st(label, "word-break", "break-all");
        ui_widget_append(workspace, label);
        g_load_status = make_text("未加载配置", "13px", "fg-muted", 0);
        make_wrap(g_load_status);
        st(g_load_status, "margin-top", "10px");
        ui_widget_append(workspace, g_load_status);
        ui_widget_append(page, workspace);
        update_workspace_preview();
}

static void build_anim_preview(ui_widget_t *page)
{
        ui_widget_t *body;
        ui_widget_t *left;
        ui_widget_t *right;
        ui_widget_t *row;
        ui_widget_t *list_title;
        ui_widget_t *content;
        int i;

        st(page, "display", "flex");
        st(page, "flex-direction", "row");
        st(page, "width", "100%");
        st(page, "height", "100%");
        st(page, "box-sizing", "border-box");
        st(page, "position", "relative");

        body = ui_create_widget(NULL);
        st(body, "display", "flex");
        st(body, "flex-direction", "row");
        st(body, "width", "100%");
        st(body, "height", "100%");
        st(body, "box-sizing", "border-box");
        ui_widget_append(page, body);

        left = ui_create_widget(NULL);
        st(left, "display", "flex");
        st(left, "flex-direction", "column");
        st(left, "flex-grow", "1");
        st(left, "flex-shrink", "1");
        st(left, "flex-basis", "0");
        st(left, "min-width", "0");
        ui_widget_append(body, left);

        style_preview_panel(left);
        g_preview_canvas = make_preview_canvas("从右侧选择动画");
        ui_widget_append(left, g_preview_canvas);

        row = ui_create_widget(NULL);
        st(row, "display", "flex");
        st(row, "align-items", "center");
        st(row, "margin-top", "12px");
        st(row, "width", "310px");
        ui_widget_append(left, row);
        {
                ui_widget_t *lab = make_text("标签：", "17px", "fg-body", 0);
                st(lab, "width", "90px");
                ui_widget_append(row, lab);
                g_anim_label_value = make_text("-", "17px", "fg-title", 1);
                ui_widget_append(row, g_anim_label_value);
        }
        row = ui_create_widget(NULL);
        st(row, "display", "flex");
        st(row, "align-items", "center");
        st(row, "margin-top", "6px");
        st(row, "width", "310px");
        ui_widget_append(left, row);
        {
                ui_widget_t *lab = make_text("尺寸：", "17px", "fg-body", 0);
                st(lab, "width", "90px");
                ui_widget_append(row, lab);
                g_anim_size_value = make_text("-", "17px", "fg-title", 0);
                ui_widget_append(row, g_anim_size_value);
        }
        row = ui_create_widget(NULL);
        st(row, "display", "flex");
        st(row, "align-items", "center");
        st(row, "margin-top", "6px");
        st(row, "width", "310px");
        ui_widget_append(left, row);
        {
                ui_widget_t *lab = make_text("播放间隔：", "17px", "fg-body", 0);
                st(lab, "width", "90px");
                ui_widget_append(row, lab);
                g_anim_interval_input = make_text_input("100", "86px", "ms");
                ui_widget_append(row, g_anim_interval_input);
                {
                        ui_widget_t *unit =
                            make_text(" ms", "16px", "fg-body", 0);
                        ui_widget_append(row, unit);
                }
        }

        row = ui_create_widget(NULL);
        st(row, "display", "flex");
        st(row, "flex-direction", "row");
        st(row, "align-items", "center");
        st(row, "margin-top", "14px");
        st(row, "width", "310px");
        ui_widget_append(left, row);
        {
                ui_widget_t *btn = make_action_button(
                    "播放", on_anim_play, NULL, &g_anim_play_label);
                g_anim_play_btn = btn;
                ui_widget_append(row, btn);
        }
        {
                ui_widget_t *btn =
                    make_action_button("保存", on_anim_save, NULL, NULL);
                st(btn, "margin-left", "14px");
                ui_widget_append(row, btn);
        }
        {
                ui_widget_t *btn =
                    make_danger_button("删除", on_anim_delete, NULL);

                st(btn, "margin-left", "14px");
                ui_widget_append(row, btn);
        }

        g_anim_status = make_text("", "14px", "fg-body", 0);
        make_wrap(g_anim_status);
        st(g_anim_status, "width", "310px");
        st(g_anim_status, "margin-top", "10px");
        ui_widget_append(left, g_anim_status);

        right = ui_create_widget(NULL);
        st(right, "width", "230px");
        st(right, "flex-shrink", "0");
        st(right, "box-sizing", "border-box");
        st(right, "padding", "12px");
        set_paint(right, "edge-panel");
        st(right, "border-radius", "12px");
        set_paint(right, "fill-surface");
        st(right, "display", "flex");
        st(right, "flex-direction", "column");
        st(right, "min-height", "0");
        ui_widget_append(body, right);

        list_title = make_text("动画列表", "18px", "fg-title", 1);
        st(list_title, "margin-bottom", "10px");
        ui_widget_append(right, list_title);

        content = ui_create_widget(NULL);
        st(content, "display", "flex");
        st(content, "flex-direction", "column");
        st(content, "flex-grow", "1");
        st(content, "flex-basis", "0");
        st(content, "min-height", "0");
        st(content, "width", "100%");
        st(content, "padding-right", "8px");
        st(content, "box-sizing", "border-box");
        ui_widget_append(right, content);

        for (i = 0; i < ESPCFG_MAX_ANIMS; i++) {
                ui_widget_t *item = ui_create_widget(NULL);
                ui_widget_t *radio;
                ui_widget_t *dot;
                ui_widget_t *label;
                void *data = (void *)(intptr_t)i;

                st(item, "height", "40px");
                st(item, "margin-bottom", "4px");
                st(item, "padding", "0px 6px");
                st(item, "box-sizing", "border-box");
                st(item, "display", "flex");
                st(item, "align-items", "center");
                set_paint(item, "fill-clear");
                st(item, "border", "none");

                radio = ui_create_widget(NULL);
                st(radio, "position", "relative");
                st(radio, "width", "24px");
                st(radio, "height", "24px");
                st(radio, "box-sizing", "border-box");
                set_paint(radio, "edge-muted");
                st(radio, "border-radius", "12px");
                st(radio, "flex-shrink", "0");
                st(radio, "pointer-events", "none");

                dot = ui_create_widget(NULL);
                st(dot, "position", "absolute");
                st(dot, "left", "3px");
                st(dot, "top", "3px");
                st(dot, "width", "16px");
                st(dot, "height", "16px");
                st(dot, "border-radius", "8px");
                set_paint(dot, "fill-wire");
                st(dot, "display", "none");
                st(dot, "pointer-events", "none");
                ui_widget_append(radio, dot);

                label = make_text("", "15px", "fg-muted", 0);
                st(label, "margin-left", "8px");
                st(label, "pointer-events", "none");
                st(label, "white-space", "nowrap");
                ui_widget_append(item, radio);
                ui_widget_append(item, label);
                ui_widget_on(item, "click", on_anim_item_click, data);
                ui_widget_on(item, "mouseover", on_anim_item_over, data);
                ui_widget_on(item, "mousemove", on_anim_item_move, data);
                ui_widget_on(item, "mouseout", on_anim_item_out, data);
                st(item, "display", "none");
                ui_widget_append(content, item);
                g_anim_items[i] = item;
                g_anim_item_radios[i] = radio;
                g_anim_item_dots[i] = dot;
                g_anim_item_labels[i] = label;
        }
        g_anim_list_empty = make_text("暂无动画", "15px", "fg-subtle", 0);
        st(g_anim_list_empty, "display", "none");
        ui_widget_append(content, g_anim_list_empty);

        g_tooltip = ui_create_widget(NULL);
        st(g_tooltip, "position", "absolute");
        st(g_tooltip, "left", "430px");
        st(g_tooltip, "top", "40px");
        st(g_tooltip, "width", "210px");
        st(g_tooltip, "height", "240px");
        st(g_tooltip, "box-sizing", "border-box");
        st(g_tooltip, "display", "none");
        st(g_tooltip, "flex-direction", "column");
        st(g_tooltip, "pointer-events", "none");
        st(g_tooltip, "padding", "10px");
        set_paint(g_tooltip, "fill-surface");
        set_paint(g_tooltip, "edge-input");
        st(g_tooltip, "border-radius", "10px");
        set_paint(g_tooltip, "shadow-popup");
        ui_widget_append(g_frame, g_tooltip);

        g_tooltip_img = ui_create_widget(NULL);
        st(g_tooltip_img, "width", "100%");
        st(g_tooltip_img, "height", "170px");
        st(g_tooltip_img, "background-color", "#000000");
        st(g_tooltip_img, "background-position", "center");
        st(g_tooltip_img, "background-repeat", "no-repeat");
        st(g_tooltip_img, "background-size", "contain");
        st(g_tooltip_img, "pointer-events", "none");
        ui_widget_append(g_tooltip, g_tooltip_img);

        g_tooltip_label = make_text("", "14px", "fg-body", 0);
        make_wrap(g_tooltip_label);
        st(g_tooltip_label, "width", "100%");
        st(g_tooltip_label, "margin-top", "6px");
        st(g_tooltip_label, "pointer-events", "none");
        ui_widget_append(g_tooltip, g_tooltip_label);
}

static void build_anim_make(ui_widget_t *page)
{
        ui_widget_t *body;
        ui_widget_t *left;
        ui_widget_t *right;
        ui_widget_t *row;
        ui_widget_t *hint;
        ui_widget_t *title;

        st(page, "display", "flex");
        st(page, "flex-direction", "row");
        st(page, "width", "100%");
        st(page, "height", "100%");
        st(page, "box-sizing", "border-box");

        body = ui_create_widget(NULL);
        st(body, "display", "flex");
        st(body, "flex-direction", "row");
        st(body, "width", "100%");
        st(body, "height", "100%");
        ui_widget_append(page, body);

        left = ui_create_widget(NULL);
        st(left, "display", "flex");
        st(left, "flex-direction", "column");
        st(left, "flex-grow", "1");
        st(left, "flex-shrink", "1");
        st(left, "flex-basis", "0");
        st(left, "min-width", "0");
        ui_widget_append(body, left);

        style_preview_panel(left);
        g_make_canvas = make_preview_canvas("选择 GIF 或精灵图");
        st(g_make_canvas, "width", MAKE_PREVIEW_CSS_SIZE);
        st(g_make_canvas, "height", MAKE_PREVIEW_CSS_SIZE);
        ui_widget_append(left, g_make_canvas);

        row = ui_create_widget(NULL);
        st(row, "display", "flex");
        st(row, "align-items", "center");
        st(row, "margin-top", "8px");
        st(row, "width", "310px");
        st(row, "flex-shrink", "0");
        ui_widget_append(left, row);
        {
                ui_widget_t *lab = make_text("标签：", "17px", "fg-body", 0);
                st(lab, "width", "90px");
                ui_widget_append(row, lab);
                g_make_name_input = make_text_input("", "220px", "anim_name");
                st(g_make_name_input, "height", "28px");
                ui_widget_append(row, g_make_name_input);
        }
        row = ui_create_widget(NULL);
        st(row, "display", "flex");
        st(row, "align-items", "center");
        st(row, "margin-top", "4px");
        st(row, "width", "310px");
        st(row, "flex-shrink", "0");
        ui_widget_append(left, row);
        {
                ui_widget_t *lab =
                    make_text("帧尺寸：", "17px", "fg-body", 0);
                st(lab, "width", "90px");
                ui_widget_append(row, lab);
                g_make_size_input = make_text_input("", "100px", "WxH");
                st(g_make_size_input, "height", "28px");
                ui_widget_append(row, g_make_size_input);
                {
                        ui_widget_t *unit =
                            make_text("（自动读取）", "13px",
                                      "fg-subtle", 0);
                        ui_widget_append(row, unit);
                }
        }
        row = ui_create_widget(NULL);
        st(row, "display", "flex");
        st(row, "align-items", "center");
        st(row, "margin-top", "4px");
        st(row, "width", "310px");
        st(row, "flex-shrink", "0");
        ui_widget_append(left, row);
        {
                ui_widget_t *lab =
                    make_text("播放间隔：", "17px", "fg-body", 0);
                st(lab, "width", "90px");
                ui_widget_append(row, lab);
                g_make_interval_input = make_text_input("100", "86px", "ms");
                st(g_make_interval_input, "height", "28px");
                ui_widget_append(row, g_make_interval_input);
        }
        row = ui_create_widget(NULL);
        st(row, "display", "flex");
        st(row, "align-items", "center");
        st(row, "margin-top", "4px");
        st(row, "width", "310px");
        st(row, "flex-shrink", "0");
        ui_widget_append(left, row);
        {
                ui_widget_t *lab = make_text("帧数：", "17px", "fg-body", 0);
                st(lab, "width", "90px");
                ui_widget_append(row, lab);
                g_make_frames_value = make_text("0", "17px", "fg-title", 0);
                ui_widget_append(row, g_make_frames_value);
        }

        row = ui_create_widget(NULL);
        st(row, "display", "flex");
        st(row, "flex-direction", "row");
        st(row, "margin-top", "10px");
        st(row, "width", "310px");
        st(row, "flex-shrink", "0");
        ui_widget_append(left, row);
        {
                ui_widget_t *btn = make_action_button(
                    "播放", on_make_play, NULL, &g_make_play_label);
                g_make_play_btn = btn;
                st(btn, "height", "34px");
                ui_widget_append(row, btn);
        }
        {
                ui_widget_t *btn =
                    make_action_button("清除", on_make_clear, NULL, NULL);
                st(btn, "height", "34px");
                st(btn, "margin-left", "14px");
                ui_widget_append(row, btn);
        }
        {
                ui_widget_t *btn =
                    make_action_button("导出", on_make_export, NULL, NULL);
                st(btn, "height", "34px");
                st(btn, "margin-left", "14px");
                ui_widget_append(row, btn);
        }

        g_make_status = make_text("", "14px", "fg-body", 0);
        make_wrap(g_make_status);
        st(g_make_status, "width", "310px");
        st(g_make_status, "margin-top", "10px");
        ui_widget_append(left, g_make_status);

        right = ui_create_widget(NULL);
        st(right, "width", "230px");
        st(right, "flex-shrink", "0");
        st(right, "box-sizing", "border-box");
        st(right, "padding", "12px");
        set_paint(right, "edge-panel");
        st(right, "border-radius", "12px");
        set_paint(right, "fill-surface");
        st(right, "display", "flex");
        st(right, "flex-direction", "column");
        ui_widget_append(body, right);

        title = make_text("资源选择", "18px", "fg-title", 1);
        st(title, "margin-bottom", "14px");
        ui_widget_append(right, title);
        {
                ui_widget_t *btn =
                    make_action_button("选择GIF资源", on_make_select_gif,
                                       NULL, NULL);
                st(btn, "width", "180px");
                ui_widget_append(right, btn);
        }
        {
                ui_widget_t *btn = make_action_button(
                    "选择精灵资源", on_make_select_sprite, NULL, NULL);
                st(btn, "width", "180px");
                st(btn, "margin-top", "14px");
                ui_widget_append(right, btn);
        }
        hint = make_text(
            "GIF 会自动拆帧；精灵图选择任意一张切好的图片即可："
            "自动索引同目录、同名、数字后缀的图片（如 neco_dance_1.png），"
            "按数字升序整组作为动画帧。",
            "14px", "fg-muted", 0);
        make_wrap(hint);
        st(hint, "width", "100%");
        st(hint, "margin-top", "20px");
        ui_widget_append(right, hint);
}

static void build_ui_page(ui_widget_t *page)
{
        ui_widget_t *body;
        ui_widget_t *left;
        ui_widget_t *right;
        ui_widget_t *row;
        ui_widget_t *list_title;
        ui_widget_t *content;
        int i;

        st(page, "padding", "20px 32px");
        st(page, "display", "flex");
        st(page, "flex-direction", "column");
        st(page, "box-sizing", "border-box");
        st(page, "width", "100%");
        st(page, "height", "100%");

        {
                ui_widget_t *heading = make_text("UI 预览", "24px", "fg-title", 1);

                st(heading, "margin-bottom", "12px");
                st(heading, "flex-shrink", "0");
                ui_widget_append(page, heading);
        }

        body = ui_create_widget(NULL);
        st(body, "display", "flex");
        st(body, "flex-direction", "row");
        st(body, "flex-grow", "1");
        st(body, "flex-basis", "0");
        st(body, "min-height", "0");
        st(body, "width", "100%");
        ui_widget_append(page, body);

        left = ui_create_widget(NULL);
        st(left, "display", "flex");
        st(left, "flex-direction", "column");
        st(left, "flex-grow", "1");
        st(left, "flex-shrink", "1");
        st(left, "flex-basis", "0");
        st(left, "min-width", "0");
        st(left, "height", "100%");
        ui_widget_append(body, left);

        style_preview_panel(left);
        g_ui_canvas = make_preview_canvas("从右侧选择界面");
        ui_widget_append(left, g_ui_canvas);

        row = ui_create_widget(NULL);
        st(row, "display", "flex");
        st(row, "align-items", "center");
        st(row, "margin-top", "12px");
        st(row, "width", "310px");
        ui_widget_append(left, row);
        {
                ui_widget_t *lab = make_text("名称：", "17px", "fg-body", 0);
                st(lab, "width", "90px");
                ui_widget_append(row, lab);
                g_ui_name_value = make_text("-", "17px", "fg-title", 1);
                ui_widget_append(row, g_ui_name_value);
        }
        row = ui_create_widget(NULL);
        st(row, "display", "flex");
        st(row, "align-items", "center");
        st(row, "margin-top", "6px");
        st(row, "width", "310px");
        ui_widget_append(left, row);
        {
                ui_widget_t *lab = make_text("文件：", "17px", "fg-body", 0);
                st(lab, "width", "90px");
                ui_widget_append(row, lab);
                g_ui_file_value = make_text("-", "15px", "fg-body", 0);
                make_wrap(g_ui_file_value);
                st(g_ui_file_value, "flex-grow", "1");
                ui_widget_append(row, g_ui_file_value);
        }

        g_ui_status = make_text("", "14px", "fg-body", 0);
        make_wrap(g_ui_status);
        st(g_ui_status, "width", "310px");
        st(g_ui_status, "margin-top", "10px");
        ui_widget_append(left, g_ui_status);

        row = ui_create_widget(NULL);
        st(row, "display", "flex");
        st(row, "flex-direction", "row");
        st(row, "justify-content", "center");
        st(row, "align-items", "center");
        st(row, "flex-shrink", "0");
        st(row, "margin-top", "12px");
        st(row, "padding-bottom", "8px");
        st(row, "width", "310px");
        ui_widget_append(left, row);
        {
                ui_widget_t *btn =
                    make_action_button("重载", on_ui_reset, NULL, NULL);
                ui_widget_append(row, btn);
        }
        {
                ui_widget_t *btn =
                    make_danger_button("删除", on_ui_delete, NULL);

                st(btn, "margin-left", "14px");
                ui_widget_append(row, btn);
        }

        right = ui_create_widget(NULL);
        st(right, "width", "230px");
        st(right, "flex-shrink", "0");
        st(right, "box-sizing", "border-box");
        st(right, "padding", "12px");
        set_paint(right, "edge-panel");
        st(right, "border-radius", "12px");
        set_paint(right, "fill-surface");
        st(right, "display", "flex");
        st(right, "flex-direction", "column");
        st(right, "min-height", "0");
        ui_widget_append(body, right);

        list_title = make_text("UI列表", "18px", "fg-title", 1);
        st(list_title, "margin-bottom", "10px");
        ui_widget_append(right, list_title);

        content = ui_create_widget(NULL);
        st(content, "display", "flex");
        st(content, "flex-direction", "column");
        st(content, "flex-grow", "1");
        st(content, "flex-basis", "0");
        st(content, "min-height", "0");
        st(content, "width", "100%");
        st(content, "padding-right", "8px");
        st(content, "box-sizing", "border-box");
        ui_widget_append(right, content);

        for (i = 0; i < ESPCFG_MAX_UIS; i++) {
                ui_widget_t *item = ui_create_widget(NULL);
                ui_widget_t *radio;
                ui_widget_t *dot;
                ui_widget_t *label;
                void *data = (void *)(intptr_t)i;

                st(item, "height", "40px");
                st(item, "margin-bottom", "4px");
                st(item, "padding", "0px 6px");
                st(item, "box-sizing", "border-box");
                st(item, "display", "flex");
                st(item, "align-items", "center");
                set_paint(item, "fill-clear");
                st(item, "border", "none");

                radio = ui_create_widget(NULL);
                st(radio, "position", "relative");
                st(radio, "width", "24px");
                st(radio, "height", "24px");
                st(radio, "box-sizing", "border-box");
                set_paint(radio, "edge-muted");
                st(radio, "border-radius", "12px");
                st(radio, "flex-shrink", "0");
                st(radio, "pointer-events", "none");

                dot = ui_create_widget(NULL);
                st(dot, "position", "absolute");
                st(dot, "left", "3px");
                st(dot, "top", "3px");
                st(dot, "width", "16px");
                st(dot, "height", "16px");
                st(dot, "border-radius", "8px");
                set_paint(dot, "fill-wire");
                st(dot, "display", "none");
                st(dot, "pointer-events", "none");
                ui_widget_append(radio, dot);

                label = make_text("", "15px", "fg-muted", 0);
                st(label, "margin-left", "8px");
                st(label, "pointer-events", "none");
                st(label, "white-space", "nowrap");
                ui_widget_append(item, radio);
                ui_widget_append(item, label);
                ui_widget_on(item, "click", on_ui_item_click, data);
                ui_widget_on(item, "mouseover", on_ui_item_over, data);
                ui_widget_on(item, "mouseout", on_ui_item_out, data);
                ui_widget_append(content, item);
                g_ui_items[i] = item;
                g_ui_item_radios[i] = radio;
                g_ui_item_dots[i] = dot;
                g_ui_item_labels[i] = label;
        }
}

static void on_ed_title_down(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)e;
        (void)arg;
        if (g_ed_window == NULL) {
                return;
        }
        GetCursorPos(&g_ed_drag_cursor);
        ptk_window_get_position(g_ed_window, &g_ed_drag_x, &g_ed_drag_y);
        g_ed_win_drag = true;
}

static void on_ed_title_move(ui_widget_t *w, ui_event_t *e, void *arg)
{
        POINT pt;

        (void)w;
        (void)e;
        (void)arg;
        if (!g_ed_win_drag || g_ed_window == NULL) {
                return;
        }
        GetCursorPos(&pt);
        ptk_window_set_position(g_ed_window,
                                g_ed_drag_x + pt.x - g_ed_drag_cursor.x,
                                g_ed_drag_y + pt.y - g_ed_drag_cursor.y);
}

static void on_ed_title_up(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)e;
        (void)arg;
        g_ed_win_drag = false;
}

static void on_ed_min(ui_widget_t *w, ui_event_t *e, void *arg)
{
        HWND hwnd;

        (void)w;
        (void)e;
        (void)arg;
        if (g_editor_standalone) {
                app_window_minimize();
                return;
        }
        if (g_ed_window == NULL) {
                return;
        }
        hwnd = (HWND)ptk_window_get_handle(g_ed_window);
        if (hwnd) {
                ShowWindow(hwnd, SW_MINIMIZE);
        }
}

static LRESULT CALLBACK ed_wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
        switch (msg) {
        case WM_CLOSE:
                ShowWindow(hwnd, SW_HIDE);
                return 0;
        case WM_NCCALCSIZE:
                if (wp) {
                        return 0;
                }
                break;
        case WM_NCHITTEST: {
                POINT pt;
                RECT rc;
                int border = 8;
                bool left, right, top, bottom;

                pt.x = (short)LOWORD(lp);
                pt.y = (short)HIWORD(lp);
                GetWindowRect(hwnd, &rc);
                left = pt.x < rc.left + border;
                right = pt.x >= rc.right - border;
                top = pt.y < rc.top + border;
                bottom = pt.y >= rc.bottom - border;
                if (top && left) return HTTOPLEFT;
                if (top && right) return HTTOPRIGHT;
                if (bottom && left) return HTBOTTOMLEFT;
                if (bottom && right) return HTBOTTOMRIGHT;
                if (left) return HTLEFT;
                if (right) return HTRIGHT;
                if (top) return HTTOP;
                if (bottom) return HTBOTTOM;
                return HTCLIENT;
        }
        case WM_NCACTIVATE:
                return TRUE;
        default:
                break;
        }
        return CallWindowProcW(g_ed_old_proc, hwnd, msg, wp, lp);
}

static void build_editor_window(void)
{
        /* 编辑器窗口在第一次打开时创建，见 ed_recreate_window()。 */
}

static void build_event_page(ui_widget_t *page)
{
        static const char *pin_names[3] = {"左键 L", "中键 M", "右键 R"};
        ui_widget_t *body;
        ui_widget_t *left;
        ui_widget_t *right;
        ui_widget_t *title;
        ui_widget_t *hint;
        ui_widget_t *pinrow;
        ui_widget_t *list;
        ui_widget_t *list_content;
        int i;
        int k;
        int pin;

        st(page, "padding", "20px 32px");
        st(page, "display", "flex");
        st(page, "flex-direction", "column");
        st(page, "box-sizing", "border-box");
        st(page, "width", "100%");
        st(page, "height", "100%");

        {
                ui_widget_t *heading = make_text("触摸事件", "24px", "fg-title", 1);

                st(heading, "margin-bottom", "12px");
                st(heading, "flex-shrink", "0");
                ui_widget_append(page, heading);
        }

        body = ui_create_widget(NULL);
        st(body, "display", "flex");
        st(body, "flex-direction", "row");
        st(body, "width", "100%");
        st(body, "flex-grow", "1");
        st(body, "flex-basis", "0");
        st(body, "min-height", "0");
        ui_widget_append(page, body);

        left = ui_create_widget(NULL);
        st(left, "display", "flex");
        st(left, "flex-direction", "column");
        st(left, "width", "320px");
        st(left, "flex-shrink", "0");
        ui_widget_append(body, left);

        g_event_canvas = make_canvas();
        ui_widget_append(left, g_event_canvas);
        pinrow = ui_create_widget(NULL);
        st(pinrow, "display", "flex");
        st(pinrow, "flex-direction", "row");
        st(pinrow, "margin-top", "10px");
        st(pinrow, "flex-shrink", "0");
        ui_widget_append(left, pinrow);
        for (pin = 0; pin < 3; pin++) {
                ui_widget_t *b = ui_create_widget(NULL);
                ui_widget_t *pl = make_text(pin_names[pin], "15px",
                                            "fg-title", 0);

                st(b, "width", "94px");
                st(b, "height", "38px");
                st(b, "margin-right", pin < 2 ? "8px" : "0px");
                st(b, "flex-shrink", "0");
                st(b, "box-sizing", "border-box");
                st(b, "display", "flex");
                st(b, "align-items", "center");
                st(b, "justify-content", "center");
                st(b, "border-radius", "8px");
                set_paint(b, "fill-raised");
                set_paint(b, "edge-panel");
                st(pl, "pointer-events", "none");
                ui_widget_append(b, pl);
                ui_widget_on(b, "mousedown", on_pin_down,
                             (void *)(intptr_t)pin);
                ui_widget_on(b, "mouseup", on_pin_up,
                             (void *)(intptr_t)pin);
                ui_widget_append(pinrow, b);
                g_pin_btns[pin] = b;
                g_pin_labels[pin] = pl;
        }

        g_event_status = make_text(
            "先按「播放」准备数据并锁定右侧配置，然后按住/松开 L/M/R 模拟事件。",
            "13px", "fg-body", 0);
        make_wrap(g_event_status);
        st(g_event_status, "width", "100%");
        st(g_event_status, "margin-top", "8px");
        st(g_event_status, "flex-shrink", "0");
        ui_widget_append(left, g_event_status);

        {
                ui_widget_t *r = ed_row();
                st(r, "margin-top", "8px");
                st(r, "flex-shrink", "0");
                ui_widget_append(left, r);
                ui_widget_append(r, make_action_button(
                                        "播放", on_event_play, NULL,
                                        &g_event_play_label));
                {
                        ui_widget_t *b = make_action_button(
                            "重载", on_event_reload, NULL, NULL);
                        st(b, "margin-left", "8px");
                        ui_widget_append(r, b);
                }
                {
                        ui_widget_t *b = make_action_button(
                            "保存", on_event_save, NULL, NULL);
                        st(b, "margin-left", "8px");
                        ui_widget_append(r, b);
                }
        }
        event_apply_pin_state();

        right = ui_create_widget(NULL);
        st(right, "display", "flex");
        st(right, "flex-direction", "column");
        st(right, "flex-grow", "1");
        st(right, "flex-basis", "0");
        st(right, "min-width", "0");
        st(right, "min-height", "0");
        st(right, "padding-left", "16px");
        ui_widget_append(body, right);

        title = make_text("用户事件", "18px", "fg-title", 1);
        ui_widget_append(right, title);
        hint = make_text("点击事件行展开/收起，可同时展开多个。", "13px",
                         "fg-muted", 0);
        st(hint, "width", "100%");
        st(hint, "margin-top", "4px");
        ui_widget_append(right, hint);
        hint = make_text("用「添加指令」追加新指令。", "13px", "fg-muted", 0);
        st(hint, "width", "100%");
        st(hint, "margin-top", "2px");
        ui_widget_append(right, hint);

        list = ui_create_widget(NULL);
        st(list, "display", "flex");
        st(list, "flex-direction", "column");
        st(list, "flex-grow", "1");
        st(list, "flex-basis", "0");
        st(list, "min-height", "0");
        st(list, "margin-top", "8px");
        st(list, "padding-right", "6px");
        st(list, "box-sizing", "border-box");
        st(list, "position", "relative");
        ui_widget_append(right, list);
        ui_widget_on(list, "mousewheel", on_event_list_wheel, NULL);
        g_event_list_view = list;

        list_content = ui_create_widget(NULL);
        st(list_content, "display", "flex");
        st(list_content, "flex-direction", "column");
        st(list_content, "flex-shrink", "0");
        st(list_content, "width", "100%");
        st(list_content, "position", "relative");
        st(list_content, "top", "0px");
        ui_widget_append(list, list_content);
        g_event_list_content = list_content;

        /* 显示顺序：每个键按 按下(D)、抬起(U)、返回(B)、结束(O) 排列 */
        {
                static const int order[ESPCFG_EVENT_COUNT] = {
                        1, 0, 2, 3,  /* 左键 D U B O */
                        5, 4, 6, 7,  /* 中键 D U B O */
                        9, 8, 10, 11,/* 右键 D U B O */
                        12           /* upSD */
                };

                for (k = 0; k < ESPCFG_EVENT_COUNT; k++) {
                        i = order[k];
                        ui_widget_t *wrap = ui_create_widget(NULL);
                        ui_widget_t *header = ui_create_widget(NULL);
                        ui_widget_t *label;
                        ui_widget_t *body;
                        void *data = (void *)(intptr_t)i;

                        st(wrap, "display", "flex");
                        st(wrap, "flex-direction", "column");
                        st(wrap, "flex-shrink", "0");
                        st(wrap, "margin-bottom", "2px");
                        ui_widget_append(list_content, wrap);

                st(header, "height", "28px");
                st(header, "padding", "0 8px");
                st(header, "box-sizing", "border-box");
                st(header, "display", "flex");
                st(header, "align-items", "center");
                st(header, "border-radius", "6px");
                set_paint(header, "fill-raised");
                set_paint(header, "edge-panel");
                label = make_text("", "13px", "fg-title", 1);
                st(label, "pointer-events", "none");
                ui_widget_append(header, label);
                ui_widget_on(header, "click", on_event_item_click, data);
                ui_widget_append(wrap, header);

                body = ui_create_widget(NULL);
                st(body, "display", "none");
                st(body, "flex-direction", "column");
                st(body, "padding", "2px 8px 4px 16px");
                st(body, "box-sizing", "border-box");
                set_paint(body, "fill-raised");
                set_paint(body, "left-divider");
                st(body, "margin-left", "6px");
                st(body, "margin-bottom", "2px");
                ui_widget_append(wrap, body);

                        g_event_items[i] = header;
                        g_event_value_labels[i] = label;
                        g_event_bodies[i] = body;
                }
        }

        refresh_event_list();
}

/* ---------------- Workspace checks ---------------- */

static bool check_file_exists(const wchar_t *path)
{
        DWORD attributes = GetFileAttributesW(path);

        return attributes != INVALID_FILE_ATTRIBUTES &&
               !(attributes & FILE_ATTRIBUTE_DIRECTORY);
}

static void show_check(int index, const char *state, const char *detail,
                       const char *fg, const char *bg)
{
        check_row_t *row = &g_checks[index];

        ui_text_set_content(row->state, state);
        ui_text_set_content(row->detail, detail);
        set_paint(row->state, fg);
        set_paint(row->badge, bg);
}

static void show_pending(int index, const char *state, const char *detail)
{
        show_check(index, state, detail, "fg-muted", "fill-raised");
}

static void show_result(int index, bool ok, const char *state, const char *detail)
{
        show_check(index, state, detail, ok ? "fg-success" : "fg-warning",
                   ok ? "fill-good" : "fill-warn");
}

static void update_connection_indicator(void)
{
        char port[64] = "";
        char detail[112];
        bool open = esp_link_is_open();

        if (!g_connection_label) {
                return;
        }
        if (open) {
                w_to_u8(esp_link_port(), port, sizeof(port));
                snprintf(detail, sizeof(detail), "ESP32 · %s", port);
        } else {
                strcpy(detail, "ESP32 未连接");
        }
        ui_text_set_content(g_connection_label, detail);
        set_paint(g_connection_dot, open ? "fill-connected" : "fill-quiet");
        if (!g_checks[CHECK_SERIAL].state) {
                return;
        }
        if (open) {
                snprintf(detail, sizeof(detail), "%s · 115200 8N1", port);
                show_result(CHECK_SERIAL, true, "已连接", detail);
        } else {
                show_pending(CHECK_SERIAL, "未连接", "可在「监控助手」中连接 ESP32。");
        }
}

static void check_workspace_resources(void)
{
        wchar_t path[MAX_PATH];
        char detail[144];
        int checked = 0;
        int missing = 0;
        int truncated = 0;
        int described = 0;
        int i;

        if (!g_ready) {
                show_pending(CHECK_ANIM, "待加载", "加载配置后检查动画帧。");
                show_pending(CHECK_UI, "待加载", "加载配置后检查界面描述文件。");
                return;
        }
        for (i = 0; i < espcfg_anim_count(); i++) {
                const anim_info_t *anim = espcfg_anim(i);
                int limit = anim->frames;
                int frame;

                if (limit > MAX_FRAMES) {
                        limit = MAX_FRAMES;
                        truncated++;
                }
                for (frame = 0; frame < limit && anim->start <= INT_MAX - frame;
                     frame++) {
                        checked++;
                        if (!espcfg_frame_path(anim, frame, path, MAX_PATH) ||
                            !check_file_exists(path)) {
                                missing++;
                        }
                }
                if (frame < limit) {
                        truncated++;
                }
        }
        if (truncated) {
                snprintf(detail, sizeof(detail),
                         "已检查 %d 帧，缺少 %d 帧，%d 个动画仅检查部分帧。",
                         checked, missing, truncated);
        } else {
                snprintf(detail, sizeof(detail), "已检查 %d 帧，缺少 %d 帧。",
                         checked, missing);
        }
        if (checked || truncated) {
                bool ok = missing == 0 && truncated == 0;

                show_result(CHECK_ANIM, ok, ok ? "齐全" : "需检查", detail);
        } else {
                show_pending(CHECK_ANIM, "无资源", "配置中没有可检查的动画帧。");
        }

        missing = 0;
        for (i = 0; i < espcfg_ui_count(); i++) {
                const ui_info_t *ui = espcfg_ui(i);

                /* Inline labels have no external description to check. */
                if (ui->dir[0]) {
                        described++;
                        if (!espcfg_ui_file_path(ui, path, MAX_PATH) ||
                            !check_file_exists(path)) {
                                missing++;
                        }
                }
        }
        if (described) {
                snprintf(detail, sizeof(detail), "已检查 %d 项文件引用，缺少 %d 项。",
                         described, missing);
                show_result(CHECK_UI, missing == 0, missing ? "需检查" : "齐全", detail);
        } else {
                show_pending(CHECK_UI, "无引用", "配置中没有外部 UI 描述文件。");
        }
}

static void refresh_checks(void)
{
        wchar_t path[MAX_PATH];
        bool exists;

        path_join(path, MAX_PATH, g_sdcard, L"config.txt");
        if (!check_file_exists(path)) {
                show_result(CHECK_CONFIG, false, "缺少文件", "未找到 sdcard\\config.txt。");
        } else if (g_ready) {
                show_result(CHECK_CONFIG, true, "已加载", "sdcard\\config.txt");
        } else {
                show_pending(CHECK_CONFIG, "待加载", "已找到文件，请在「工作区」加载配置。");
        }
        ui_text_set_content(g_check_next_label, g_ready ? "前往监控助手" : "去工作区加载");
        check_workspace_resources();
        path_join(path, MAX_PATH, g_exe_dir, L"PC_Monitor\\config.json");
        exists = check_file_exists(path);
        show_result(CHECK_MONITOR, exists, exists ? "已找到" : "缺少文件",
                    "PC_Monitor\\config.json");
        update_connection_indicator();
}

static void on_check_refresh(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)e;
        (void)arg;
        refresh_checks();
}

static void on_check_next(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)e;
        (void)arg;
        show_page(g_ready ? PAGE_MON : PAGE_LOAD);
}

static void build_check_page(ui_widget_t *page)
{
        static const char *names[] = {
            "SD 配置", "动画帧", "UI 描述", "监控配置", "ESP32 串口",
        };
        ui_widget_t *header = theme_box("pp-row");
        ui_widget_t *heading = theme_box("pp-column");
        ui_widget_t *panel = theme_box("pp-panel");
        ui_widget_t *btn;
        int i;

        ui_widget_add_class(page, "pp-column");
        ui_widget_add_class(page, "pp-page");
        ui_widget_add_class(heading, "pp-fill");
        ui_widget_append(heading, make_text("联调检查", "30px", "fg-title", 1));
        ui_widget_append(heading, make_text("查看工作目录中的文件和当前设备连接状态。",
                                          "14px", "fg-muted", 0));
        ui_widget_append(header, heading);
        btn = make_action_button("重新检查", on_check_refresh, NULL, NULL);
        ui_widget_append(header, btn);
        ui_widget_append(page, header);

        ui_widget_add_class(panel, "pp-column");
        st(panel, "margin-top", "18px");
        for (i = 0; i < CHECK_COUNT; i++) {
                ui_widget_t *item = theme_box("pp-row");
                ui_widget_t *body = theme_box("pp-column");
                check_row_t *row = &g_checks[i];

                ui_widget_add_class(item, "pp-check-row");
                if (i == CHECK_COUNT - 1) {
                        st(item, "border-bottom", "none");
                }
                ui_widget_add_class(body, "pp-fill");
                st(body, "padding-right", "12px");
                ui_widget_append(body, make_text(names[i], "15px", "fg-title", 1));
                row->detail = make_text("", "13px", "fg-muted", 0);
                make_wrap(row->detail);
                st(row->detail, "margin-top", "3px");
                ui_widget_append(body, row->detail);
                ui_widget_append(item, body);

                row->badge = theme_box("pp-row");
                ui_widget_add_class(row->badge, "pp-check-state");
                row->state = make_text("", "13px", "fg-muted", 1);
                ui_widget_append(row->badge, row->state);
                ui_widget_append(item, row->badge);
                ui_widget_append(panel, item);
        }
        ui_widget_append(page, panel);
        {
                ui_widget_t *actions = theme_box("pp-row");

                st(actions, "margin-top", "16px");
                btn = make_action_button("前往监控助手", on_check_next, NULL,
                                         &g_check_next_label);
                ui_widget_append(actions, btn);
                ui_widget_append(page, actions);
        }
}

/* ---------------- 监控助手配置 ---------------- */

static void mon_set_status(const char *fmt, ...)
{
        char buf[512];
        va_list ap;

        if (g_mon_status == NULL) {
                return;
        }
        va_start(ap, fmt);
        vsnprintf(buf, sizeof(buf), fmt, ap);
        va_end(ap);
        ui_text_set_content(g_mon_status, buf);
}

static void mon_set_px(ui_widget_t *w, const char *prop, float value)
{
        char buf[32];

        snprintf(buf, sizeof(buf), "%.0fpx", (double)value);
        st(w, prop, buf);
}

static moncfg_plugin *mon_plugin_at(const mon_node_ui *node)
{
        if (node->kind == 0) {
                return &g_moncfg.monitors[node->index];
        }
        return &g_moncfg.executors[node->index];
}

static int mon_find_input_row(const mon_node_ui *node, const char *mode)
{
        int i;

        for (i = 0; i < node->in_count; i++) {
                if (strcmp(node->in_modes[i], mode) == 0) {
                        return i;
                }
        }
        return -1;
}

static int mon_monitor_has_mode(const mon_node_ui *node, const char *mode)
{
        moncfg_plugin *p = mon_plugin_at(node);
        int i;

        for (i = 0; i < p->output_count; i++) {
                if (strcmp(p->outputs[i].id, mode) == 0) {
                        return 1;
                }
        }
        return 0;
}

/* ---------- 布局记忆 ---------- */

static void mon_layout_key(int kind, const char *name, wchar_t *out,
                           size_t cap)
{
        wchar_t wname[128] = L"";

        MultiByteToWideChar(CP_UTF8, 0, name, -1, wname, 128);
        swprintf(out, cap, L"%ls_%ls", kind == 0 ? L"M" : L"R", wname);
}

static int mon_read_layout(int kind, const char *name, float *x, float *y)
{
        wchar_t key[160];
        wchar_t value[64];
        int a;
        int b;

        mon_layout_key(kind, name, key, 160);
        GetPrivateProfileStringW(L"mon_layout", key, L"", value, 64, g_settings_path);
        if (value[0] != L'\0' && swscanf(value, L"%d,%d", &a, &b) == 2) {
                *x = (float)a;
                *y = (float)b;
                return 1;
        }
        return 0;
}

static void mon_write_layout(const mon_node_ui *node)
{
        wchar_t key[160];
        wchar_t value[64];
        moncfg_plugin *p = mon_plugin_at(node);

        mon_layout_key(node->kind, p->name, key, 160);
        swprintf(value, 64, L"%d,%d", (int)node->x, (int)node->y);
        WritePrivateProfileStringW(L"mon_layout", key, value, g_settings_path);
}

/* ---------- 端口/节点外观 ---------- */

static int mon_input_connected(const mon_node_ui *node, int row)
{
        moncfg_plugin *p = mon_plugin_at(node);
        const char *mode = node->in_modes[row];
        int i;

        if (strcmp(mode, "always") == 0) {
                return moncfg_has_binding(&g_moncfg, "always", p->name);
        }
        for (i = 0; i < g_moncfg.monitor_count; i++) {
                moncfg_plugin *m = &g_moncfg.monitors[i];
                if (strcmp(m->link_exec, p->name) == 0 &&
                    strcmp(m->link_mode, mode) == 0) {
                        return 1;
                }
        }
        return 0;
}

static void mon_style_port(int node_index, int row, int is_output)
{
        mon_node_ui *node = &g_mon_nodes[node_index];
        ui_widget_t *port;
        ui_widget_t *label;
        int active;
        int always = 0;

        if (is_output) {
                moncfg_plugin *p = mon_plugin_at(node);
                port = node->out_port;
                label = node->out_label;
                active = g_mon_out_selected == node_index ||
                         p->link_exec[0] != '\0';
        } else {
                if (row < 0 || row >= node->in_count) {
                        return;
                }
                port = node->in_port[row];
                label = node->in_label[row];
                active = mon_input_connected(node, row);
                always = strcmp(node->in_modes[row], "always") == 0;
        }
        if (port == NULL) {
                return;
        }
        if (active) {
                set_paint(port, always ? "fill-connected" : "fill-accent");
                set_paint(port, always ? "edge-connected"
                                          : "edge-selected");
        } else {
                set_paint(port, "fill-surface");
                set_paint(port, "edge-port");
        }
        if (label) {
                set_paint(label, active ? (always ? "fg-success" : "fg-accent")
                                          : "fg-muted");
        }
}

static void mon_update_all_ports(void)
{
        int i;
        int k;

        for (i = 0; i < g_mon_node_count; i++) {
                if (g_mon_nodes[i].kind == 0) {
                        mon_style_port(i, 0, 1);
                }
                for (k = 0; k < g_mon_nodes[i].in_count; k++) {
                        mon_style_port(i, k, 0);
                }
        }
}

static void mon_update_node_visual(int index)
{
        mon_node_ui *node = &g_mon_nodes[index];
        moncfg_plugin *p = mon_plugin_at(node);
        int selected = g_mon_sel_kind == node->kind &&
                       g_mon_sel_index == node->index;

        set_paint(node->node, selected ? "edge-selected" : "edge-panel");
        set_paint(node->node, selected ? "shadow-active" : "shadow-panel");
        st(node->node, "opacity", p->enabled ? "1" : "0.55");
        ui_text_set_content(node->title, p->display_name);
        ui_text_set_content(node->status_label, p->enabled ? "●" : "○");
        set_paint(node->status_label, p->enabled ? (node->kind == 0 ? "fg-accent" : "fg-warning")
                      : "fg-subtle");
        if (node->kind == 0 && node->body_label) {
                char buf[260] = "输出：";
                int i;
                for (i = 0; i < p->output_count; i++) {
                        if (i) strncat(buf, "/", sizeof(buf) - strlen(buf) - 1);
                        strncat(buf, moncfg_mode_label(p->outputs[i].id),
                                sizeof(buf) - strlen(buf) - 1);
                }
                if (p->output_count == 0) {
                        strncat(buf, "（未知）",
                                sizeof(buf) - strlen(buf) - 1);
                }
                if (p->link_exec[0]) {
                        size_t n = strlen(buf);
                        snprintf(buf + n, sizeof(buf) - n, "  → %s",
                                 p->link_exec);
                }
                if (p->persist) {
                        strncat(buf, "  [沿用]",
                                sizeof(buf) - strlen(buf) - 1);
                }
                ui_text_set_content(node->body_label, buf);
        }
}

static void mon_select_node(int index)
{
        g_mon_wire_sel[0] = '\0';
        g_mon_act_edit[0] = '\0';
        g_mon_insp_scroll = 0;
        if (index < 0 || index >= g_mon_node_count) {
                g_mon_sel_kind = -1;
                g_mon_sel_index = -1;
        } else {
                g_mon_sel_kind = g_mon_nodes[index].kind;
                g_mon_sel_index = g_mon_nodes[index].index;
        }
        mon_update_all_ports();
        {
                int i;
                for (i = 0; i < g_mon_node_count; i++) {
                        mon_update_node_visual(i);
                }
        }
        mon_update_wire_geometry();
        mon_refresh_inspector();
}

/* ---------- 连线绘制 ---------- */

static void mon_set_rect(ui_widget_t *w, float left, float top, float width,
                         float height)
{
        mon_set_px(w, "left", left);
        mon_set_px(w, "top", top);
        mon_set_px(w, "width", width);
        mon_set_px(w, "height", height);
}

static ui_widget_t *mon_make_segment(void)
{
        ui_widget_t *w = ui_create_widget(NULL);

        st(w, "position", "absolute");
        set_paint(w, "fill-wire");
        st(w, "pointer-events", "none");
        st(w, "border-radius", "1px");
        st(w, "left", "0px");
        st(w, "top", "0px");
        st(w, "width", "0px");
        st(w, "height", "2px");
        return w;
}

static void mon_update_wire_geometry(void)
{
        int i;

        for (i = 0; i < g_mon_wire_count; i++) {
                mon_wire_ui *wire = &g_mon_wires[i];
                mon_node_ui *m = &g_mon_nodes[wire->m_node];
                mon_node_ui *r = &g_mon_nodes[wire->r_node];
                float x1 = m->x + m->w - 10;
                float y1 = m->y + MON_M_OUT_Y;
                float x2 = r->x + 10;
                float y2 = r->y + MON_R_FIRST_Y + wire->in_row * MON_R_ROW_H;
                float mid = (x1 + x2) / 2.0f;
                float top = y1 < y2 ? y1 : y2;
                float height = y1 < y2 ? y2 - y1 : y1 - y2;

                if (mid < x1 + 6) {
                        mid = x1 + 6;
                }
                if (x2 > x1 + 20 && mid > x2 - 6) {
                        mid = x2 - 6;
                }
                if (height < 2) {
                        height = 2;
                }
                {
                        moncfg_plugin *mp = mon_plugin_at(m);
                        const char *color =
                            strcmp(g_mon_wire_sel, mp->name) == 0
                                ? "fill-wire-hot"
                                : "fill-wire";
                        set_paint(wire->h1, color);
                        set_paint(wire->v, color);
                        set_paint(wire->h2, color);
                }
                mon_set_rect(wire->h1, x1, y1 - 1, mid - x1, 2);
                mon_set_rect(wire->v, mid - 1, top, 2, height);
                mon_set_rect(wire->h2, mid, y2 - 1, x2 - mid, 2);
                mon_set_rect(wire->hit, mid - 7, top, 14, height);
        }
}

static void on_mon_wire_click(ui_widget_t *w, ui_event_t *e, void *arg)
{
        int index = (int)(intptr_t)e->data;
        mon_node_ui *node;
        moncfg_plugin *p;

        (void)w;
        (void)arg;
        e->cancel_bubble = true;
        if (index < 0 || index >= g_mon_node_count) {
                return;
        }
        node = &g_mon_nodes[index];
        p = mon_plugin_at(node);
        if (node->kind != 0 || p->link_exec[0] == '\0') {
                return;
        }
        mon_select_node(-1);
        strncpy(g_mon_wire_sel, p->name, sizeof(g_mon_wire_sel) - 1);
        g_mon_wire_sel[sizeof(g_mon_wire_sel) - 1] = '\0';
        strncpy(g_mon_act_edit, p->name, sizeof(g_mon_act_edit) - 1);
        g_mon_act_edit[sizeof(g_mon_act_edit) - 1] = '\0';
        g_mon_insp_scroll = 0;
        mon_update_wire_geometry();
        mon_refresh_inspector();
        mon_set_status("已选中箭头 M %s → R %s（%s），可配置行为激活指令。",
                       p->name, p->link_exec, p->link_mode);
}

static void mon_add_wire(int m_node, int r_node, int in_row)
{
        mon_wire_ui *wire;
        ui_widget_t *h1;
        ui_widget_t *v;
        ui_widget_t *h2;
        ui_widget_t *hit;

        if (g_mon_wire_count >= MON_UI_MAX_WIRES) {
                return;
        }
        h1 = mon_make_segment();
        v = mon_make_segment();
        h2 = mon_make_segment();
        hit = mon_make_segment();
        st(hit, "background-color", "rgba(47,111,237,0.06)");
        st(hit, "border-radius", "7px");
        st(hit, "pointer-events", "auto");
        ui_widget_on(hit, "click", on_mon_wire_click,
                     (void *)(intptr_t)m_node);
        ui_widget_append(g_mon_wire_layer, h1);
        ui_widget_append(g_mon_wire_layer, v);
        ui_widget_append(g_mon_wire_layer, h2);
        /* 点击命中区放在节点层之上（小竖条，不遮挡节点）。 */
        ui_widget_append(g_mon_graph, hit);
        wire = &g_mon_wires[g_mon_wire_count++];
        wire->m_node = m_node;
        wire->r_node = r_node;
        wire->in_row = in_row;
        wire->h1 = h1;
        wire->v = v;
        wire->h2 = h2;
        wire->hit = hit;
}

static int mon_find_r_node(const char *exec)
{
        int i;

        for (i = 0; i < g_mon_node_count; i++) {
                if (g_mon_nodes[i].kind != 1) {
                        continue;
                }
                if (strcmp(mon_plugin_at(&g_mon_nodes[i])->name, exec) == 0) {
                        return i;
                }
        }
        return -1;
}

static int mon_find_m_node(const char *monitor)
{
        int i;

        for (i = 0; i < g_mon_node_count; i++) {
                if (g_mon_nodes[i].kind != 0) {
                        continue;
                }
                if (strcmp(mon_plugin_at(&g_mon_nodes[i])->name, monitor) == 0) {
                        return i;
                }
        }
        return -1;
}

static void mon_rebuild_wires(void)
{
        int i;

        if (g_mon_wire_layer == NULL) {
                return;
        }
        for (i = 0; i < g_mon_wire_count; i++) {
                if (g_mon_wires[i].hit) {
                        ui_widget_destroy(g_mon_wires[i].hit);
                        g_mon_wires[i].hit = NULL;
                }
        }
        ui_widget_empty(g_mon_wire_layer);
        g_mon_wire_count = 0;

        /* 每个 M 最多一条线；R 可以有多个 M 输入。 */
        for (i = 0; i < g_moncfg.monitor_count; i++) {
                moncfg_plugin *m = &g_moncfg.monitors[i];
                int m_node;
                int r_node;
                int row;

                if (m->link_exec[0] == '\0' || m->link_mode[0] == '\0') {
                        continue;
                }
                m_node = mon_find_m_node(m->name);
                r_node = mon_find_r_node(m->link_exec);
                if (m_node < 0 || r_node < 0) {
                        continue;
                }
                row = mon_find_input_row(&g_mon_nodes[r_node], m->link_mode);
                if (row < 0) {
                        continue;
                }
                mon_add_wire(m_node, r_node, row);
        }
        mon_update_wire_geometry();
}

/* ---------- 拖动 ---------- */

static void mon_apply_node_pos(int index)
{
        mon_node_ui *node = &g_mon_nodes[index];

        mon_set_px(node->node, "left", node->x);
        mon_set_px(node->node, "top", node->y);
}

static void mon_cursor_local(float *lx, float *ly)
{
        POINT pt;
        float ox = 0;
        float oy = 0;
        HWND hwnd = app_window_hwnd();

        GetCursorPos(&pt);
        if (hwnd) {
                ScreenToClient(hwnd, &pt);
        }
        ui_widget_get_offset(g_mon_graph, NULL, &ox, &oy);
        *lx = (float)pt.x - ox;
        *ly = (float)pt.y - oy;
}

/* LCUI 在某些嵌套绝对定位控件上不派发 mousemove，拖动改为每帧轮询鼠标。 */
static void mon_poll_drag(void)
{
        float lx;
        float ly;
        mon_node_ui *node;

        if (g_mon_drag < 0 || g_mon_drag >= g_mon_node_count) {
                return;
        }
        if (!(GetAsyncKeyState(VK_LBUTTON) & 0x8000)) {
                mon_write_layout(&g_mon_nodes[g_mon_drag]);
                g_mon_drag = -1;
                return;
        }
        node = &g_mon_nodes[g_mon_drag];
        mon_cursor_local(&lx, &ly);
        node->x = lx - g_mon_drag_dx;
        node->y = ly - g_mon_drag_dy;
        if (node->x < 0) node->x = 0;
        if (node->y < 0) node->y = 0;
        if (node->x > 1200) node->x = 1200;
        if (node->y > 900) node->y = 900;
        mon_apply_node_pos(g_mon_drag);
        mon_update_wire_geometry();
}

static void mon_graph_local(ui_event_t *e, float *lx, float *ly)
{
        (void)e;
        mon_cursor_local(lx, ly);
}

/* ---------- 运行期全局键盘（插件 on_key） ---------- */

static int mon_key_text(uint32_t vk, char *out)
{
        static const char shifted[] = ")!@#$%^&*(";
        int shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        int caps = (GetKeyState(VK_CAPITAL) & 1) != 0;
        int ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        int alt = (GetKeyState(VK_MENU) & 0x8000) != 0;

        if (ctrl || alt) {
                return 0;
        }
        if (vk >= 'A' && vk <= 'Z') {
                char c = (char)vk;
                if (!shift && !caps) {
                        c = (char)(c - 'A' + 'a');
                }
                out[0] = c;
                return 1;
        }
        if (vk >= '0' && vk <= '9') {
                out[0] = shift ? shifted[vk - '0'] : (char)vk;
                return 1;
        }
        if (vk == VK_SPACE) {
                out[0] = ' ';
                return 1;
        }
        if (vk == VK_RETURN) {
                out[0] = '\n';
                return 1;
        }
        if (vk == VK_BACK) {
                out[0] = '\b';
                return 1;
        }
        if (vk == VK_TAB) {
                out[0] = '\t';
                return 1;
        }
        return 0;
}

static LRESULT CALLBACK mon_key_proc(int nCode, WPARAM wParam, LPARAM lParam)
{
        if (nCode == HC_ACTION &&
            (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN)) {
                KBDLLHOOKSTRUCT *k = (KBDLLHOOKSTRUCT *)lParam;
                char text[8];
                int len = mon_key_text(k->vkCode, text);
                LONG head = InterlockedIncrement(&g_mon_key_head);
                LONG idx = head - 1;
                if (head - g_mon_key_tail <= 256) {
                        mon_key_ev *ev = &g_mon_key_ring[idx & 255];
                        ev->vk = k->vkCode;
                        ev->len = len;
                        memset(ev->text, 0, sizeof(ev->text));
                        if (len > 0) {
                                ev->text[0] = text[0];
                        }
                }
        }
        return CallNextHookEx(g_mon_key_hook, nCode, wParam, lParam);
}

static void mon_install_key_hook(void)
{
        if (g_mon_key_hook != NULL) {
                return;
        }
        g_mon_key_head = 0;
        g_mon_key_tail = 0;
        g_mon_key_hook = SetWindowsHookExW(WH_KEYBOARD_LL, mon_key_proc,
                                           GetModuleHandleW(NULL), 0);
}

static void mon_uninstall_key_hook(void)
{
        if (g_mon_key_hook != NULL) {
                UnhookWindowsHookEx(g_mon_key_hook);
                g_mon_key_hook = NULL;
        }
}

static void mon_drain_keys(void)
{
        LONG tail = g_mon_key_tail;
        LONG head = g_mon_key_head;
        while (tail != head) {
                mon_key_ev *ev = &g_mon_key_ring[tail & 255];
                monrun_on_key(ev->vk, ev->text, ev->len);
                tail++;
        }
        g_mon_key_tail = tail;
}

static void mon_runtime_frame(void)
{
        uint64_t now;

        if (!monrun_active()) {
                if (g_mon_key_hook) {
                        mon_uninstall_key_hook();
                }
                return;
        }
        mon_drain_keys();
        monrun_poll();
        now = GetTickCount64();
        if (g_mon_sim_text_widget && now - g_mon_log_last_update >= 200) {
                const char *log = monrun_log();
                size_t len = strlen(log);
                const char *tail = log;
                g_mon_log_last_update = now;
                if (len > 1600) {
                        tail = log + len - 1600;
                }
                ui_text_set_content(g_mon_sim_text_widget, tail);
        }
}

static void on_mon_node_down(ui_widget_t *w, ui_event_t *e, void *arg)
{
        int index = (int)(intptr_t)e->data;
        float lx;
        float ly;
        mon_node_ui *node;

        (void)arg;

        (void)w;
        if (index < 0 || index >= g_mon_node_count) {
                return;
        }
        node = &g_mon_nodes[index];
        mon_graph_local(e, &lx, &ly);
        g_mon_drag = index;
        g_mon_drag_dx = lx - node->x;
        g_mon_drag_dy = ly - node->y;
        mon_select_node(index);
}

static void on_mon_graph_move(ui_widget_t *w, ui_event_t *e, void *arg)
{
        float lx;
        float ly;
        mon_node_ui *node;

        (void)w;
        (void)arg;
        if (g_mon_drag < 0 || g_mon_drag >= g_mon_node_count) {
                return;
        }
        node = &g_mon_nodes[g_mon_drag];
        mon_graph_local(e, &lx, &ly);
        node->x = lx - g_mon_drag_dx;
        node->y = ly - g_mon_drag_dy;
        if (node->x < 0) node->x = 0;
        if (node->y < 0) node->y = 0;
        if (node->x > 1200) node->x = 1200;
        if (node->y > 900) node->y = 900;
        mon_apply_node_pos(g_mon_drag);
        mon_update_wire_geometry();
}

static void on_mon_graph_up(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)e;
        (void)arg;
        if (g_mon_drag >= 0 && g_mon_drag < g_mon_node_count) {
                mon_write_layout(&g_mon_nodes[g_mon_drag]);
        }
        g_mon_drag = -1;
}

/* ---------- 节点/端口点击 ---------- */

static void on_mon_node_click(ui_widget_t *w, ui_event_t *e, void *arg)
{
        int index = (int)(intptr_t)e->data;

        (void)w;
        (void)arg;
        if (index >= 0 && index < g_mon_node_count) {
                mon_select_node(index);
        }
}

static void on_mon_port_over(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)e;
        (void)arg;
        set_paint(w, "fill-secondary-hover");
}

static void on_mon_port_out(ui_widget_t *w, ui_event_t *e, void *arg)
{
        intptr_t data = (intptr_t)e->data;
        int node_index = (int)(data >> 16);
        int row = (int)(data & 0xFFFF);

        (void)arg;
        (void)w;
        mon_style_port(node_index, row, row == 0xFFFF);
}

static void on_mon_output_click(ui_widget_t *w, ui_event_t *e, void *arg)
{
        int index = (int)(intptr_t)e->data;
        mon_node_ui *node;

        (void)w;
        (void)arg;
        if (index < 0 || index >= g_mon_node_count) {
                return;
        }
        node = &g_mon_nodes[index];
        if (g_mon_out_selected == index) {
                g_mon_out_selected = -1;
                mon_set_status("已取消 M 输出口选择。");
        } else {
                moncfg_plugin *p = mon_plugin_at(node);
                g_mon_out_selected = index;
                if (p->link_exec[0]) {
                        mon_set_status("已选中 M「%s」（当前 → %s / %s）：点击其它 R 输入口可移动连接。",
                                       p->display_name, p->link_exec,
                                       p->link_mode);
                } else {
                        mon_set_status("已选中 M「%s」输出口：点击 R 输入口连接。",
                                       p->display_name);
                }
        }
        mon_select_node(index);
        mon_update_all_ports();
}

static void on_mon_input_click(ui_widget_t *w, ui_event_t *e, void *arg)
{
        intptr_t data = (intptr_t)e->data;
        int node_index = (int)(data >> 16);
        int row = (int)(data & 0xFFFF);
        mon_node_ui *node;
        mon_node_ui *mnode;
        moncfg_plugin *p;
        moncfg_plugin *mp;
        const char *mode;
        int connected;
        int action = -1;
        int removed = 0;
        int compatible = 1;

        (void)w;
        (void)arg;
        if (node_index < 0 || node_index >= g_mon_node_count) {
                return;
        }
        node = &g_mon_nodes[node_index];
        if (node->kind != 1 || row < 0 || row >= node->in_count) {
                return;
        }
        p = mon_plugin_at(node);
        mode = node->in_modes[row];
        connected = mon_input_connected(node, row);

        if (strcmp(mode, "always") == 0) {
                /* 常驻输入与 M 无关：直接增删 bindings.always。 */
                action = moncfg_toggle_binding(&g_moncfg, mode, p->name);
                g_mon_out_selected = -1;
                if (action < 0) {
                        mon_set_status("绑定失败：数量超过上限。");
                        return;
                }
                if (moncfg_save(&g_moncfg)) {
                        g_mon_dirty = 0;
                        mon_set_status("%s：always -> %s（已保存）",
                                       action == 1 ? "已连接" : "已断开",
                                       p->name);
                } else {
                        g_mon_dirty = 1;
                }
        } else if (g_mon_out_selected >= 0) {
                mnode = &g_mon_nodes[g_mon_out_selected];
                if (mnode->kind != 0) {
                        g_mon_out_selected = -1;
                        return;
                }
                mp = mon_plugin_at(mnode);
                compatible = mon_monitor_has_mode(mnode, mode);
                moncfg_link_monitor(&g_moncfg, mp->name, mode, p->name);
                g_mon_out_selected = -1;
                if (moncfg_save(&g_moncfg)) {
                        g_mon_dirty = 0;
                        mon_set_status("已连接 M %s → R %s（%s）%s",
                                       mp->name, p->name, mode,
                                       compatible ? "" :
                                       "；注意该 M 不输出此模式，不会触发");
                } else {
                        g_mon_dirty = 1;
                        mon_set_status("已连接 M %s → R %s，但写回 config.json 失败。",
                                       mp->name, p->name);
                }
        } else if (connected) {
                int i;
                for (i = 0; i < g_moncfg.monitor_count; i++) {
                        moncfg_plugin *m = &g_moncfg.monitors[i];
                        if (strcmp(m->link_exec, p->name) == 0 &&
                            strcmp(m->link_mode, mode) == 0) {
                                removed++;
                        }
                }
                moncfg_unlink_input(&g_moncfg, mode, p->name);
                if (moncfg_save(&g_moncfg)) {
                        g_mon_dirty = 0;
                        mon_set_status("已断开 %d 个 M → %s（%s）。", removed,
                                       p->name, mode);
                } else {
                        g_mon_dirty = 1;
                }
        } else {
                mon_set_status("请先点击左侧 M 的「模式输出」口，再点此输入口连接。");
                mon_select_node(node_index);
                return;
        }
        mon_rebuild_wires();
        mon_update_all_ports();
        mon_select_node(node_index);
}

/* ---------- 全局设置 ---------- */

static int mon_read_int_allow_zero(ui_widget_t *w, int def)
{
        wchar_t buf[64];
        size_t n;
        wchar_t *end = NULL;
        long v;

        if (w == NULL) {
                return def;
        }
        n = ui_textinput_get_text_w(w, 0, 63, buf);
        buf[n < 63 ? n : 63] = L'\0';
        v = wcstol(buf, &end, 10);
        if (end == buf) {
                return def;
        }
        return (int)v;
}

static void on_mon_apply_settings(ui_widget_t *w, ui_event_t *e, void *arg)
{
        int interval;
        int minp;
        int cooldown;

        (void)w;
        (void)e;
        (void)arg;
        if (!g_mon_loaded) {
                mon_set_status("配置尚未加载。");
                return;
        }
        interval = read_int_input(g_mon_interval_input,
                                  g_moncfg.analysis_interval_ms);
        minp = read_int_input(g_mon_minprob_input, g_moncfg.min_probability);
        if (interval < 500) interval = 500;
        if (interval > 600000) interval = 600000;
        if (minp < 1) minp = 1;
        if (minp > 100) minp = 100;
        g_moncfg.analysis_interval_ms = interval;
        g_moncfg.min_probability = minp;

        cooldown = mon_read_int_allow_zero(g_mon_cooldown_input, -1);
        if (cooldown >= 0 && g_mon_sel_kind == 0 && g_mon_sel_index >= 0 &&
            g_mon_sel_index < g_moncfg.monitor_count) {
                if (cooldown > 600000) cooldown = 600000;
                g_moncfg.monitors[g_mon_sel_index].cooldown_ms = cooldown;
        }
        if (moncfg_save(&g_moncfg)) {
                g_mon_dirty = 0;
                mon_set_status("设置已保存（分析周期 %d ms，最低概率 %d）。",
                               g_moncfg.analysis_interval_ms,
                               g_moncfg.min_probability);
        } else {
                g_mon_dirty = 1;
                mon_set_status("设置未能写回 config.json。");
        }
        mon_refresh_inspector();
}

static void on_mon_toggle_enabled(ui_widget_t *w, ui_event_t *e, void *arg)
{
        moncfg_plugin *p = NULL;

        (void)w;
        (void)e;
        (void)arg;
        if (g_mon_sel_kind == 0 && g_mon_sel_index >= 0 &&
            g_mon_sel_index < g_moncfg.monitor_count) {
                p = &g_moncfg.monitors[g_mon_sel_index];
        } else if (g_mon_sel_kind == 1 && g_mon_sel_index >= 0 &&
                   g_mon_sel_index < g_moncfg.executor_count) {
                p = &g_moncfg.executors[g_mon_sel_index];
        }
        if (p == NULL) {
                return;
        }
        p->enabled = !p->enabled;
        if (moncfg_save(&g_moncfg)) {
                g_mon_dirty = 0;
                mon_set_status("%s 已%s（已保存）。", p->name,
                               p->enabled ? "启用" : "停用");
        } else {
                g_mon_dirty = 1;
                mon_set_status("已切换 %s，但写回 config.json 失败。", p->name);
        }
        {
                int i;
                for (i = 0; i < g_mon_node_count; i++) {
                        mon_update_node_visual(i);
                }
        }
        mon_refresh_inspector();
}

/* ---------- 仿真 ---------- */

static void mon_copy_sim_log(const char *src)
{
        size_t len = strlen(src);

        if (len < sizeof(g_mon_sim_text) - 64) {
                strncpy(g_mon_sim_text, src, sizeof(g_mon_sim_text) - 1);
                g_mon_sim_text[sizeof(g_mon_sim_text) - 1] = '\0';
                return;
        }
        /* 太长时保留开头结论和末尾实际串口输出。 */
        {
                size_t head = 700;
                size_t tail = 1200;
                size_t pos = 0;
                size_t n = len > head ? head : len;
                memcpy(g_mon_sim_text, src, n);
                pos = n;
                n = (size_t)snprintf(g_mon_sim_text + pos,
                                     sizeof(g_mon_sim_text) - pos,
                                     "\n... (中间省略) ...\n");
                pos += n;
                if (len > tail) {
                        memcpy(g_mon_sim_text + pos, src + len - tail, tail);
                        pos += tail;
                }
                g_mon_sim_text[pos] = '\0';
        }
}

static void mon_show_sim_popup(void)
{
        if (g_mon_sim_popup == NULL) {
                return;
        }
        if (g_mon_sim_text_widget) {
                ui_text_set_content(g_mon_sim_text_widget,
                                    g_mon_sim_text[0] ? g_mon_sim_text
                                                      : "尚未运行仿真。");
        }
        st(g_mon_sim_popup, "display", "flex");
}

static void on_mon_sim_close(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)e;
        (void)arg;
        mon_uninstall_key_hook();
        if (monrun_active()) {
                monrun_stop();
                mon_set_status("已停止插件运行。");
        }
        if (g_mon_sim_popup) {
                st(g_mon_sim_popup, "display", "none");
        }
}

static void mon_run_sim(int scenario)
{
        static const char *names[3] = {"打字", "全屏观影", "浏览器浏览"};
        char buf[4096];

        if (!g_mon_loaded) {
                mon_set_status("请先重新读取 PC_Monitor 配置。");
                return;
        }
        if (!moncfg_simulate(&g_moncfg, scenario, buf, sizeof(buf))) {
                snprintf(g_mon_sim_text, sizeof(g_mon_sim_text),
                         "仿真失败：%s", g_moncfg.error);
        } else {
                mon_copy_sim_log(buf);
        }
        mon_set_status("仿真完成：%s（日志已弹出；不会写入设备）。",
                       names[scenario >= 0 && scenario <= 2 ? scenario : 0]);
        mon_show_sim_popup();
}

static void on_mon_sim_typing(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)e;
        (void)arg;
        mon_run_sim(0);
}

static void on_mon_sim_watching(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)e;
        (void)arg;
        mon_run_sim(1);
}

static void on_mon_sim_browsing(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)e;
        (void)arg;
        mon_run_sim(2);
}

static void on_mon_play_over(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)e;
        (void)arg;
        set_paint(w, "fill-secondary-hover");
}

static void on_mon_play_out(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)e;
        (void)arg;
        set_paint(w, "fill-secondary");
}

static void on_mon_node_play(ui_widget_t *w, ui_event_t *e, void *arg)
{
        int node_index = (int)(intptr_t)e->data;
        mon_node_ui *node;
        moncfg_plugin *p;
        char msg[256];

        (void)w;
        (void)arg;
        e->cancel_bubble = true;
        if (!g_mon_loaded) {
                mon_set_status("配置尚未加载。");
                return;
        }
        if (node_index < 0 || node_index >= g_mon_node_count) {
                return;
        }
        node = &g_mon_nodes[node_index];
        p = mon_plugin_at(node);
        mon_select_node(node_index);
        mon_uninstall_key_hook();
        monrun_stop();
        if (monrun_start(&g_moncfg, node->kind == 0 ? 'M' : 'R', p->name, msg,
                         sizeof(msg))) {
                mon_install_key_hook();
                g_mon_log_last_update = 0;
                snprintf(g_mon_sim_text, sizeof(g_mon_sim_text), "%s\n",
                         monrun_log());
                mon_set_status("%s；关闭运行日志即停止。", msg);
        } else {
                snprintf(g_mon_sim_text, sizeof(g_mon_sim_text), "%s\n",
                         monrun_log());
                mon_set_status("启用失败：%s", msg);
        }
        mon_show_sim_popup();
}

/* ---------- Inspector ---------- */

static ui_widget_t *mon_row(void)
{
        ui_widget_t *row = ui_create_widget(NULL);

        st(row, "display", "flex");
        st(row, "flex-direction", "row");
        st(row, "align-items", "center");
        st(row, "width", "100%");
        st(row, "flex-shrink", "0");
        st(row, "margin-top", "4px");
        return row;
}

static ui_widget_t *mon_small_input(const char *value, const char *width)
{
        ui_widget_t *w = make_text_input(value, width, NULL);

        st(w, "height", "26px");
        st(w, "font-size", "13px");
        st(w, "padding", "2px 6px");
        st(w, "flex-shrink", "0");
        return w;
}

static void mon_add_wrapped(ui_widget_t *parent, const char *text,
                            const char *size, const char *color)
{
        ui_widget_t *w = make_text(text, size, color, 0);

        make_wrap(w);
        st(w, "width", "100%");
        st(w, "flex-shrink", "0");
        st(w, "margin-top", "2px");
        ui_widget_append(parent, w);
}

static ui_widget_t *mon_make_button(const char *text,
                                    ui_event_handler_t click,
                                    void *click_data,
                                    ui_widget_t **label_out)
{
        action_btn_t *a;
        ui_widget_t *btn;
        ui_widget_t *label;

        if (g_mon_action_count >= MON_ACTION_MAX) {
                return NULL;
        }
        a = &g_mon_actions[g_mon_action_count++];
        a->base = "fill-secondary";
        a->hover = "fill-secondary-hover";
        a->press = "fill-secondary-press";

        btn = ui_create_widget(NULL);
        st(btn, "height", "32px");
        st(btn, "padding", "0px 14px");
        st(btn, "box-sizing", "border-box");
        st(btn, "display", "flex");
        st(btn, "align-items", "center");
        st(btn, "justify-content", "center");
        st(btn, "border-radius", "4px");
        set_paint(btn, a->base);
        st(btn, "border", "none");
        st(btn, "flex-shrink", "0");

        label = make_text(text, "12px", "fg-title", 0);
        st(label, "pointer-events", "none");
        st(label, "white-space", "nowrap");
        ui_widget_append(btn, label);

        a->btn = btn;
        a->label = label;
        ui_widget_on(btn, "mouseover", on_action_over, a);
        ui_widget_on(btn, "mouseout", on_action_out, a);
        ui_widget_on(btn, "mousedown", on_action_down, a);
        ui_widget_on(btn, "mouseup", on_action_up, a);
        if (click != NULL) {
                ui_widget_on(btn, "click", click, click_data);
        }
        if (label_out) {
                *label_out = label;
        }
        return btn;
}

static void mon_default_port(char *out, size_t cap)
{
        wchar_t value[64];
        char u8[64];

        if (cap == 0) return;
        GetPrivateProfileStringW(L"esp", L"port", L"COM6", value, 64, g_settings_path);
        WideCharToMultiByte(CP_UTF8, 0, value, -1, u8, 64, NULL, NULL);
        strncpy(out, u8, cap - 1);
        out[cap - 1] = '\0';
}

static void mon_save_port(const char *port)
{
        wchar_t value[64];

        MultiByteToWideChar(CP_UTF8, 0, port, -1, value, 64);
        WritePrivateProfileStringW(L"esp", L"port", value, g_settings_path);
}

static void mon_update_conn_ui(void)
{
        char port[64] = "";
        const wchar_t *wp = esp_link_port();

        if (wp && wp[0]) {
                WideCharToMultiByte(CP_UTF8, 0, wp, -1, port, 64, NULL, NULL);
        }
        if (g_mon_conn_label) {
                ui_text_set_content(g_mon_conn_label,
                                    esp_link_is_open() ? "断开ESP32"
                                                       : "连接ESP32");
        }
        toggle_apply_visual(g_mon_conn_toggle, esp_link_is_open());
        if (g_mon_conn_status) {
                char buf[128];
                if (esp_link_is_open()) {
                        snprintf(buf, sizeof(buf), "已连接 %s", port);
                } else {
                        strcpy(buf, "未连接");
                }
                ui_text_set_content(g_mon_conn_status, buf);
                set_paint(g_mon_conn_status, esp_link_is_open() ? "fg-success" : "fg-subtle");
        }
        update_connection_indicator();
}

static void mon_auto_connect(int full_scan)
{
        char preferred[64];
        wchar_t wpreferred[64];
        char msg[256];
        char actual[64] = "";

        if (esp_link_is_open()) {
                return;
        }
        mon_default_port(preferred, sizeof(preferred));
        if (preferred[0] == '\0') {
                strcpy(preferred, "COM6");
        }
        MultiByteToWideChar(CP_UTF8, 0, preferred, -1, wpreferred, 64);

        bool connected;
        if (full_scan) {
                if (g_mon_port_input) {
                        read_input_u8(g_mon_port_input, g_mon_manual_port,
                                      sizeof(g_mon_manual_port));
                }
                if (g_mon_manual_port[0]) {
                        wchar_t port[64];
                        MultiByteToWideChar(CP_UTF8, 0, g_mon_manual_port, -1, port, 64);
                        if (!esp_link_valid_com(port)) {
                                mon_set_status("请输入 COM 口编号，例如 COM45，留空可自动查找。");
                                return;
                        }
                        connected = esp_link_probe(port, msg, sizeof(msg), 1600);
                } else {
                        connected = esp_link_connect_auto(wpreferred, msg, sizeof(msg));
                }
                if (connected) {
                        mon_set_status("%s。节点仿真的 ml 指令将发送到设备。", msg);
                } else {
                        mon_set_status("连接失败：%s", msg);
                }
        } else {
                connected = esp_link_probe(wpreferred, msg, sizeof(msg), 600);
        }
        if (connected) {
                WideCharToMultiByte(CP_UTF8, 0, esp_link_port(), -1,
                                    actual, 64, NULL, NULL);
                mon_save_port(actual);
        }
        mon_update_conn_ui();
}

static void on_mon_connect_click(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)e;
        (void)arg;
        if (esp_link_is_open()) {
                esp_link_send_line("ul:all");
                esp_link_close();
                mon_update_conn_ui();
                mon_set_status("已断开 ESP32。");
                return;
        }
        mon_auto_connect(1);
}

/* 把仿真日志里的 [串口] 行发送到设备。跳过 ml:k，保留画面便于观察。 */
static int mon_replay_serial(const char *log)
{
        const char *p = log;
        int sent = 0;
        int failed = 0;

        if (!esp_link_is_open()) {
                return 0;
        }
        esp_link_send_line("ul:all");
        while (p && *p) {
                const char *eol = strchr(p, '\n');
                size_t len = eol ? (size_t)(eol - p) : strlen(p);
                const char *tag = strstr(p, "[串口] ");
                if (tag && tag < p + len) {
                        const char *cmd = tag + strlen("[串口] ");
                        size_t n = (size_t)((p + len) - cmd);
                        char line[512];
                        if (n >= sizeof(line)) {
                                n = sizeof(line) - 1;
                        }
                        memcpy(line, cmd, n);
                        line[n] = '\0';
                        while (n > 0 && line[n - 1] == '\r') {
                                line[--n] = '\0';
                        }
                        if (strstr(line, "ml:k") == NULL &&
                            strcmp(line, "ul:all") != 0) {
                                if (esp_link_send_line(line)) {
                                        sent++;
                                } else {
                                        failed++;
                                }
                        }
                }
                if (!eol) {
                        break;
                }
                p = eol + 1;
        }
        if (sent || failed) {
                size_t len = strlen(g_mon_sim_text);
                snprintf(g_mon_sim_text + len,
                         sizeof(g_mon_sim_text) - len,
                         "\n[真实] 已向 ESP32 发送 %d 条指令%s（ml:k 已跳过以保留画面）\n",
                         sent, failed ? "，部分失败" : "");
        }
        return sent;
}

static void mon_inspector_clamp_scroll(void)
{
        float view_h;
        float content_h;
        float max_scroll;
        char top[32];

        if (g_mon_inspector_view == NULL || g_mon_inspector == NULL) {
                return;
        }
        ui_widget_reflow(g_mon_inspector_view);
        ui_widget_reflow(g_mon_inspector);
        view_h = g_mon_inspector_view->content_box.height;
        content_h = g_mon_inspector->border_box.height;
        max_scroll = content_h - view_h;
        if (max_scroll < 0) {
                max_scroll = 0;
        }
        if (g_mon_insp_scroll < 0) {
                g_mon_insp_scroll = 0;
        } else if (g_mon_insp_scroll > max_scroll) {
                g_mon_insp_scroll = max_scroll;
        }
        snprintf(top, sizeof(top), "%.0fpx", -g_mon_insp_scroll);
        st(g_mon_inspector, "top", top);
}

static void on_mon_inspector_wheel(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)arg;
        if (e->wheel.delta_y == 0) {
                return;
        }
        g_mon_insp_scroll -= e->wheel.delta_y / 3.0f;
        mon_inspector_clamp_scroll();
        e->cancel_bubble = true;
}

static void on_mon_toggle_persist(ui_widget_t *w, ui_event_t *e, void *arg)
{
        moncfg_plugin *p = NULL;

        (void)w;
        (void)e;
        (void)arg;
        if (g_mon_sel_kind == 0 && g_mon_sel_index >= 0 &&
            g_mon_sel_index < g_moncfg.monitor_count) {
                p = &g_moncfg.monitors[g_mon_sel_index];
        }
        if (p == NULL) {
                return;
        }
        p->persist = !p->persist;
        if (moncfg_save(&g_moncfg)) {
                g_mon_dirty = 0;
                mon_set_status("M %s 分析失败沿用：%s（箭头指令仍会执行）",
                               p->name, p->persist ? "开" : "关");
        } else {
                g_mon_dirty = 1;
                mon_set_status("已切换沿用开关，但写回 config.json 失败。");
        }
        {
                int i;
                for (i = 0; i < g_mon_node_count; i++) {
                        mon_update_node_visual(i);
                }
        }
        mon_refresh_inspector();
}

/* ---------- 箭头行为激活设置 ---------- */

static void on_mon_behavior_back(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)e;
        (void)arg;
        g_mon_wire_sel[0] = '\0';
        g_mon_act_edit[0] = '\0';
        mon_update_wire_geometry();
        mon_refresh_inspector();
}

static void on_mon_act_type_click(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        g_mon_act_type = (int)(intptr_t)e->data;
        mon_refresh_inspector();
}

static void mon_action_summary(const moncfg_action *a, char *out, size_t cap)
{
        if (a->type == MONCFG_ACT_SERIAL) {
                snprintf(out, cap, "串口: %.200s", a->text);
        } else if (a->type == MONCFG_ACT_DELAY) {
                snprintf(out, cap, "等待 %d ms", a->value);
        } else if (a->type == MONCFG_ACT_WAIT_SERIAL) {
                snprintf(out, cap, "等待串口: %.120s（超时 %d ms）", a->text,
                         a->value);
        } else {
                snprintf(out, cap, "日志: %.200s", a->text);
        }
}

static void on_mon_action_add(ui_widget_t *w, ui_event_t *e, void *arg)
{
        moncfg_action a;
        char text[256];

        (void)w;
        (void)e;
        (void)arg;
        memset(&a, 0, sizeof(a));
        if (g_mon_act_type == MONCFG_ACT_DELAY) {
                a.type = MONCFG_ACT_DELAY;
                a.value = read_int_input(g_mon_act_input, 100);
        } else {
                read_input_u8(g_mon_act_input, text, sizeof(text));
                if (text[0] == '\0') {
                        mon_set_status("请输入指令内容。");
                        return;
                }
                if (g_mon_act_type == MONCFG_ACT_WAIT_SERIAL) {
                        a.type = MONCFG_ACT_WAIT_SERIAL;
                        a.value = 2000;
                } else {
                        a.type = MONCFG_ACT_SERIAL;
                }
                strncpy(a.text, text, sizeof(a.text) - 1);
        }
        if (!moncfg_add_action(&g_moncfg, g_mon_act_edit, &a)) {
                mon_set_status("添加失败：该 M 的箭头指令已满（最多 %d 条）。",
                               MONCFG_MAX_ACTIONS);
                return;
        }
        moncfg_save(&g_moncfg);
        mon_set_status("已添加行为指令（已保存）。");
        mon_refresh_inspector();
}

static void on_mon_action_delete(ui_widget_t *w, ui_event_t *e, void *arg)
{
        int index = (int)(intptr_t)e->data;

        (void)w;
        if (moncfg_remove_action(&g_moncfg, g_mon_act_edit, index)) {
                moncfg_save(&g_moncfg);
                mon_set_status("已删除行为指令（已保存）。");
        }
        mon_refresh_inspector();
}

static void mon_build_behavior_editor(int full)
{
        const char *name = g_mon_act_edit[0] ? g_mon_act_edit : g_mon_wire_sel;
        moncfg_plugin *m = moncfg_find_monitor(&g_moncfg, name);
        ui_widget_t *title;
        ui_widget_t *row;
        ui_widget_t *label;
        ui_widget_t *btn;
        char buf[512];
        int i;

        if (m == NULL) {
                g_mon_wire_sel[0] = '\0';
                g_mon_act_edit[0] = '\0';
                return;
        }
        title = make_text("行为激活设置", full ? "16px" : "13px", "fg-title", 1);
        st(title, "margin-top", full ? "0px" : "8px");
        ui_widget_append(g_mon_inspector, title);
        snprintf(buf, sizeof(buf), "M %s → R %s（%s）", m->name,
                 m->link_exec, m->link_mode);
        mon_add_wrapped(g_mon_inspector, buf, "11px", "fg-accent");

        if (m->persist) {
                mon_add_wrapped(g_mon_inspector,
                                "沿用已开启：分析失败时继续保留当前 R；箭头指令仍在模式激活时执行。",
                                "10px", "fg-error");
        } else {
                mon_add_wrapped(g_mon_inspector,
                                "M 触发该模式后，按顺序执行下列指令；执行完毕再启用 R。",
                                "10px", "fg-muted");
        }

        if (m->action_count == 0) {
                mon_add_wrapped(g_mon_inspector, "尚无指令。", "11px",
                                "fg-subtle");
        }
        for (i = 0; i < m->action_count; i++) {
                char summary[360];
                mon_action_summary(&m->actions[i], summary, sizeof(summary));
                row = mon_row();
                ui_widget_append(g_mon_inspector, row);
                label = make_text(summary, "10px", "fg-body", 0);
                st(label, "flex-grow", "1");
                st(label, "min-width", "0");
                st(label, "white-space", "nowrap");
                ui_widget_append(row, label);
                {
                        ui_widget_t *del = make_delete_button(
                            on_mon_action_delete, (void *)(intptr_t)i);

                        st(del, "margin-left", "4px");
                        ui_widget_append(row, del);
                }
        }

        row = mon_row();
        st(row, "margin-top", "8px");
        ui_widget_append(g_mon_inspector, row);
        {
                static const char *names[3] = {"串口指令", "延时", "等待串口"};
                int types[3] = {MONCFG_ACT_SERIAL, MONCFG_ACT_DELAY,
                                MONCFG_ACT_WAIT_SERIAL};
                for (i = 0; i < 3; i++) {
                        btn = mon_make_button(names[i], on_mon_act_type_click,
                                              (void *)(intptr_t)types[i],
                                              NULL);
                        st(btn, "height", "26px");
                        st(btn, "padding", "0px 6px");
                        if (i) st(btn, "margin-left", "4px");
                        if (g_mon_act_type == types[i]) {
                                set_paint(btn, "fill-secondary-press");
                        }
                        ui_widget_append(row, btn);
                }
        }

        row = mon_row();
        ui_widget_append(g_mon_inspector, row);
        if (g_mon_act_type == MONCFG_ACT_SERIAL) {
                g_mon_act_input = make_text_input("", "150px",
                                                  "输入 ESP32 串口指令");
        } else if (g_mon_act_type == MONCFG_ACT_DELAY) {
                g_mon_act_input = make_text_input("100", "70px", "ms");
        } else {
                g_mon_act_input = make_text_input("bk:esp", "120px",
                                                  "等待返回文本");
        }
        st(g_mon_act_input, "height", "26px");
        st(g_mon_act_input, "font-size", "11px");
        st(g_mon_act_input, "padding", "2px 6px");
        st(g_mon_act_input, "flex-shrink", "0");
        ui_widget_append(row, g_mon_act_input);
        btn = mon_make_button("添加", on_mon_action_add, NULL, NULL);
        st(btn, "height", "26px");
        st(btn, "padding", "0px 8px");
        st(btn, "margin-left", "4px");
        ui_widget_append(row, btn);

        row = mon_row();
        ui_widget_append(g_mon_inspector, row);
        btn = mon_make_button("打开指令编辑器", on_sidebar_editor_click, NULL,
                              NULL);
        st(btn, "height", "24px");
        st(btn, "padding", "0px 8px");
        st(btn, "flex-shrink", "0");
        ui_widget_append(row, btn);
        if (full) {
                btn = mon_make_button("返回", on_mon_behavior_back, NULL,
                                      NULL);
                st(btn, "height", "24px");
                st(btn, "padding", "0px 8px");
                st(btn, "margin-left", "6px");
                ui_widget_append(row, btn);
        }

        if (g_mon_act_type == MONCFG_ACT_SERIAL) {
                mon_add_wrapped(g_mon_inspector,
                                "可先在指令编辑器生成指令并复制到这里；发送前会写入运行日志。",
                                "10px", "fg-subtle");
        } else if (g_mon_act_type == MONCFG_ACT_DELAY) {
                mon_add_wrapped(g_mon_inspector,
                                "延时期间不启用 R；到时间后继续执行下一条。",
                                "10px", "fg-subtle");
        } else {
                mon_add_wrapped(g_mon_inspector,
                                "等待 ESP32 返回包含该文本的行（默认超时 2000ms）；超时后继续。",
                                "10px", "fg-subtle");
        }
}

static void mon_refresh_inspector(void)
{
        ui_widget_t *title;
        ui_widget_t *row;
        ui_widget_t *btn;
        char buf[700];
        char buf2[700];
        int i;

        if (g_mon_inspector == NULL) {
                return;
        }
        if (g_mon_port_input) {
                read_input_u8(g_mon_port_input, g_mon_manual_port,
                              sizeof(g_mon_manual_port));
                g_mon_port_input = NULL;
        }
        ui_widget_empty(g_mon_inspector);
        g_mon_action_count = 0;
        g_mon_toggle_count = 0;
        g_mon_interval_input = NULL;
        g_mon_minprob_input = NULL;
        g_mon_cooldown_input = NULL;
        g_mon_conn_status = NULL;
        g_mon_act_input = NULL;
        if (g_mon_wire_sel[0]) {
                strncpy(g_mon_act_edit, g_mon_wire_sel,
                        sizeof(g_mon_act_edit) - 1);
                g_mon_act_edit[sizeof(g_mon_act_edit) - 1] = '\0';
                mon_build_behavior_editor(1);
                mon_inspector_clamp_scroll();
                return;
        }

        title = make_text("ESP32 真实测试", "16px", "fg-title", 1);
        ui_widget_append(g_mon_inspector, title);

        row = mon_row();
        ui_widget_append(g_mon_inspector, row);
        g_mon_conn_status = make_text("未连接", "10px", "fg-subtle", 0);
        st(g_mon_conn_status, "white-space", "nowrap");
        ui_widget_append(row, g_mon_conn_status);
        g_mon_port_input = make_text_input(g_mon_manual_port, "100%", "COM 口 · 留空自动查找");
        st(g_mon_port_input, "height", "29px");
        st(g_mon_port_input, "font-size", "12px");
        st(g_mon_port_input, "margin-top", "4px");
        ui_widget_append(g_mon_inspector, g_mon_port_input);
        mon_update_conn_ui();

        title = make_text("全局设置", "16px", "fg-title", 1);
        st(title, "margin-top", "8px");
        ui_widget_append(g_mon_inspector, title);

        row = mon_row();
        ui_widget_append(g_mon_inspector, row);
        ui_widget_append(row, make_text("分析周期", "12px", "fg-body", 0));
        snprintf(buf, sizeof(buf), "%d", g_moncfg.analysis_interval_ms);
        g_mon_interval_input = mon_small_input(buf, "72px");
        st(g_mon_interval_input, "margin-left", "8px");
        ui_widget_append(row, g_mon_interval_input);
        ui_widget_append(row, make_text(" ms", "12px", "fg-muted", 0));

        row = mon_row();
        ui_widget_append(g_mon_inspector, row);
        {
                ui_widget_t *label = make_text("最低概率", "12px", "fg-muted", 0);

                st(label, "white-space", "nowrap");
                st(label, "flex-shrink", "0");
                ui_widget_append(row, label);
        }
        snprintf(buf, sizeof(buf), "%d", g_moncfg.min_probability);
        g_mon_minprob_input = mon_small_input(buf, "56px");
        st(g_mon_minprob_input, "margin-left", "8px");
        ui_widget_append(row, g_mon_minprob_input);
        ui_widget_append(row, make_text(" %", "11px", "fg-muted", 0));

        mon_add_wrapped(g_mon_inspector,
                        "修改上方数值后，点页面顶部的「应用设置」写回 config.json。",
                        "10px", "fg-subtle");

        title = make_text("选中节点", "16px", "fg-title", 1);
        st(title, "margin-top", "10px");
        ui_widget_append(g_mon_inspector, title);

        if (g_mon_sel_kind < 0 || g_mon_sel_index < 0) {
                mon_add_wrapped(g_mon_inspector,
                                "点击画布中的 M/R 节点查看详情；拖动节点标题可移动。",
                                "12px", "fg-muted");
        } else {
                moncfg_plugin *p = g_mon_sel_kind == 0
                                       ? &g_moncfg.monitors[g_mon_sel_index]
                                       : &g_moncfg.executors[g_mon_sel_index];
                snprintf(buf, sizeof(buf), "%s  (%s)", p->display_name, p->name);
                ui_widget_append(g_mon_inspector,
                                 make_text(buf, "14px", "fg-title", 1));
                snprintf(buf, sizeof(buf), "类型：%s    版本：v%s    状态：%s",
                         g_mon_sel_kind == 0 ? "M 监控" : "R 执行",
                         p->version[0] ? p->version : "?",
                         p->enabled ? "启用" : "停用");
                mon_add_wrapped(g_mon_inspector, buf, "11px", "fg-body");
                if (p->metadata_error[0]) {
                        snprintf(buf, sizeof(buf), "元数据：%s", p->metadata_error);
                        mon_add_wrapped(g_mon_inspector, buf, "11px", "fg-error");
                }
                if (p->description[0]) {
                        mon_add_wrapped(g_mon_inspector, p->description,
                                        "11px", "fg-muted");
                }
                if (p->config_path[0]) {
                        snprintf(buf, sizeof(buf), "配置：%s", p->config_path);
                } else {
                        snprintf(buf, sizeof(buf), "配置：config.json 内联");
                }
                mon_add_wrapped(g_mon_inspector, buf, "10px", "fg-subtle");

                row = mon_row();
                ui_widget_append(g_mon_inspector, row);
                ui_widget_append(row, make_text("插件启用", "12px",
                                                "fg-body", 0));
                {
                        toggle_btn_t *tg = make_mon_toggle(
                            p->enabled, on_mon_toggle_enabled, NULL);

                        if (tg) {
                                st(tg->track, "margin-left", "8px");
                                ui_widget_append(row, tg->track);
                        }
                }
                {
                        ui_widget_t *state = make_text(
                            p->enabled ? "启用" : "停用", "11px", "fg-subtle", 0);

                        st(state, "margin-left", "6px");
                        ui_widget_append(row, state);
                }

                if (g_mon_sel_kind == 0) {
                        row = mon_row();
                        ui_widget_append(g_mon_inspector, row);
                        ui_widget_append(row, make_text("冷却(ms)", "12px",
                                                        "fg-body", 0));
                        snprintf(buf, sizeof(buf), "%d", p->cooldown_ms);
                        g_mon_cooldown_input = mon_small_input(buf, "82px");
                        st(g_mon_cooldown_input, "margin-left", "8px");
                        ui_widget_append(row, g_mon_cooldown_input);
                        ui_widget_append(row, make_text(" 应用设置保存", "10px",
                                                        "fg-subtle", 0));

                        row = mon_row();
                        st(row, "margin-top", "8px");
                        ui_widget_append(g_mon_inspector, row);
                        ui_widget_append(row,
                                         make_text("分析失败沿用", "12px",
                                                   "fg-body", 0));
                        {
                                toggle_btn_t *tg = make_mon_toggle(
                                    p->persist, on_mon_toggle_persist, NULL);

                                if (tg) {
                                        st(tg->track, "margin-left", "8px");
                                        ui_widget_append(row, tg->track);
                                }
                        }
                        {
                                ui_widget_t *state = make_text(
                                    p->persist ? "开" : "关", "11px",
                                    "fg-subtle", 0);

                                st(state, "margin-left", "6px");
                                ui_widget_append(row, state);
                        }
                        if (p->persist) {
                                mon_add_wrapped(
                                    g_mon_inspector,
                                    "开启：该 M 上次激活后识别失败、且无其他 M 命中时，继续启用它开启的 R；箭头指令在模式激活时仍执行。",
                                    "10px", "fg-subtle");
                        }
                        strncpy(g_mon_act_edit, p->name,
                                sizeof(g_mon_act_edit) - 1);
                        g_mon_act_edit[sizeof(g_mon_act_edit) - 1] = '\0';
                        mon_build_behavior_editor(0);
                } else {
                        buf[0] = '\0';
                        for (i = 0; i < p->input_count; i++) {
                                if (i) strncat(buf, ", ", sizeof(buf) - strlen(buf) - 1);
                                strncat(buf, p->inputs[i].id,
                                        sizeof(buf) - strlen(buf) - 1);
                        }
                        strncat(buf, ", always",
                                sizeof(buf) - strlen(buf) - 1);
                        snprintf(buf2, sizeof(buf2), "输入口：%s", buf);
                        mon_add_wrapped(g_mon_inspector, buf2, "10px", "fg-subtle");
                        buf[0] = '\0';
                        for (i = 0; i < g_moncfg.binding_count; i++) {
                                if (strcmp(g_moncfg.bindings[i].exec, p->name) !=
                                    0) {
                                        continue;
                                }
                                if (buf[0]) {
                                        strncat(buf, ", ",
                                                sizeof(buf) - strlen(buf) - 1);
                                }
                                strncat(buf, g_moncfg.bindings[i].mode,
                                        sizeof(buf) - strlen(buf) - 1);
                        }
                        snprintf(buf2, sizeof(buf2), "已绑定模式：%s",
                                 buf[0] ? buf : "（无）");
                        mon_add_wrapped(g_mon_inspector, buf2, "10px", "fg-subtle");
                }
        }
        mon_inspector_clamp_scroll();
}

/* ---------- 画布构建 ---------- */

static void mon_init_ports_for_r(mon_node_ui *node, moncfg_plugin *p)
{
        int i;

        node->in_count = 0;
        for (i = 0; i < p->input_count && node->in_count < MON_UI_MAX_PORTS;
             i++) {
                strncpy(node->in_modes[node->in_count], p->inputs[i].id,
                        MONCFG_MODE_MAX - 1);
                node->in_count++;
        }
        if (node->in_count < MON_UI_MAX_PORTS) {
                for (i = 0; i < node->in_count; i++) {
                        if (strcmp(node->in_modes[i], "always") == 0) {
                                return;
                        }
                }
                strcpy(node->in_modes[node->in_count++], "always");
        }
}

static void mon_make_node(mon_node_ui *node, int kind, int index, int node_index)
{
        moncfg_plugin *p = kind == 0 ? &g_moncfg.monitors[index]
                                     : &g_moncfg.executors[index];
        ui_widget_t *header;
        ui_widget_t *badge;
        ui_widget_t *title_col;
        ui_widget_t *display;
        ui_widget_t *name;
        ui_widget_t *status;
        void *node_data = (void *)(intptr_t)node_index;
        char buf[512];

        memset(node, 0, sizeof(*node));
        node->kind = kind;
        node->index = index;
        node->w = MON_NODE_W;
        node->x = kind == 0 ? 8.0f : 196.0f;
        node->y = 24.0f + index * (kind == 0 ? 150.0f : 168.0f);
        if (mon_read_layout(kind, p->name, &node->x, &node->y)) {
                node->x = node->x < 0 ? 0 : node->x;
                node->y = node->y < 0 ? 0 : node->y;
        }

        if (kind == 1) {
                mon_init_ports_for_r(node, p);
                node->h = 58 + node->in_count * MON_R_ROW_H;
        } else {
                node->h = 126;
        }

        node->node = ui_create_widget(NULL);
        st(node->node, "position", "absolute");
        mon_set_px(node->node, "left", node->x);
        mon_set_px(node->node, "top", node->y);
        mon_set_px(node->node, "width", (float)node->w);
        mon_set_px(node->node, "height", (float)node->h);
        st(node->node, "box-sizing", "border-box");
        set_paint(node->node, "fill-surface");
        set_paint(node->node, "edge-panel");
        st(node->node, "border-radius", "12px");
        set_paint(node->node, "shadow-panel");

        header = ui_create_widget(NULL);
        st(header, "position", "absolute");
        st(header, "left", "0px");
        st(header, "top", "0px");
        st(header, "height", "48px");
        st(header, "width", "100%");
        st(header, "box-sizing", "border-box");
        st(header, "display", "flex");
        st(header, "flex-direction", "row");
        st(header, "align-items", "center");
        st(header, "padding-left", "8px");
        st(header, "padding-right", "32px");
        set_paint(header, "fill-surface");
        set_paint(header, "bottom-divider");
        ui_widget_append(node->node, header);

        badge = ui_create_widget(NULL);
        st(badge, "width", "24px");
        st(badge, "height", "22px");
        st(badge, "flex-shrink", "0");
        st(badge, "display", "flex");
        st(badge, "align-items", "center");
        st(badge, "justify-content", "center");
        st(badge, "border-radius", "7px");
        set_paint(badge, kind == 0 ? "fill-accent" : "fill-wire-hot");
        st(badge, "pointer-events", "none");
        {
                ui_widget_t *bl = make_text(kind == 0 ? "M" : "R", "13px",
                                            "fg-white", 1);
                st(bl, "pointer-events", "none");
                ui_widget_append(badge, bl);
        }
        ui_widget_append(header, badge);

        title_col = ui_create_widget(NULL);
        st(title_col, "display", "flex");
        st(title_col, "flex-direction", "column");
        st(title_col, "justify-content", "center");
        st(title_col, "flex-grow", "1");
        st(title_col, "min-width", "0");
        st(title_col, "margin-left", "6px");
        st(title_col, "pointer-events", "none");
        display = make_text(p->display_name, "13px", "fg-title", 1);
        st(display, "pointer-events", "none");
        st(display, "white-space", "nowrap");
        ui_widget_append(title_col, display);
        name = make_text(p->name, "10px", "fg-subtle", 0);
        st(name, "pointer-events", "none");
        st(name, "white-space", "nowrap");
        ui_widget_append(title_col, name);
        ui_widget_append(header, title_col);

        status = make_text(p->enabled ? "●" : "○", "11px",
                           kind == 0 ? "fg-accent" : "fg-warning", 0);
        st(status, "flex-shrink", "0");
        st(status, "pointer-events", "none");
        ui_widget_append(header, status);

        {
                ui_widget_t *play = ui_create_widget(NULL);
                ui_widget_t *pl = make_text(">", "13px", "fg-accent", 1);

                st(play, "position", "absolute");
                st(play, "right", "8px");
                st(play, "top", "13px");
                st(play, "width", "22px");
                st(play, "height", "22px");
                st(play, "display", "flex");
                st(play, "align-items", "center");
                st(play, "justify-content", "center");
                st(play, "border-radius", "11px");
                set_paint(play, "fill-secondary");
                set_paint(play, "edge-accent");
                st(pl, "pointer-events", "none");
                ui_widget_append(play, pl);
                ui_widget_on(play, "click", on_mon_node_play, node_data);
                ui_widget_on(play, "mouseover", on_mon_play_over, NULL);
                ui_widget_on(play, "mouseout", on_mon_play_out, NULL);
                ui_widget_append(node->node, play);
        }

        node->header = header;
        node->title = display;
        node->name_label = name;
        node->status_label = status;

        ui_widget_on(header, "mousedown", on_mon_node_down, node_data);
        ui_widget_on(header, "mousemove", on_mon_graph_move, NULL);
        ui_widget_on(header, "mouseup", on_mon_graph_up, NULL);
        ui_widget_on(header, "click", on_mon_node_click, node_data);
        ui_widget_on(node->node, "mousemove", on_mon_graph_move, NULL);
        ui_widget_on(node->node, "mouseup", on_mon_graph_up, NULL);
        ui_widget_on(node->node, "click", on_mon_node_click, node_data);

        if (kind == 0) {
                char modes[220] = "";
                int i;
                for (i = 0; i < p->output_count; i++) {
                        if (i) strncat(modes, " / ",
                                       sizeof(modes) - strlen(modes) - 1);
                        strncat(modes, moncfg_mode_label(p->outputs[i].id),
                                sizeof(modes) - strlen(modes) - 1);
                }
                snprintf(buf, sizeof(buf), "输出：%s",
                         modes[0] ? modes : "（未知）");
                node->body_label = make_text(buf, "9px", "fg-subtle", 0);
                st(node->body_label, "position", "absolute");
                st(node->body_label, "left", "10px");
                st(node->body_label, "top", "52px");
                st(node->body_label, "width", "156px");
                st(node->body_label, "white-space", "normal");
                st(node->body_label, "pointer-events", "none");
                ui_widget_append(node->node, node->body_label);

                {
                        ui_widget_t *row = ui_create_widget(NULL);
                        ui_widget_t *lbl = make_text("模式输出", "11px",
                                                     "fg-accent", 1);
                        ui_widget_t *port = ui_create_widget(NULL);
                        void *pdata = (void *)(intptr_t)((node_index << 16) |
                                                         0xFFFF);

                        st(row, "position", "absolute");
                        st(row, "left", "0px");
                        mon_set_px(row, "top", MON_M_OUT_Y - 14.0f);
                        st(row, "width", "100%");
                        st(row, "height", "28px");
                        st(row, "display", "flex");
                        st(row, "flex-direction", "row");
                        st(row, "align-items", "center");
                        st(row, "justify-content", "flex-end");
                        st(row, "padding-right", "26px");
                        st(row, "box-sizing", "border-box");
                        set_paint(row, "fill-surface");
                        st(lbl, "pointer-events", "none");
                        ui_widget_append(row, lbl);

                        st(port, "position", "absolute");
                        st(port, "right", "2px");
                        st(port, "top", "6px");
                        st(port, "width", "16px");
                        st(port, "height", "16px");
                        st(port, "box-sizing", "border-box");
                        st(port, "border-radius", "8px");
                        set_paint(port, "fill-surface");
                        set_paint(port, "edge-port");
                        ui_widget_on(row, "click", on_mon_output_click,
                                     (void *)(intptr_t)node_index);
                        ui_widget_on(port, "mouseover", on_mon_port_over,
                                     (void *)(intptr_t)((node_index << 16) |
                                                        0xFFFF));
                        ui_widget_on(port, "mouseout", on_mon_port_out,
                                     (void *)(intptr_t)((node_index << 16) |
                                                        0xFFFF));
                        ui_widget_append(row, port);
                        ui_widget_append(node->node, row);
                        node->out_port = port;
                        node->out_label = lbl;
                        (void)pdata;
                }
        } else {
                int i;
                for (i = 0; i < node->in_count; i++) {
                        ui_widget_t *row = ui_create_widget(NULL);
                        ui_widget_t *port = ui_create_widget(NULL);
                        ui_widget_t *lbl;
                        const char *mode = node->in_modes[i];
                        void *data = (void *)(intptr_t)((node_index << 16) | i);

                        snprintf(buf, sizeof(buf), "%s  %s",
                                 moncfg_mode_label(mode), mode);
                        lbl = make_text(buf, "11px", "fg-muted", 0);
                        st(lbl, "pointer-events", "none");
                        st(row, "position", "absolute");
                        st(row, "left", "0px");
                        mon_set_px(row, "top",
                                   MON_R_FIRST_Y - 14.0f + i * MON_R_ROW_H);
                        st(row, "width", "100%");
                        st(row, "height", "28px");
                        st(row, "display", "flex");
                        st(row, "flex-direction", "row");
                        st(row, "align-items", "center");
                        st(row, "padding-left", "26px");
                        st(row, "box-sizing", "border-box");
                        set_paint(row, "fill-surface");
                        st(port, "position", "absolute");
                        st(port, "left", "2px");
                        st(port, "top", "6px");
                        st(port, "width", "16px");
                        st(port, "height", "16px");
                        st(port, "box-sizing", "border-box");
                        st(port, "border-radius", "8px");
                        set_paint(port, "fill-surface");
                        set_paint(port, "edge-port");
                        ui_widget_on(row, "click", on_mon_input_click, data);
                        ui_widget_on(port, "mouseover", on_mon_port_over,
                                     data);
                        ui_widget_on(port, "mouseout", on_mon_port_out, data);
                        ui_widget_append(row, port);
                        ui_widget_append(row, lbl);
                        ui_widget_append(node->node, row);
                        node->in_port[i] = port;
                        node->in_label[i] = lbl;
                }
        }

        ui_widget_append(g_mon_nodes_layer, node->node);
        mon_update_node_visual(node_index);
}

static void mon_rebuild_graph(void)
{
        int i;
        int index = 0;

        if (g_mon_graph == NULL) {
                return;
        }
        for (i = 0; i < g_mon_wire_count; i++) {
                if (g_mon_wires[i].hit) {
                        ui_widget_destroy(g_mon_wires[i].hit);
                        g_mon_wires[i].hit = NULL;
                }
        }
        g_mon_node_count = 0;
        g_mon_wire_count = 0;
        g_mon_out_selected = -1;
        g_mon_drag = -1;
        ui_widget_empty(g_mon_wire_layer);
        ui_widget_empty(g_mon_nodes_layer);

        for (i = 0; i < g_moncfg.monitor_count && index < MON_UI_MAX_NODES; i++) {
                mon_make_node(&g_mon_nodes[index], 0, i, index);
                index++;
                g_mon_node_count = index;
        }
        for (i = 0; i < g_moncfg.executor_count && index < MON_UI_MAX_NODES;
             i++) {
                mon_make_node(&g_mon_nodes[index], 1, i, index);
                index++;
                g_mon_node_count = index;
        }
        mon_rebuild_wires();
        mon_update_all_ports();
}

/* ---------- 页面 ---------- */

static int mon_reload(void)
{
        mon_uninstall_key_hook();
        monrun_stop();
        moncfg_free(&g_moncfg);
        moncfg_init(&g_moncfg, g_exe_dir);
        g_mon_sel_kind = -1;
        g_mon_sel_index = -1;
        g_mon_out_selected = -1;
        g_mon_wire_sel[0] = '\0';
        g_mon_act_edit[0] = '\0';
        g_mon_insp_scroll = 0;
        g_mon_sim_text[0] = '\0';
        if (g_mon_sim_popup) {
                st(g_mon_sim_popup, "display", "none");
        }
        if (!moncfg_load(&g_moncfg)) {
                g_mon_loaded = false;
                if (g_mon_path_label) {
                        ui_text_set_content(g_mon_path_label,
                                            "配置：未找到 PC_Monitor\\config.json");
                }
                if (g_mon_graph) {
                        ui_widget_empty(g_mon_wire_layer);
                        ui_widget_empty(g_mon_nodes_layer);
                        g_mon_node_count = 0;
                }
                mon_refresh_inspector();
                mon_set_status("读取失败：%s", g_moncfg.error);
                return 0;
        }
        g_mon_loaded = true;
        g_mon_dirty = 0;
        if (g_mon_path_label) {
                char buf[700];
                snprintf(buf, sizeof(buf), "配置：%s", g_moncfg.config_path_u8);
                ui_text_set_content(g_mon_path_label, buf);
        }
        mon_rebuild_graph();
        mon_refresh_inspector();
        mon_set_status("已读取 %d 个 M、%d 个 R、%d 条绑定。%s",
                       g_moncfg.monitor_count, g_moncfg.executor_count,
                       g_moncfg.binding_count,
                       g_mon_dirty ? "" : "");
        return 1;
}

static void on_mon_reload(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)e;
        (void)arg;
        mon_reload();
}

static void on_mon_save(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)e;
        (void)arg;
        if (!g_mon_loaded) {
                mon_set_status("配置尚未加载。");
                return;
        }
        if (moncfg_save(&g_moncfg)) {
                g_mon_dirty = 0;
                mon_set_status("已保存 config.json（PC_Monitor 2 秒内热重载）。");
        } else {
                mon_set_status("保存失败：请检查 config.json 是否可写。");
        }
}

/* ---------------- Touch telemetry ---------------- */

typedef enum {
        TOUCH_NOT_CONNECTED,
        TOUCH_WAITING,
        TOUCH_NO_REPLY,
        TOUCH_LIVE
} touch_view_t;

static void show_touch_sample(touch_view_t view, const esp_touch_sample_t *sample)
{
        static const char *messages[] = {
                "连接 ESP32 后开始采样",
                "正在读取触摸数据…",
                "设备未返回触摸数据，请检查连接或固件",
        };
        static const char *names[ESP_TOUCH_CHANNELS] = { "左触摸", "中触摸", "右触摸" };
        char text[128];

        if (view == TOUCH_LIVE && sample->per_channel) {
                snprintf(text, sizeof(text), "按下/松开 · 左 %d/%d%% · 中 %d/%d%% · 右 %d/%d%%",
                         sample->channels[0].press_pct, sample->channels[0].release_pct,
                         sample->channels[1].press_pct, sample->channels[1].release_pct,
                         sample->channels[2].press_pct, sample->channels[2].release_pct);
        } else if (view == TOUCH_LIVE) {
                snprintf(text, sizeof(text), "实时 · 按下 ≥%d%% · 松开 <%d%%",
                         sample->press_pct, sample->release_pct);
        } else {
                snprintf(text, sizeof(text), "%s", messages[view]);
        }
        ui_text_set_content(g_mon_touch_status, text);
        set_paint(g_mon_touch_status, view == TOUCH_LIVE ? "fg-accent" :
                  view == TOUCH_NO_REPLY ? "fg-warning" : "fg-muted");

        for (int i = 0; i < ESP_TOUCH_CHANNELS; ++i) {
                touch_card_t *card = &g_mon_touch_cards[i];
                const esp_touch_channel_t *channel = &sample->channels[i];
                bool calibrated = view == TOUCH_LIVE && channel->baseline != 0;
                bool pressed = calibrated && channel->pressed;
                double delta = calibrated ?
                    ((double)channel->filtered - channel->baseline) *
                         sample->direction * 100.0 / channel->baseline : 0;
                double bar = 0;

                if (view == TOUCH_LIVE) {
                        snprintf(text, sizeof(text), "%s · GPIO%d", names[i], channel->gpio);
                } else {
                        snprintf(text, sizeof(text), "%s", names[i]);
                }
                ui_text_set_content(card->name, text);
                ui_text_set_content(card->state, calibrated ? (pressed ? "按下" : "松开") :
                                    view == TOUCH_LIVE ? "待校准" : "—");
                set_paint(card->state, pressed ? "fg-success" : "fg-muted");
                set_paint(card->badge, pressed ? "fill-good" : "fill-raised");
                if (calibrated) {
                        snprintf(text, sizeof(text), "变化 %+.1f%%", delta);
                        bar = delta * 50.0 / channel->press_pct;
                        if (bar < 0) bar = 0;
                        if (bar > 100) bar = 100;
                } else {
                        snprintf(text, sizeof(text), "变化 —");
                }
                ui_text_set_content(card->delta, text);
                set_paint(card->delta, pressed ? "fg-success" : "fg-accent");
                snprintf(text, sizeof(text), "%.1f%%", bar);
                st(card->level, "width", text);

                if (calibrated) {
                        snprintf(text, sizeof(text), "原始 %u · 滤波 %u · 基线 %u",
                                 (unsigned)channel->raw, (unsigned)channel->filtered,
                                 (unsigned)channel->baseline);
                } else {
                        snprintf(text, sizeof(text), "原始 — · 滤波 — · 基线 —");
                }
                ui_text_set_content(card->counts, text);
        }
}

static void mon_touch_frame(void)
{
        static uint64_t last_poll;
        static uint64_t last_request;
        static uint64_t last_sample;
        static touch_view_t last_view = TOUCH_NOT_CONNECTED;
        uint64_t now = GetTickCount64();

        if (!g_mon_touch_open || g_active_page != PAGE_MON) {
                g_mon_touch_probe = 0;
                return;
        }
        if (now - last_poll < 250) {
                return;
        }
        last_poll = now;

        touch_view_t view = TOUCH_NOT_CONNECTED;
        const esp_touch_sample_t *sample = esp_link_touch_latest();
        if (esp_link_is_open()) {
                /* Plugin simulation has its own serial consumer. Both paths
                 * receive touch snapshots through the same connection cache. */
                if (!monrun_active()) {
                        char line[256];
                        for (int i = 0; i < 24; ++i) {
                                if (!esp_link_read_line(line, sizeof(line), 0)) {
                                        break;
                                }
                        }
                }
                if (!g_mon_touch_probe) {
                        g_mon_touch_probe = now;
                        last_request = 0;
                }
                if (sample->received_ms && GetTickCount64() - sample->received_ms < 1500) {
                        view = TOUCH_LIVE;
                } else {
                        view = now - g_mon_touch_probe < 1500 ? TOUCH_WAITING : TOUCH_NO_REPLY;
                }
                /* An old device can print a help screen for an unknown query. */
                uint64_t interval = view == TOUCH_NO_REPLY ? 2500 : 250;
                if (now - last_request >= interval) {
                        bool extended = sample->per_channel ||
                            (!sample->received_ms && now - g_mon_touch_probe < 750);
                        esp_link_send_line(extended ? "cn:touch,channels" : "cn:touch");
                        last_request = now;
                }
        } else {
                g_mon_touch_probe = 0;
        }
        if (view != last_view ||
            (view == TOUCH_LIVE && sample->received_ms != last_sample)) {
                show_touch_sample(view, sample);
                last_view = view;
                last_sample = sample->received_ms;
        }
}

static void on_mon_touch_toggle(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)e;
        (void)arg;
        g_mon_touch_open = !g_mon_touch_open;
        ui_text_set_content(g_mon_touch_toggle_label,
                            g_mon_touch_open ? "收起触摸" : "触摸监控");
        st(g_mon_touch_panel, "display", g_mon_touch_open ? "flex" : "none");
}

static void build_touch_monitor(ui_widget_t *page)
{
        ui_widget_t *header = theme_box("pp-row");
        ui_widget_t *cards = theme_box("pp-row");

        g_mon_touch_panel = theme_box("pp-panel");
        ui_widget_add_class(g_mon_touch_panel, "pp-column");
        ui_widget_add_class(g_mon_touch_panel, "pp-touch-panel");
        ui_widget_add_class(header, "pp-touch-header");
        ui_widget_add_class(cards, "pp-touch-cards");
        ui_widget_append(header, make_text("触摸电容监控", "15px", "fg-title", 1));
        g_mon_touch_status = make_text("", "12px", "fg-muted", 0);
        ui_widget_append(header, g_mon_touch_status);
        ui_widget_append(g_mon_touch_panel, header);

        for (int i = 0; i < ESP_TOUCH_CHANNELS; ++i) {
                touch_card_t *card = &g_mon_touch_cards[i];
                ui_widget_t *item = theme_box("pp-column");
                ui_widget_t *title = theme_box("pp-row");
                ui_widget_t *track = theme_box("pp-touch-track");
                ui_widget_t *mark = theme_box("pp-touch-mark");

                ui_widget_add_class(item, "pp-touch-card");
                if (i) {
                        st(item, "margin-left", "8px");
                }
                set_paint(item, "fill-workspace");
                set_paint(item, "edge-panel");
                ui_widget_add_class(title, "pp-touch-header");
                card->name = make_text("", "12px", "fg-title", 1);
                ui_widget_append(title, card->name);
                card->badge = theme_box("pp-row");
                ui_widget_add_class(card->badge, "pp-touch-badge");
                card->state = make_text("", "11px", "fg-muted", 1);
                ui_widget_append(card->badge, card->state);
                ui_widget_append(title, card->badge);
                ui_widget_append(item, title);

                card->delta = make_text("", "16px", "fg-accent", 1);
                ui_widget_append(item, card->delta);
                card->level = theme_box("pp-touch-level");
                set_paint(card->level, "fill-indicator");
                set_paint(track, "fill-raised");
                set_paint(mark, "fill-quiet");
                ui_widget_append(track, card->level);
                ui_widget_append(track, mark);
                ui_widget_append(item, track);

                card->counts = make_text("", "11px", "fg-muted", 0);
                ui_widget_append(item, card->counts);
                ui_widget_append(cards, item);
        }
        ui_widget_append(g_mon_touch_panel, cards);
        st(g_mon_touch_panel, "display", "none");
        ui_widget_append(page, g_mon_touch_panel);
        show_touch_sample(TOUCH_NOT_CONNECTED, esp_link_touch_latest());
}

static void build_mon_page(ui_widget_t *page)
{
        ui_widget_t *title;
        ui_widget_t *head;
        ui_widget_t *head_left;
        ui_widget_t *head_btns;
        ui_widget_t *body;
        ui_widget_t *graph_box;
        ui_widget_t *hint;
        ui_widget_t *btn;
        ui_widget_t *bl = NULL;

        st(page, "padding", "18px 20px");
        st(page, "position", "relative");
        st(page, "display", "flex");
        st(page, "flex-direction", "column");
        st(page, "box-sizing", "border-box");
        st(page, "width", "100%");
        st(page, "height", "100%");

        head = ui_create_widget(NULL);
        st(head, "display", "flex");
        st(head, "flex-direction", "row");
        st(head, "align-items", "flex-start");
        st(head, "width", "100%");
        st(head, "flex-shrink", "0");
        ui_widget_append(page, head);

        head_left = ui_create_widget(NULL);
        st(head_left, "display", "flex");
        st(head_left, "flex-direction", "column");
        st(head_left, "flex-grow", "1");
        st(head_left, "min-width", "0");
        ui_widget_append(head, head_left);

        title = make_text("监控助手", "24px", "fg-title", 1);
        ui_widget_append(head_left, title);

        head_btns = ui_create_widget(NULL);
        st(head_btns, "display", "flex");
        st(head_btns, "flex-direction", "row");
        st(head_btns, "align-items", "center");
        st(head_btns, "flex-shrink", "0");
        st(head_btns, "margin-left", "12px");
        ui_widget_append(head, head_btns);
        btn = make_action_button("触摸监控", on_mon_touch_toggle, NULL,
                                 &g_mon_touch_toggle_label);
        st(btn, "height", "30px");
        st(btn, "padding", "0px 10px");
        st(btn, "margin-right", "6px");
        st(g_mon_touch_toggle_label, "font-size", "13px");
        ui_widget_append(head_btns, btn);
        btn = make_action_button("重新读取", on_mon_reload, NULL, &bl);
        st(btn, "height", "30px");
        st(btn, "padding", "0px 10px");
        if (bl) st(bl, "font-size", "13px");
        ui_widget_append(head_btns, btn);
        btn = make_action_button("保存配置", on_mon_save, NULL, &bl);
        st(btn, "height", "30px");
        st(btn, "padding", "0px 10px");
        st(btn, "margin-left", "6px");
        if (bl) st(bl, "font-size", "13px");
        ui_widget_append(head_btns, btn);
        btn = make_action_button("应用设置", on_mon_apply_settings, NULL, &bl);
        st(btn, "height", "30px");
        st(btn, "padding", "0px 10px");
        st(btn, "margin-left", "6px");
        if (bl) st(bl, "font-size", "13px");
        ui_widget_append(head_btns, btn);
        {
                /* 连接/断开 ESP32：开关样式 + 文字提示，整块可点击。 */
                ui_widget_t *chip = ui_create_widget(NULL);

                st(chip, "display", "flex");
                st(chip, "flex-direction", "row");
                st(chip, "align-items", "center");
                st(chip, "flex-shrink", "0");
                st(chip, "margin-left", "10px");
                st(chip, "padding", "2px 8px 2px 10px");
                st(chip, "box-sizing", "border-box");
                st(chip, "border-radius", "15px");
                set_paint(chip, "fill-raised");
                set_paint(chip, "edge-panel");
                g_mon_conn_label = make_text("连接ESP32", "12px", "fg-body", 0);
                st(g_mon_conn_label, "pointer-events", "none");
                st(g_mon_conn_label, "white-space", "nowrap");
                st(g_mon_conn_label, "margin-right", "8px");
                ui_widget_append(chip, g_mon_conn_label);
                g_mon_conn_toggle = make_toggle(esp_link_is_open(), NULL, NULL);
                if (g_mon_conn_toggle) {
                        ui_widget_append(chip, g_mon_conn_toggle->track);
                }
                ui_widget_on(chip, "click", on_mon_connect_click, NULL);
                ui_widget_append(head_btns, chip);
                toggle_apply_visual(g_mon_conn_toggle, esp_link_is_open());
        }

        build_touch_monitor(page);

        body = ui_create_widget(NULL);
        st(body, "display", "flex");
        st(body, "flex-direction", "row");
        st(body, "width", "100%");
        st(body, "flex-grow", "1");
        st(body, "flex-basis", "0");
        st(body, "min-height", "0");
        st(body, "margin-top", "10px");
        ui_widget_append(page, body);

        graph_box = ui_create_widget(NULL);
        st(graph_box, "position", "relative");
        st(graph_box, "flex-grow", "1");
        st(graph_box, "flex-basis", "0");
        st(graph_box, "min-width", "0");
        st(graph_box, "height", "100%");
        st(graph_box, "box-sizing", "border-box");
        set_paint(graph_box, "edge-panel");
        st(graph_box, "border-radius", "12px");
        set_paint(graph_box, "fill-workspace");
        st(graph_box, "overflow", "hidden");
        ui_widget_append(body, graph_box);

        g_mon_graph = ui_create_widget(NULL);
        st(g_mon_graph, "position", "relative");
        st(g_mon_graph, "width", "100%");
        st(g_mon_graph, "height", "100%");
        ui_widget_append(graph_box, g_mon_graph);

        g_mon_wire_layer = ui_create_widget(NULL);
        st(g_mon_wire_layer, "position", "absolute");
        st(g_mon_wire_layer, "left", "0px");
        st(g_mon_wire_layer, "top", "0px");
        st(g_mon_wire_layer, "width", "100%");
        st(g_mon_wire_layer, "height", "100%");
        st(g_mon_wire_layer, "pointer-events", "none");
        ui_widget_append(g_mon_graph, g_mon_wire_layer);

        g_mon_nodes_layer = ui_create_widget(NULL);
        st(g_mon_nodes_layer, "position", "absolute");
        st(g_mon_nodes_layer, "left", "0px");
        st(g_mon_nodes_layer, "top", "0px");
        st(g_mon_nodes_layer, "width", "100%");
        st(g_mon_nodes_layer, "height", "100%");
        ui_widget_append(g_mon_graph, g_mon_nodes_layer);

        ui_widget_on(g_mon_graph, "mousemove", on_mon_graph_move, NULL);
        ui_widget_on(g_mon_graph, "mouseup", on_mon_graph_up, NULL);
        ui_widget_on(g_mon_nodes_layer, "mousemove", on_mon_graph_move, NULL);
        ui_widget_on(g_mon_nodes_layer, "mouseup", on_mon_graph_up, NULL);

        hint = make_text("拖动节点标题移动；点 M 输出口再点 R 输入口连接；点击连线可配置行为激活指令。",
                         "10px", "fg-subtle", 0);
        st(hint, "position", "absolute");
        st(hint, "left", "12px");
        st(hint, "bottom", "8px");
        st(hint, "width", "92%");
        st(hint, "white-space", "nowrap");
        st(hint, "pointer-events", "none");
        ui_widget_append(g_mon_graph, hint);

        g_mon_inspector_view = ui_create_widget(NULL);
        st(g_mon_inspector_view, "position", "relative");
        st(g_mon_inspector_view, "width", "238px");
        st(g_mon_inspector_view, "flex-shrink", "0");
        st(g_mon_inspector_view, "height", "100%");
        st(g_mon_inspector_view, "box-sizing", "border-box");
        st(g_mon_inspector_view, "margin-left", "12px");
        set_paint(g_mon_inspector_view, "edge-panel");
        st(g_mon_inspector_view, "border-radius", "12px");
        set_paint(g_mon_inspector_view, "fill-surface");
        st(g_mon_inspector_view, "overflow", "hidden");
        ui_widget_append(body, g_mon_inspector_view);
        ui_widget_on(g_mon_inspector_view, "mousewheel",
                     on_mon_inspector_wheel, NULL);

        g_mon_inspector = ui_create_widget(NULL);
        st(g_mon_inspector, "position", "relative");
        st(g_mon_inspector, "display", "flex");
        st(g_mon_inspector, "flex-direction", "column");
        st(g_mon_inspector, "width", "100%");
        st(g_mon_inspector, "flex-shrink", "0");
        st(g_mon_inspector, "box-sizing", "border-box");
        st(g_mon_inspector, "padding", "10px 12px");
        st(g_mon_inspector, "padding-bottom", "28px");
        st(g_mon_inspector, "top", "0px");
        ui_widget_on(g_mon_inspector, "mousewheel", on_mon_inspector_wheel,
                     NULL);
        ui_widget_append(g_mon_inspector_view, g_mon_inspector);

        g_mon_status = make_text("就绪：点击「重新读取」载入 PC_Monitor\\config.json。",
                                 "11px", "fg-body", 0);
        st(g_mon_status, "width", "100%");
        st(g_mon_status, "flex-shrink", "0");
        st(g_mon_status, "margin-top", "6px");
        st(g_mon_status, "white-space", "nowrap");
        ui_widget_append(page, g_mon_status);

        /* 仿真日志浮窗（页面直属，最后创建以覆盖其它内容）。 */
        g_mon_sim_popup = ui_create_widget(NULL);
        st(g_mon_sim_popup, "position", "absolute");
        st(g_mon_sim_popup, "left", "36px");
        st(g_mon_sim_popup, "top", "72px");
        st(g_mon_sim_popup, "width", "590px");
        st(g_mon_sim_popup, "height", "430px");
        st(g_mon_sim_popup, "display", "none");
        st(g_mon_sim_popup, "flex-direction", "column");
        st(g_mon_sim_popup, "box-sizing", "border-box");
        set_paint(g_mon_sim_popup, "fill-surface");
        set_paint(g_mon_sim_popup, "edge-selected");
        st(g_mon_sim_popup, "border-radius", "12px");
        set_paint(g_mon_sim_popup, "shadow-popup");
        ui_widget_append(page, g_mon_sim_popup);

        {
                ui_widget_t *bar = ui_create_widget(NULL);
                ui_widget_t *bl = NULL;
                ui_widget_t *box;
                ui_widget_t *close_btn;

                st(bar, "height", "40px");
                st(bar, "width", "100%");
                st(bar, "flex-shrink", "0");
                st(bar, "display", "flex");
                st(bar, "flex-direction", "row");
                st(bar, "align-items", "center");
                st(bar, "justify-content", "space-between");
                st(bar, "padding", "0px 12px");
                st(bar, "box-sizing", "border-box");
                set_paint(bar, "bottom-divider");
                ui_widget_append(g_mon_sim_popup, bar);
                ui_widget_append(bar,
                                 make_text("插件运行日志", "16px", "fg-title", 1));
                close_btn = make_action_button("关闭", on_mon_sim_close,
                                               NULL, &bl);
                st(close_btn, "height", "28px");
                st(close_btn, "padding", "0px 12px");
                if (bl) st(bl, "font-size", "12px");
                ui_widget_append(bar, close_btn);

                box = ui_create_widget(NULL);
                st(box, "flex-grow", "1");
                st(box, "flex-basis", "0");
                st(box, "min-height", "0");
                st(box, "margin", "10px");
                st(box, "padding", "8px");
                st(box, "box-sizing", "border-box");
                set_paint(box, "edge-panel");
                st(box, "border-radius", "6px");
                set_paint(box, "fill-raised");
                st(box, "overflow", "hidden");
                ui_widget_append(g_mon_sim_popup, box);
                g_mon_sim_text_widget =
                    make_text("尚未运行仿真。", "10px", "fg-body", 0);
                make_wrap(g_mon_sim_text_widget);
                st(g_mon_sim_text_widget, "width", "100%");
                ui_widget_append(box, g_mon_sim_text_widget);
        }

        mon_refresh_inspector();
}

/* ---------------- 无边框窗口按钮 ---------------- */

typedef struct hover_btn {
        ui_widget_t *btn;
        const char *base;
        const char *hover;
} hover_btn_t;

static hover_btn_t g_win_min_hover;
static hover_btn_t g_win_max_hover;
static hover_btn_t g_win_close_hover;

static void on_titlebar_drag(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)e;
        (void)arg;
        app_window_begin_drag();
}

static void on_win_min_click(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)e;
        (void)arg;
        app_window_minimize();
}

static void on_win_max_click(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)e;
        (void)arg;
        app_window_toggle_maximize();
}

static void on_win_close_click(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)e;
        (void)arg;
        app_window_close();
}

static void on_hover_in(ui_widget_t *w, ui_event_t *e, void *arg)
{
        hover_btn_t *b = (hover_btn_t *)e->data;

        (void)w;
        (void)arg;
        set_paint(b->btn, b->hover);
}

static void on_hover_out(ui_widget_t *w, ui_event_t *e, void *arg)
{
        hover_btn_t *b = (hover_btn_t *)e->data;

        (void)w;
        (void)arg;
        set_paint(b->btn, b->base);
}

static ui_widget_t *make_window_button(app_icon_t kind, const char *base,
                                       const char *hover, hover_btn_t *hb,
                                       ui_widget_t **icon_out)
{
        ui_widget_t *btn = theme_box("pp-row");
        ui_widget_t *icon = make_icon(kind, 15, "fg-title");

        st(btn, "width", "43px");
        st(btn, "height", "100%");
        st(btn, "display", "flex");
        st(btn, "align-items", "center");
        st(btn, "justify-content", "center");
        set_paint(btn, base);
        st(btn, "flex-shrink", "0");
        ui_widget_append(btn, icon);

        hb->btn = btn;
        hb->base = base;
        hb->hover = hover;
        ui_widget_on(btn, "mouseover", on_hover_in, hb);
        ui_widget_on(btn, "mouseout", on_hover_out, hb);
        if (icon_out) {
                *icon_out = icon;
        }
        return btn;
}

void app_ui_init(void)
{
        ui_widget_t *frame;
        ui_widget_t *topbar;
        ui_widget_t *title_drag;
        ui_widget_t *mark;
        ui_widget_t *winbtns;
        ui_widget_t *conn_chip;
        ui_widget_t *max_btn;
        ui_widget_t *min_btn;
        ui_widget_t *close_btn;
        ui_widget_t *body;
        ui_widget_t *sidebar;
        ui_widget_t *content;
        ui_widget_t *anim_page;
        ui_widget_t *tabs;
        ui_widget_t *tabs_wrap;
        char err[512];
        int i;

        get_exe_dir(g_exe_dir, MAX_PATH);
        path_join(g_sdcard, MAX_PATH, g_exe_dir, L"sdcard");
        path_join(g_preview_dir, MAX_PATH, g_exe_dir, L"preview");
        animtools_init(g_exe_dir, err, sizeof(err));

        init_theme();
        ui_widget_set_title(ui_root(), L"PlugPet 上位机");
        {
                wchar_t buf[32];
                int win_w;
                int win_h;

                GetPrivateProfileStringW(L"window", L"width", L"1140", buf,
                                         32, g_settings_path);
                win_w = _wtoi(buf);
                GetPrivateProfileStringW(L"window", L"height", L"760", buf,
                                         32, g_settings_path);
                win_h = _wtoi(buf);
                if (win_w < 920) win_w = 920;
                if (win_w > 3000) win_w = 3000;
                if (win_h < 640) win_h = 640;
                if (win_h > 2000) win_h = 2000;
                ui_widget_resize(ui_root(), win_w, win_h);
        }

        frame = ui_create_widget(NULL);
        st(frame, "width", "100%");
        st(frame, "height", "100%");
        st(frame, "box-sizing", "border-box");
        st(frame, "display", "flex");
        st(frame, "flex-direction", "column");
        set_paint(frame, "fill-workspace");
        set_paint(frame, "edge-panel");
        st(frame, "position", "relative");
        ui_root_append(frame);
        g_frame = frame;
        set_theme_root(frame);

        topbar = theme_box("pp-row");
        st(topbar, "height", "52px");
        st(topbar, "width", "100%");
        st(topbar, "flex-shrink", "0");
        set_paint(topbar, "bottom-divider");
        set_paint(topbar, "fill-chrome");
        ui_widget_append(frame, topbar);

        title_drag = theme_box("pp-row");
        ui_widget_add_class(title_drag, "pp-fill");
        st(title_drag, "height", "100%");
        st(title_drag, "padding-left", "16px");
        ui_widget_on(title_drag, "mousedown", on_titlebar_drag, NULL);
        ui_widget_append(topbar, title_drag);

        mark = theme_box("pp-row");
        st(mark, "width", "28px");
        st(mark, "height", "28px");
        st(mark, "margin-right", "10px");
        set_paint(mark, "fill-accent");
        st(mark, "border-radius", "8px");
        st(mark, "justify-content", "center");
        st(mark, "pointer-events", "none");
        ui_widget_append(mark, make_icon(ICON_PET, 23, "fg-white"));
        ui_widget_append(title_drag, mark);
        {
                ui_widget_t *brand = make_text("PlugPet", "18px", "fg-title", 1);

                st(brand, "pointer-events", "none");
                ui_widget_append(title_drag, brand);
        }

        ui_widget_append(topbar, make_theme_button());
        conn_chip = theme_box("pp-row");
        st(conn_chip, "height", "28px");
        st(conn_chip, "margin-right", "14px");
        st(conn_chip, "padding", "0px 10px");
        st(conn_chip, "flex-shrink", "0");
        set_paint(conn_chip, "fill-raised");
        st(conn_chip, "border-radius", "8px");
        ui_widget_on(conn_chip, "click", on_nav_click, (void *)(intptr_t)PAGE_MON);
        g_connection_dot = theme_box("pp-status-dot");
        st(g_connection_dot, "pointer-events", "none");
        ui_widget_append(conn_chip, g_connection_dot);
        g_connection_label = make_text("", "13px", "fg-muted", 1);
        st(g_connection_label, "pointer-events", "none");
        st(g_connection_label, "white-space", "nowrap");
        ui_widget_append(conn_chip, g_connection_label);
        ui_widget_append(topbar, conn_chip);

        winbtns = theme_box("pp-row");
        st(winbtns, "height", "100%");
        st(winbtns, "flex-shrink", "0");
        ui_widget_append(topbar, winbtns);
        min_btn = make_window_button(ICON_MINIMIZE, "fill-chrome", "fill-hover", &g_win_min_hover, NULL);
        ui_widget_on(min_btn, "click", on_win_min_click, NULL);
        ui_widget_append(winbtns, min_btn);
        max_btn = make_window_button(ICON_MAXIMIZE, "fill-chrome", "fill-hover", &g_win_max_hover,
                                     &g_win_max_icon);
        ui_widget_on(max_btn, "click", on_win_max_click, NULL);
        ui_widget_append(winbtns, max_btn);
        close_btn = make_window_button(ICON_CLOSE, "fill-chrome", "fill-danger-hover", &g_win_close_hover, NULL);
        ui_widget_on(close_btn, "click", on_win_close_click, NULL);
        ui_widget_append(winbtns, close_btn);

        body = ui_create_widget(NULL);
        st(body, "flex-grow", "1");
        st(body, "flex-basis", "0");
        st(body, "min-height", "0");
        st(body, "display", "flex");
        st(body, "flex-direction", "row");
        ui_widget_append(frame, body);

        sidebar = theme_box("pp-column");
        st(sidebar, "width", "196px");
        st(sidebar, "padding", "20px 12px 16px 12px");
        st(sidebar, "flex-shrink", "0");
        set_paint(sidebar, "fill-sidebar");
        st(sidebar, "justify-content", "space-between");
        ui_widget_append(body, sidebar);

        {
                ui_widget_t *navbox = theme_box("pp-column");

                st(navbox, "width", "100%");
                for (i = 0; i < NAV_COUNT; i++) {
                        ui_widget_append(navbox, make_nav_button(i, NAV_TEXT[i]));
                }
                ui_widget_append(sidebar, navbox);
        }
        ui_widget_append(sidebar, make_sidebar_editor_button());

        content = ui_create_widget(NULL);
        st(content, "flex-grow", "1");
        st(content, "flex-basis", "0");
        st(content, "min-width", "0");
        st(content, "min-height", "0");
        st(content, "box-sizing", "border-box");
        st(content, "display", "flex");
        st(content, "flex-direction", "column");
        set_paint(content, "fill-workspace");
        ui_widget_append(body, content);

        for (i = 0; i < NAV_COUNT; i++) {
                g_pages[i] = ui_create_widget(NULL);
                st(g_pages[i], "width", "100%");
                st(g_pages[i], "height", "100%");
                st(g_pages[i], "box-sizing", "border-box");
                st(g_pages[i], "display", "none");
                ui_widget_append(content, g_pages[i]);
        }

        build_load_page(g_pages[PAGE_LOAD]);
        build_ui_page(g_pages[PAGE_UI]);
        build_event_page(g_pages[PAGE_RES]);
        build_mon_page(g_pages[PAGE_MON]);
        build_check_page(g_pages[PAGE_TEST]);
        update_connection_indicator();

        anim_page = g_pages[PAGE_ANIM];
        st(anim_page, "padding", "20px 32px");
        st(anim_page, "display", "flex");
        st(anim_page, "flex-direction", "column");
        st(anim_page, "box-sizing", "border-box");

        /* 顶部单选胶囊：外轨道浅蓝灰，选中项白色胶囊。 */
        tabs_wrap = ui_create_widget(NULL);
        st(tabs_wrap, "display", "flex");
        st(tabs_wrap, "flex-direction", "row");
        st(tabs_wrap, "align-items", "center");
        st(tabs_wrap, "width", "100%");
        st(tabs_wrap, "flex-shrink", "0");
        st(tabs_wrap, "margin-bottom", "14px");

        tabs = ui_create_widget(NULL);
        st(tabs, "display", "flex");
        st(tabs, "flex-direction", "row");
        st(tabs, "align-items", "stretch");
        st(tabs, "width", "300px");
        st(tabs, "padding", "4px");
        st(tabs, "box-sizing", "border-box");
        st(tabs, "border-radius", "10px");
        set_paint(tabs, "fill-raised");
        st(tabs, "box-shadow", "0 0 0 1px rgba(0,0,0,0.04)");
        ui_widget_append(tabs, make_tab_button(0, "动画预览"));
        ui_widget_append(tabs, make_tab_button(1, "动画制作"));
        {
                ui_widget_t *heading = make_text("动画助手", "24px", "fg-title", 1);

                ui_widget_add_class(heading, "pp-fill");
                ui_widget_append(tabs_wrap, heading);
        }
        ui_widget_append(tabs_wrap, tabs);
        ui_widget_append(anim_page, tabs_wrap);

        g_anim_preview_page = ui_create_widget(NULL);
        st(g_anim_preview_page, "display", "flex");
        st(g_anim_preview_page, "flex-direction", "row");
        st(g_anim_preview_page, "flex-grow", "1");
        st(g_anim_preview_page, "flex-basis", "0");
        st(g_anim_preview_page, "min-height", "0");
        st(g_anim_preview_page, "width", "100%");
        st(g_anim_preview_page, "height", "auto");
        ui_widget_append(anim_page, g_anim_preview_page);
        build_anim_preview(g_anim_preview_page);

        g_anim_make_page = ui_create_widget(NULL);
        st(g_anim_make_page, "display", "none");
        st(g_anim_make_page, "flex-direction", "row");
        st(g_anim_make_page, "flex-grow", "1");
        st(g_anim_make_page, "flex-basis", "0");
        st(g_anim_make_page, "min-height", "0");
        st(g_anim_make_page, "width", "100%");
        st(g_anim_make_page, "height", "auto");
        ui_widget_append(anim_page, g_anim_make_page);
        build_anim_make(g_anim_make_page);

        build_editor_window();
        show_anim_tab(0);
        show_page(PAGE_LOAD);
        g_frame_req = lcui_request_frame(on_frame, NULL);
}

void app_editor_init(void)
{
        char err[512];
        ui_widget_t *frame;

        g_editor_standalone = true;
        get_exe_dir(g_exe_dir, MAX_PATH);
        path_join(g_sdcard, MAX_PATH, g_exe_dir, L"sdcard");
        path_join(g_preview_dir, MAX_PATH, g_exe_dir, L"preview");
        animtools_init(g_exe_dir, err, sizeof(err));
        espcfg_load(g_sdcard, err, sizeof(err));

        init_theme();
        ui_widget_set_title(ui_root(), L"指令编辑器");
        ui_widget_resize(ui_root(), 1100, 800);

        frame = ui_create_widget(NULL);
        st(frame, "width", "100%");
        st(frame, "height", "100%");
        st(frame, "box-sizing", "border-box");
        st(frame, "display", "flex");
        st(frame, "flex-direction", "column");
        set_paint(frame, "fill-surface");
        set_paint(frame, "edge-window");
        st(frame, "position", "relative");
        ui_root_append(frame);
        g_frame = frame;
        set_theme_root(frame);
        g_ed_win = frame;
        g_ed_window = NULL;
        g_ed_open = true;
        g_ed_step = ED_STEP_KIND;
        g_ed_cmd[0] = '\0';
        g_event_sel = 0;
        ed_defaults();
        ed_build_chrome();
        ed_build_content();
        if (g_ed_status) {
                ui_text_set_content(g_ed_status, "选择指令类型。");
        }
        g_frame_req = lcui_request_frame(on_frame, NULL);
        {
                HWND hwnd = app_window_hwnd();

                if (hwnd) {
                        ShowWindow(hwnd, SW_SHOW);
                        SetForegroundWindow(hwnd);
                        SetWindowPos(hwnd, HWND_TOP, 0, 0, 0, 0,
                                     SWP_NOMOVE | SWP_NOSIZE);
                }
        }
}

void app_ui_destroy(void)
{
        if (g_frame_req >= 0) {
                lcui_cancel_frame(g_frame_req);
                g_frame_req = -1;
        }
        mon_save_window_size();
        mon_uninstall_key_hook();
        monrun_stop();
        moncfg_free(&g_moncfg);
        if (g_workspace_bmp[0]) {
                DeleteFileW(g_workspace_bmp);
        }
        if (esp_link_is_open()) {
                esp_link_send_line("ul:all");
        }
        esp_link_close();
}
