/* PC_Assistant shell, workspace and editing tools. */
#include "ui.h"

#include <LCUI.h>
#include <windows.h>
#include <shellapi.h>

#include <limits.h>
#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <wctype.h>

#include "animtools.h"
#include "esp_link.h"
#include "config_io.h"
#include "espcfg.h"
#include "moncfg.h"
#include "resource_sync.h"
#include "../../PC_Patch/include/response_config.h"
#include "ui_icon.h"
#include "ui_theme.h"
#include "uipreview.h"
#include "winframe.h"

#define MAX_FRAMES ANIMTOOLS_MAX_FRAMES

enum {
        PAGE_LOAD = 0,
        PAGE_ANIM,
        PAGE_UI,
        PAGE_RES,
        PAGE_MON,
        PAGE_TEST,
        PAGE_DEVICE,
        NAV_COUNT,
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
    "工作区", "动画助手", "UI 预览", "触摸事件", "监控助手", "联调检查", "设备",
};

static const app_icon_t NAV_ICONS[NAV_COUNT] = {
    [PAGE_LOAD] = ICON_WORKSPACE,
    [PAGE_ANIM] = ICON_ANIMATION,
    [PAGE_UI] = ICON_SCREEN,
    [PAGE_RES] = ICON_TOUCH,
    [PAGE_MON] = ICON_MONITOR,
    [PAGE_TEST] = ICON_CHECK,
    [PAGE_DEVICE] = ICON_TERMINAL,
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
static ui_widget_t *g_sidebar;
static ui_widget_t *g_resource_panels[3];
static ui_widget_t *g_workspace_hero;
static ui_widget_t *g_workspace_stats[3];
static ui_widget_t *g_mon_head;
static ui_widget_t *g_mon_toolbar;
static int g_layout_width, g_layout_height;
static int g_ui_preview_pixels;
static ui_widget_t *g_theme_label;
static ui_widget_t *g_theme_icon;
static ui_widget_t *g_ed_theme_label, *g_ed_theme_icon;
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
static ui_widget_t *g_device_port_input;
static ui_widget_t *g_device_command_input;
static ui_widget_t *g_device_connection;
static ui_widget_t *g_device_connect_label;
static ui_widget_t *g_device_status;
static ui_widget_t *g_device_log;
static char g_device_lines[8192];
static bool g_device_log_dirty;
static wchar_t g_device_sync_port[64];
static int g_device_sync_anim = -1;
static check_row_t g_checks[CHECK_COUNT];
static ui_widget_t *g_check_next_label;
static bool g_load_attempted;
static ui_widget_t *g_win_max_icon;
static bool g_win_maximized;

static action_btn_t g_actions[80];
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
static ui_widget_t *g_anim_search;
static ui_widget_t *g_anim_size_value;
static ui_widget_t *g_anim_interval_input;
static ui_widget_t *g_anim_status;
static ui_widget_t *g_anim_play_btn;
static ui_widget_t *g_anim_controls;
static ui_widget_t *g_anim_empty_action;
static ui_widget_t *g_anim_play_label;
static ui_widget_t *g_anim_items[ESPCFG_MAX_ANIMS];
static ui_widget_t *g_anim_item_labels[ESPCFG_MAX_ANIMS];
static ui_widget_t *g_anim_list_empty;
typedef struct anim_thumbnail {
        wchar_t source[MAX_PATH], bitmap[MAX_PATH];
        FILETIME modified;
} anim_thumbnail_t;
static anim_thumbnail_t g_anim_thumbnails[ESPCFG_MAX_ANIMS];
static ui_widget_t *g_anim_thumb_widgets[ESPCFG_MAX_ANIMS];
static ui_widget_t *g_anim_frame_value;

static int g_sel_arr = -1;
static int g_sel_index = -1;
static wchar_t g_anim_bmps[MAX_FRAMES][MAX_PATH];
static int g_anim_bmp_count;

/* 动画制作 */
static ui_widget_t *g_make_canvas;
static ui_widget_t *g_make_name_input;
static ui_widget_t *g_make_size_value;
static ui_widget_t *g_make_interval_input;
static ui_widget_t *g_make_frames_value;
static ui_widget_t *g_make_status;
static ui_widget_t *g_make_play_btn;
static ui_widget_t *g_make_play_label;
static wchar_t g_make_bmps[MAX_FRAMES][MAX_PATH];
static int g_make_bmp_count;
static anim_build_t g_build;
static bool g_build_valid;
static anim_build_t g_make_edit;
static ui_widget_t *g_make_frame_inputs[5];
static int g_make_applied[5];
static bool g_make_dragging;
static POINT g_make_drag_start;

enum { FRAME_X, FRAME_Y, FRAME_ZOOM, FRAME_W, FRAME_H };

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
/* 点击播放时把整组预览图强制解码并持有引用，播放期间只切换图像；
 * 停止/切换动画/切换页面时释放。开发助手不做内存限制。 */
static ui_image_t *g_hold_images[MAX_FRAMES];
static int g_hold_count;
static int g_frame_req = -1;
static unsigned g_bmp_seq;

/* UI 预览 */
static ui_widget_t *g_ui_canvas;
static ui_widget_t *g_ui_name_value;
static ui_widget_t *g_ui_layer_label;
static ui_widget_t *g_meter_panel;
static ui_widget_t *g_meter_label;
static ui_widget_t *g_meter_toggle_label;
static ui_widget_t *g_meter_status;
static wchar_t g_ui_bitmap[MAX_PATH];
static uipreview_meter_t g_meter_preview;
static bool g_meter_preview_valid;
static bool g_meter_reveal_pending;
static int g_ui_canvas_side = 300;
static ui_widget_t *g_meter_inputs[3];
static ui_meter_t g_meters[ESPCFG_MAX_METERS];
static int g_meter_count;
static int g_meter_index;
static bool g_meter_open;
static ui_widget_t *g_ui_file_value;
static ui_widget_t *g_ui_status;
static ui_widget_t *g_ui_items[ESPCFG_MAX_UIS];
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
static ui_widget_t *g_event_hint;
static ui_widget_t *g_event_target;
static ui_widget_t *g_event_filters[5];
static ui_widget_t *g_event_counts[ESPCFG_EVENT_COUNT];
static int g_event_filter;
static ui_widget_t *g_event_transfer;
static void on_read_config(ui_widget_t *, ui_event_t *, void *);
static void on_event_send(ui_widget_t *, ui_event_t *, void *);
static void on_event_test(ui_widget_t *, ui_event_t *, void *);
static ui_widget_t *ed_button(const char *, ui_event_handler_t, void *, int);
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

static int g_ed_canvas_side = 220;
static ui_widget_t *g_ed_preview_panel;
static struct { ui_widget_t *row; int height; } g_ed_choice_rows[16];
static int g_ed_choice_count;
#define ED_MAX_FIELDS 24

static ui_widget_t *g_ed_win;
static ui_widget_t *g_ed_body;
static ui_widget_t *g_ed_tabs[6];
static ui_widget_t *g_ed_status;
static ui_widget_t *g_ed_output;
static ui_widget_t *g_ed_output_caption;
static bool g_ed_initialized;
static ui_widget_t *g_ed_event_panel;
static ui_widget_t *g_ed_event_label;
static unsigned char *cfg_bytes;
static ui_widget_t *g_ed_play_label;
static bool g_ed_event_picker_open;
static int g_ed_target = -1;
static bool g_ed_open;
static bool g_editor_standalone;
static bool g_ed_command_dirty;
static bool g_ed_sa_advanced, g_ed_ml_advanced;
static int g_ed_kind = ED_K_SA;
static int g_ed_position[2][2];
static char g_ed_cmd[768];
static ui_widget_t *g_ed_canvas;
static ui_widget_t *g_ed_res;
static ui_widget_t *g_ed_coord;
static bool g_ed_drag;
static float g_ed_drag_dx;
static float g_ed_drag_dy;
static ui_widget_t *g_ed_res_text;
static bool g_ed_rebuild_pending;

/* sa 参数 */
static int g_ed_sa_anim;
static int g_ed_x, g_ed_y;
static int g_ed_mirror;
static int g_ed_times;
static int g_ed_finish_mode;
static int g_ed_finish_frame;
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

typedef struct ed_field {
        ui_widget_t *input;
        const char *label;
        int *number;
        int min, max;
        char *text;
        size_t capacity;
} ed_field;

static ed_field g_ed_fields[ED_MAX_FIELDS];
static int g_ed_field_count;
static ui_widget_t *g_ed_in_x, *g_ed_in_y;
static ui_widget_t *g_ed_in_rtc;

/* 编辑器播放预览 */
static bool g_ed_playing;
static int g_ed_play_frame;
static int g_ed_seek = -1;
static ui_widget_t *g_ed_progress, *g_ed_frame_label;
static uint64_t g_ed_play_last;
static wchar_t g_ed_frames[MAX_FRAMES][MAX_PATH];
static ui_image_t *g_ed_images[MAX_FRAMES];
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
static int g_ed_cn_kind;            /* 0 esp 1 ram 2 rtc */
static char g_ed_rtc[64];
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
static char g_mon_sim_text[16 * 1024];
static bool g_mon_scene_picker;
static ui_widget_t *g_mon_sim_popup;
enum { MON_LOG_VIEW_MAX = 32768, MON_LOG_ROWS_MAX = 80 };
enum { MON_LOG_ALL, MON_LOG_SERIAL, MON_LOG_PLUGIN, MON_LOG_ISSUES };
static char g_mon_log_snapshot[MON_LOG_VIEW_MAX];
static char g_mon_log_copy[MON_LOG_VIEW_MAX];
static ui_widget_t *g_mon_log_title;
static ui_widget_t *g_mon_log_follow_label;
static ui_widget_t *g_mon_log_info;
static ui_widget_t *g_mon_log_close_label;
static ui_widget_t *g_mon_log_filters[4];
static bool g_mon_log_open;
static bool g_mon_log_runtime;
static bool g_mon_log_follow = true;
static bool g_mon_log_scroll_pending;
static int g_mon_log_filter;
static ui_widget_t *g_mon_conn_label;
static ui_widget_t *g_mon_conn_status;
static toggle_btn_t *g_mon_conn_toggle;
static ui_widget_t *g_mon_port_input;
static char g_mon_manual_port[64];
static char g_mon_interval_draft[64], g_mon_probability_draft[64];
static bool g_mon_settings_draft;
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
static void meter_preview_frame(void);
static void mon_log_refresh(bool force);
static void mon_uninstall_key_hook(void);
static void device_frame(void);
static bool device_connect(ui_widget_t *status);
static void on_device_play_anim(ui_widget_t *, ui_event_t *, void *);

/* Inspector 每次刷新都会重建按钮，使用独立的小池子，避免耗尽全局 g_actions。 */
#define MON_ACTION_MAX 40
static action_btn_t g_mon_actions[MON_ACTION_MAX];
static int g_mon_action_count;

static void mon_refresh_inspector(void);
static void mon_update_wire_geometry(void);
static float g_mon_pan_x, g_mon_pan_y;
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

typedef struct scroll_box {
        ui_widget_t *view;
        ui_widget_t *content;
        float offset;
} scroll_box_t;

static scroll_box_t g_mon_log_scroll;
static scroll_box_t g_anim_list_scroll;
static scroll_box_t g_make_settings_scroll;
static scroll_box_t g_ui_list_scroll;
static scroll_box_t g_editor_scroll;
static scroll_box_t g_device_scroll;

static void scroll_box_move(scroll_box_t *box, bool bottom)
{
        ui_widget_reflow(box->view);
        ui_widget_reflow(box->content);
        float max = box->content->border_box.height - box->view->content_box.height;
        if (max < 0) max = 0;
        if (bottom || box->offset > max) box->offset = max;
        if (box->offset < 0) box->offset = 0;
        char position[32];
        snprintf(position, sizeof(position), "%.0fpx", -box->offset);
        st(box->content, "top", position);
}

static void on_scroll_box_wheel(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)arg;
        scroll_box_t *box = e->data;
        if (!box || !e->wheel.delta_y) return;
        box->offset -= e->wheel.delta_y / 3.0f;
        scroll_box_move(box, false);
        e->cancel_bubble = true;
}

static ui_widget_t *make_scroll_box(ui_widget_t *parent, scroll_box_t *box)
{
        box->view = theme_box("pp-column");
        st(box->view, "overflow", "hidden");
        st(box->view, "flex-grow", "1");
        st(box->view, "flex-basis", "0");
        st(box->view, "min-height", "0");
        st(box->view, "width", "100%");
        box->content = theme_box("pp-column");
        st(box->content, "position", "relative");
        st(box->content, "top", "0px");
        st(box->content, "width", "100%");
        st(box->content, "flex-shrink", "0");
        box->offset = 0;
        ui_widget_append(box->view, box->content);
        ui_widget_append(parent, box->view);
        return box->content;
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
        if (g_theme_label) ui_text_set_content(g_theme_label, theme_action_text());
        if (g_theme_icon) app_icon_set(g_theme_icon, dark ? ICON_SUN : ICON_MOON);
        if (g_ed_theme_label) ui_text_set_content(g_ed_theme_label, theme_action_text());
        if (g_ed_theme_icon) app_icon_set(g_ed_theme_icon, dark ? ICON_SUN : ICON_MOON);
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

static ui_widget_t *make_theme_button(ui_widget_t **label_out, ui_widget_t **icon_out)
{
        ui_widget_t *button = theme_box("pp-row");
        ui_widget_add_class(button, "pp-theme-button");
        button->tab_index = 0;
        ui_widget_t *label = make_text(theme_action_text(), "13px", "fg-body", 1);
        st(label, "pointer-events", "none");
        st(label, "white-space", "nowrap");
        ui_widget_t *icon = make_icon(g_dark_theme ? ICON_SUN : ICON_MOON, 16,
                                 "fg-accent");
        st(icon, "margin-right", "6px");
        ui_widget_append(button, icon);
        ui_widget_append(button, label);
        ui_widget_on(button, "click", on_toggle_theme, NULL);
        ui_widget_on(button, "keyup", on_theme_key, NULL);
        *label_out = label;
        *icon_out = icon;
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

/* Scale images in the device's 240 × 240 coordinate space. */
static void set_canvas_image_240(ui_widget_t *w, const wchar_t *path,
                                 int img_w, int img_h)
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
        snprintf(css, sizeof(css), "%.3f%% %.3f%%",
                 img_w * 100.0 / 240.0, img_h * 100.0 / 240.0);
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

static bool parse_int_range(const wchar_t *text, int min, int max, int *value)
{
        wchar_t *end;
        long number = wcstol(text, &end, 10);
        if (end == text) return false;
        while (iswspace(*end)) end++;
        if (*end || number < min || number > max) return false;
        *value = (int)number;
        return true;
}

static bool read_int_range(ui_widget_t *widget, int min, int max, int *value)
{
        wchar_t text[64];
        size_t n = ui_textinput_get_text_w(widget, 0, 63, text);
        if (n == 0 || n >= 63) return false;
        text[n] = L'\0';
        return parse_int_range(text, min, max, value);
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
        return index == PAGE_LOAD || index == PAGE_TEST || index == PAGE_DEVICE ||
               g_ready;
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
static void refresh_event_list(void);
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
        if (g_ready) on_event_editor_open(w, e, arg);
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
                                int w, int h)
{
        int i;

        release_preview_images();
        g_play_img_w = w;
        g_play_img_h = h;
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

static void update_anim_frame_number(void)
{
        if (g_play_canvas == g_preview_canvas && g_anim_frame_value && g_play_count > 0) {
                char text[32];
                snprintf(text, sizeof(text), "%02d / %02d", g_play_frame + 1, g_play_count);
                ui_text_set_content(g_anim_frame_value, text);
        }
}

static void stop_playback(void)
{
        g_playing = false;
        release_preview_images();
        if (g_anim_play_label) {
                ui_text_set_content(g_anim_play_label, "本地播放");
        }
        if (g_make_play_label) {
                ui_text_set_content(g_make_play_label, "本地播放");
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
static void make_poll_drag(void);
static int bound_size(int value, int min, int max);
static void mon_clamp_graph_pan(void);

static int g_win_saved_w;
static int g_win_saved_h;

static void save_window_size(bool immediate)
{
        static int pending_width, pending_height;
        static uint64_t last_resize;
        HWND hwnd = app_window_hwnd();
        int width, height;

        if (g_editor_standalone || !hwnd || IsZoomed(hwnd) || IsIconic(hwnd)) return;
        app_window_get_client_size(&width, &height);
        if (width <= 0 || height <= 0) return;
        uint64_t now = GetTickCount64();
        if (width != pending_width || height != pending_height) {
                pending_width = width;
                pending_height = height;
                last_resize = now;
        }
        if (!immediate && now - last_resize < 300) return;
        if (width == g_win_saved_w && height == g_win_saved_h) return;
        g_win_saved_w = width;
        g_win_saved_h = height;

        wchar_t num[32];
        swprintf(num, 32, L"%d", width);
        WritePrivateProfileStringW(L"window", L"width", num, g_settings_path);
        swprintf(num, 32, L"%d", height);
        WritePrivateProfileStringW(L"window", L"height", num, g_settings_path);
}

static void responsive_layout_frame(void);
static void editor_scroll_frame(void);

static void on_frame(uint64_t timestamp, void *data)
{
        (void)data;
        sync_theme_on_activate();
        responsive_layout_frame();
        event_frame_tick(timestamp);
        ed_frame_tick(timestamp);
        editor_scroll_frame();
        mon_poll_drag();
        make_poll_drag();
        static uint64_t last_serial_check;
        if (timestamp - last_serial_check >= 1000) {
                last_serial_check = timestamp;
                static int last_shared;
                int shared = esp_link_shared();
                if (!esp_link_check() || shared != last_shared) {
                        last_shared = shared;
                        mon_update_conn_ui();
                }
        }
        mon_runtime_frame();
        mon_touch_frame();
        device_frame();
        meter_preview_frame();
        if (g_win_max_icon) {
                bool maximized = IsZoomed(app_window_hwnd()) != 0;

                if (maximized != g_win_maximized) {
                        g_win_maximized = maximized;
                        app_icon_set(g_win_max_icon, maximized ? ICON_RESTORE : ICON_MAXIMIZE);
                }
        }
        save_window_size(false);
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
        uint64_t steps = (timestamp - g_play_last) / (uint64_t)g_play_interval;
        g_play_last += steps * (uint64_t)g_play_interval;
        g_play_frame = (g_play_frame + (int)(steps % g_play_count)) % g_play_count;
        set_canvas_image_240(g_play_canvas, g_play_bmps[g_play_frame],
                             g_play_img_w, g_play_img_h);
        update_anim_frame_number();
}

static void start_playback(ui_widget_t *canvas,
                           wchar_t (*bmps)[MAX_PATH], int count, int interval,
                           int img_w, int img_h, ui_widget_t *label)
{
        if (count <= 0) {
                return;
        }
        if (interval < 5) interval = 5;
        if (interval > 60000) interval = 60000;
        g_play_canvas = canvas;
        g_play_bmps = bmps;
        g_play_count = count;
        g_play_interval = interval;
        g_play_frame = 0;
        g_play_last = 0;
        hold_preview_images(bmps, count, img_w, img_h);
        g_playing = true;
        set_canvas_image_240(canvas, bmps[0], img_w, img_h);
        update_anim_frame_number();
        if (g_anim_play_label) {
                ui_text_set_content(g_anim_play_label, "本地播放");
        }
        if (g_make_play_label) {
                ui_text_set_content(g_make_play_label, "本地播放");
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

static void apply_resource_row(ui_widget_t *row, ui_widget_t *label,
                               bool selected, bool hovered)
{
        if (!row) return;
        set_paint(row, selected ? "fill-secondary" : hovered ? "fill-hover" : "fill-clear");
        set_paint(label, selected ? "fg-accent" : "fg-body");
}

static void apply_anim_item_style(int i, int hovered)
{
        const anim_info_t *a = espcfg_anim(i);
        apply_resource_row(g_anim_items[i], g_anim_item_labels[i],
                           a && a->index == g_sel_index, hovered);
}

static void update_anim_thumbnail(int index, const anim_info_t *anim)
{
        anim_thumbnail_t *thumb = &g_anim_thumbnails[index];
        wchar_t path[MAX_PATH], bitmap[MAX_PATH];
        WIN32_FILE_ATTRIBUTE_DATA info;
        if (!espcfg_frame_path(anim, 0, path, MAX_PATH) ||
            !GetFileAttributesExW(path, GetFileExInfoStandard, &info)) {
                st(g_anim_thumb_widgets[index], "background-image", "none");
                if (thumb->bitmap[0]) DeleteFileW(thumb->bitmap);
                thumb->bitmap[0] = L'\0';
                thumb->source[0] = L'\0';
                return;
        }
        if (wcscmp(thumb->source, path) == 0 &&
            CompareFileTime(&thumb->modified, &info.ftLastWriteTime) == 0) return;
        if (thumb->bitmap[0]) DeleteFileW(thumb->bitmap);
        thumb->bitmap[0] = L'\0';
        thumb->source[0] = L'\0';
        char error[128];
        int length = swprintf(bitmap, MAX_PATH, L"%ls\\thumb%u.bmp", g_preview_dir, ++g_bmp_seq);
        if (length <= 0 || length >= MAX_PATH ||
            !animtools_esp_to_bmp(path, bitmap, error, sizeof(error))) {
                st(g_anim_thumb_widgets[index], "background-image", "none");
                return;
        }
        wcscpy(thumb->source, path);
        wcscpy(thumb->bitmap, bitmap);
        thumb->modified = info.ftLastWriteTime;
        set_bg_image(g_anim_thumb_widgets[index], bitmap);
}

static void filter_anim_list(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)e; (void)arg;
        char query[768];
        read_input_u8(w, query, sizeof(query));
        int shown = 0;
        for (int i = 0; i < espcfg_anim_count(); ++i) {
                const anim_info_t *a = espcfg_anim(i);
                char label[180];
                snprintf(label, sizeof(label), "%02d  %s", a->index, a->name);
                if (!query[0] || strstr(label, query)) {
                        st(g_anim_items[i], "display", "flex");
                        ++shown;
                } else {
                        st(g_anim_items[i], "display", "none");
                }
        }
        ui_text_set_content(g_anim_list_empty, query[0] ? "未找到匹配的动画" : "暂无动画");
        st(g_anim_list_empty, "display", shown ? "none" : "block");
        scroll_box_move(&g_anim_list_scroll, false);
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

                snprintf(buf, sizeof(buf), "%02d  %s", a->index, a->name[0] ? a->name : "未命名");
                update_anim_thumbnail(i, a);
                ui_text_set_content(g_anim_item_labels[i], buf);
                st(g_anim_items[i], "display", "flex");
                apply_anim_item_style(i, 0);
        }
        if (g_anim_list_empty) {
                st(g_anim_list_empty, "display", count == 0 ? "block" : "none");
        }
        g_sel_arr = espcfg_find_anim(g_sel_index);
        if (g_sel_index >= 0 && g_sel_arr < 0) {
                g_sel_index = -1;
                g_sel_arr = -1;
                if (g_anim_label_value) {
                        ui_textinput_set_text(g_anim_label_value, "");
                        ui_text_set_content(g_anim_size_value, "-");
                }
                if (g_preview_canvas) {
                        set_canvas_blank(g_preview_canvas);
                }
        }
        if (g_anim_controls && g_anim_empty_action) {
                st(g_anim_controls, "display", count ? "flex" : "none");
                st(g_anim_empty_action, "display", count ? "none" : "flex");
                ui_text_set_content(ui_widget_get_child(g_preview_canvas, 0),
                                    count ? "从右侧选择动画" : "工作区还没有动画");
        }
        if (g_anim_search) filter_anim_list(g_anim_search, NULL, NULL);
}

static bool add_anim_preview_frame(const anim_info_t *anim, int frame)
{
        wchar_t esp[MAX_PATH], bmp[MAX_PATH];
        char error[512];
        if (!espcfg_frame_path(anim, frame, esp, MAX_PATH) ||
            swprintf(bmp, MAX_PATH, L"%ls\\a%u_%d.bmp", g_preview_dir,
                     ++g_bmp_seq, frame) < 0) {
                ui_text_set_content(g_anim_status, "无法构造动画帧路径。");
                return false;
        }
        if (!animtools_esp_to_bmp(esp, bmp, error, sizeof(error))) {
                ui_text_set_content(g_anim_status, error);
                return false;
        }
        wcscpy(g_anim_bmps[frame], bmp);
        g_anim_bmp_count++;
        return true;
}

static void clear_anim_frames(void)
{
        stop_playback();
        for (int i = 0; i < g_anim_bmp_count; i++) {
                DeleteFileW(g_anim_bmps[i]);
        }
        g_anim_bmp_count = 0;
        if (g_anim_frame_value) ui_text_set_content(g_anim_frame_value, "");
}

static void select_anim(int arr)
{
        const anim_info_t *a = espcfg_anim(arr);
        char text[128];
        int width, height;

        if (!a) return;
        clear_anim_frames();
        g_sel_arr = arr;
        g_sel_index = a->index;
        ui_textinput_set_text(g_anim_label_value, a->name);
        anim_preview_size(a, &width, &height);
        unsigned long long bytes = 0;
        int missing = 0;
        for (int i = 0; i < a->frames && i < MAX_FRAMES; ++i) {
                wchar_t path[MAX_PATH];
                WIN32_FILE_ATTRIBUTE_DATA attr;
                if (!espcfg_frame_path(a, i, path, MAX_PATH) ||
                    !GetFileAttributesExW(path, GetFileExInfoStandard, &attr)) {
                        ++missing;
                        continue;
                }
                bytes += ((unsigned long long)attr.nFileSizeHigh << 32) + attr.nFileSizeLow;
        }
        snprintf(text, sizeof(text), "%d×%d · %d 帧 · %s%.1f KiB", width, height,
                 a->frames, a->frames > MAX_FRAMES ? "前128帧 " : "", bytes / 1024.0);
        ui_text_set_content(g_anim_size_value, text);
        set_int_input(g_anim_interval_input, a->t);
        ui_text_set_content(g_anim_status, missing ? "部分帧缺失，容量仅统计已有文件。" : "");
        if (a->frames <= 0) {
                set_canvas_blank(g_preview_canvas);
                ui_text_set_content(g_anim_status, "配置没有可播放的动画帧。");
        } else if (add_anim_preview_frame(a, 0)) {
                set_canvas_image_240(g_preview_canvas, g_anim_bmps[0], width, height);
        } else {
                set_canvas_blank(g_preview_canvas);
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

static void on_anim_item_over(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w; (void)arg;
        apply_anim_item_style((int)(intptr_t)e->data, 1);
}

static void on_anim_item_out(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w; (void)arg;
        apply_anim_item_style((int)(intptr_t)e->data, 0);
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
                ui_text_set_content(g_anim_status, "请先选择右侧动画。");
                return;
        }
        if (g_playing && g_play_canvas == g_preview_canvas) {
                stop_playback();
                return;
        }
        if (!read_int_range(g_anim_interval_input, 5, 60000, &interval)) {
                ui_text_set_content(g_anim_status, "请输入 5–60000 ms 的整数。");
                return;
        }
        a = espcfg_anim(espcfg_find_anim(g_sel_index));
        if (!a) return;
        ui_text_set_content(g_anim_status, a->frames > MAX_FRAMES ?
                            "预览前 128 帧，设备仍使用完整动画。" : "");
        for (int k = g_anim_bmp_count; k < a->frames && k < MAX_FRAMES; k++) {
                if (!add_anim_preview_frame(a, k)) return;
        }
        anim_preview_size(a, &aw, &ah);
        start_playback(g_preview_canvas, g_anim_bmps, g_anim_bmp_count,
                       interval, aw, ah, g_anim_play_label);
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
        if (!read_int_range(g_anim_interval_input, 5, 60000, &t)) {
                ui_text_set_content(g_anim_status, "请输入 5–60000 ms 的整数。");
                return;
        }
        char name[768];
        read_input_u8(g_anim_label_value, name, sizeof(name));
        const anim_info_t *selected = espcfg_anim(g_sel_arr);
        bool saved = espcfg_save_animation(g_sel_index, t,
            selected && !strcmp(selected->name, name) ? NULL : name, msg, sizeof(msg));
        if (saved) refresh_anim_list();
        ui_text_set_content(g_anim_status, msg);
        if (saved && g_play_canvas == g_preview_canvas) {
                g_play_interval = t;
        }
}

static int anim_event_references(int index)
{
        int count = 0;
        for (int i = 0; i < espcfg_event_count(); ++i) {
                const char *cmd = espcfg_event(i)->value;
                while ((cmd = strchr(cmd, '['))) {
                        ++cmd;
                        int id;
                        if ((sscanf(cmd, "sa:%d", &id) == 1 ||
                             sscanf(cmd, "pl:anim,%d", &id) == 1 ||
                             sscanf(cmd, "ul:n,anim,%d", &id) == 1) && id == index) {
                                ++count;
                                break;
                        }
                }
        }
        return count;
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
                 L"从配置移除 [anim:%d]？动画帧会保留。\n有 %d 个触摸事件直接引用此编号，请同时检查插件配置。",
                 g_sel_index, anim_event_references(g_sel_index));
        if (MessageBoxW(app_window_hwnd(), text, L"移除动画",
                        MB_YESNO | MB_ICONWARNING) != IDYES) {
                return;
        }
        if (!espcfg_delete_anim(g_sel_index, msg, sizeof(msg))) {
                ui_text_set_content(g_anim_status, msg);
                return;
        }
        clear_anim_frames();
        snprintf(msg, sizeof(msg), "已从配置移除 [anim:%d]，原始帧已保留。", g_sel_index);
        g_sel_index = -1;
        g_sel_arr = -1;
        ui_textinput_set_text(g_anim_label_value, "");
        ui_text_set_content(g_anim_size_value, "-");
        set_canvas_blank(g_preview_canvas);
        ui_text_set_content(g_anim_status, msg);
        refresh_anim_list();
}

/* ---------------- 动画制作 ---------------- */

static void make_frame_defaults(void)
{
        const int defaults[] = { 0, 0, 100,
                                 g_build.w > 0 && g_build.w < 240 ? g_build.w : 240,
                                 g_build.h > 0 && g_build.h < 240 ? g_build.h : 240 };
        memcpy(g_make_applied, defaults, sizeof(defaults));
        for (int i = 0; i < 5; ++i) set_int_input(g_make_frame_inputs[i], defaults[i]);
}

static const anim_build_t *make_current_build(void)
{
        return g_make_edit.esp_dir[0] ? &g_make_edit : &g_build;
}

static bool make_read_frame(int values[5])
{
        const int minimum[] = { -8192, -8192, 1, 1, 1 };
        const int maximum[] = { 8192, 8192, 400, 240, 240 };

        for (int i = 0; i < 5; ++i) {
                if (!read_int_range(g_make_frame_inputs[i], minimum[i], maximum[i], &values[i])) {
                        ui_text_set_content(g_make_status, "位置须在 ±8192 px 内，缩放 1–400%，画幅 1–240 px。");
                        return false;
                }
        }
        return true;
}

static void make_refresh_frames(const anim_build_t *build,
                                 wchar_t previews[][MAX_PATH])
{
        char size[32];

        stop_playback();
        memcpy(g_make_bmps, previews, (size_t)build->frames * sizeof(previews[0]));
        g_make_bmp_count = build->frames;
        set_canvas_image_240(g_make_canvas, previews[0], build->w, build->h);
        snprintf(size, sizeof(size), "%d × %d", build->w, build->h);
        ui_text_set_content(g_make_size_value, size);
}

static bool make_render_frame(const int values[5], bool force)
{
        anim_build_t edited = {0};
        wchar_t previews[MAX_FRAMES][MAX_PATH];
        char err[1024];

        if (!force && !memcmp(values, g_make_applied, sizeof(g_make_applied))) return true;

        if (!animtools_reframe(&g_build, &edited, values[FRAME_X], values[FRAME_Y],
                                values[FRAME_ZOOM], values[FRAME_W], values[FRAME_H],
                                err, sizeof(err)) ||
            animtools_build_bmps(&edited, previews, MAX_FRAMES, err, sizeof(err)) != edited.frames) {
                animtools_discard_build(&edited);
                ui_text_set_content(g_make_status, err);
                return false;
        }
        make_refresh_frames(&edited, previews);
        animtools_discard_build(&g_make_edit);
        g_make_edit = edited;
        memcpy(g_make_applied, values, sizeof(g_make_applied));
        ui_text_set_content(g_make_status, "画幅已更新，可播放或导出。");
        return true;
}

static bool make_apply_frame(bool force)
{
        int values[5];

        if (!g_build_valid) {
                ui_text_set_content(g_make_status, "请先导入 GIF 或图片。");
                return false;
        }
        return make_read_frame(values) && make_render_frame(values, force);
}

static void on_make_apply(ui_widget_t *w, ui_event_t *e, void *arg)
{
        make_apply_frame(true);
}

static void on_make_fit_frame(ui_widget_t *w, ui_event_t *e, void *arg)
{
        if (!g_build_valid) {
                ui_text_set_content(g_make_status, "请先导入 GIF 或图片。");
                return;
        }
        int longest = g_build.w > g_build.h ? g_build.w : g_build.h;
        int zoom = longest > 240 ? 24000 / longest : 100;
        const int values[] = { (240 - (g_build.w * zoom + 50) / 100) / 2,
                               (240 - (g_build.h * zoom + 50) / 100) / 2,
                               zoom, 240, 240 };
        for (int i = 0; i < 5; ++i) set_int_input(g_make_frame_inputs[i], values[i]);
        make_render_frame(values, false);
}

static void on_make_reset_frame(ui_widget_t *w, ui_event_t *e, void *arg)
{
        if (!g_build_valid) return;
        if (g_make_edit.esp_dir[0]) {
                wchar_t previews[MAX_FRAMES][MAX_PATH];
                char err[1024];
                if (animtools_build_bmps(&g_build, previews, MAX_FRAMES, err, sizeof(err)) != g_build.frames) {
                        ui_text_set_content(g_make_status, err);
                        return;
                }
                make_refresh_frames(&g_build, previews);
                animtools_discard_build(&g_make_edit);
                g_make_edit = (anim_build_t){0};
        }
        make_frame_defaults();
        ui_text_set_content(g_make_status, "已恢复原始画幅。");
}

static void on_make_canvas_down(ui_widget_t *w, ui_event_t *e, void *arg)
{
        if (g_build_valid && e->mouse.button == UI_MOUSE_BUTTON_LEFT) {
                g_make_dragging = GetCursorPos(&g_make_drag_start) != 0;
        }
}

static void make_poll_drag(void)
{
        if (!g_make_dragging || (GetAsyncKeyState(VK_LBUTTON) & 0x8000)) return;
        g_make_dragging = false;
        if (g_active_page != PAGE_ANIM || g_anim_tab != 1 || !g_build_valid) return;

        POINT end;
        if (!GetCursorPos(&end)) return;
        int side = MulDiv((int)g_make_canvas->border_box.width, app_window_dpi(), 96);
        if (side < 1) return;
        int dx = MulDiv(end.x - g_make_drag_start.x, 240, side);
        int dy = MulDiv(end.y - g_make_drag_start.y, 240, side);
        if (abs(dx) < 2 && abs(dy) < 2) return;
        int values[5];
        if (!make_read_frame(values)) return;
        values[FRAME_X] = bound_size(values[FRAME_X] + dx, -8192, 8192);
        values[FRAME_Y] = bound_size(values[FRAME_Y] + dy, -8192, 8192);
        set_int_input(g_make_frame_inputs[FRAME_X], values[FRAME_X]);
        set_int_input(g_make_frame_inputs[FRAME_Y], values[FRAME_Y]);
        make_render_frame(values, false);
}

static void on_make_import_asset(ui_widget_t *w, ui_event_t *e, void *arg)
{
        bool gif = (intptr_t)e->data != 0;
        char err[1024];
        char buf[128];
        anim_build_t b = {0};
        wchar_t previews[MAX_FRAMES][MAX_PATH];

        (void)w;
        (void)arg;
        bool imported = gif ? animtools_select_gif(&b, err, sizeof(err)) :
                animtools_select_sprite(&b, read_int_input(g_make_interval_input, 100),
                                        err, sizeof(err));
        if (!imported) {
                if (err[0]) ui_text_set_content(g_make_status, err);
                return;
        }
        int count = animtools_build_bmps(&b, previews, MAX_FRAMES, err, sizeof(err));
        if (count != b.frames) {
                animtools_discard_build(&b);
                ui_text_set_content(g_make_status, err);
                return;
        }

        make_refresh_frames(&b, previews);
        animtools_discard_build(&g_make_edit);
        g_make_edit = (anim_build_t){0};
        if (g_build_valid) animtools_discard_build(&g_build);
        g_build = b;
        g_build_valid = true;
        make_frame_defaults();
        ui_textinput_set_text(g_make_name_input, b.name);
        set_int_input(g_make_interval_input, b.t);
        snprintf(buf, sizeof(buf), "%d", b.frames);
        ui_text_set_content(g_make_frames_value, buf);
        snprintf(buf, sizeof(buf), "已导入 %d 帧 · %d × %d · %d ms/帧。",
                 b.frames, b.w, b.h, b.t);
        ui_text_set_content(g_make_status, buf);
}

static void on_make_play(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)e;
        (void)arg;
        if (!g_build_valid || g_make_bmp_count <= 0) {
                ui_text_set_content(g_make_status, "请先导入 GIF 或图片。");
                return;
        }
        if (g_playing && g_play_canvas == g_make_canvas) {
                stop_playback();
                return;
        }
        int interval;
        if (!read_int_range(g_make_interval_input, 5, 60000, &interval)) {
                ui_text_set_content(g_make_status, "请输入 5–60000 ms 的整数。");
                return;
        }
        if (!make_apply_frame(false)) return;
        const anim_build_t *build = make_current_build();
        start_playback(g_make_canvas, g_make_bmps, g_make_bmp_count, interval,
                       build->w, build->h, g_make_play_label);
}

static void on_make_clear(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)e;
        (void)arg;
        stop_playback();
        set_canvas_blank(g_make_canvas);
        if (g_build_valid) animtools_discard_build(&g_build);
        g_build = (anim_build_t){0};
        g_build_valid = false;
        animtools_discard_build(&g_make_edit);
        g_make_edit = (anim_build_t){0};
        make_frame_defaults();
        g_make_bmp_count = 0;
        ui_textinput_set_text(g_make_name_input, "");
        ui_text_set_content(g_make_size_value, "—");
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
                ui_text_set_content(g_make_status, "请先导入 GIF 或图片。");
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
        if (!read_int_range(g_make_interval_input, 5, 60000, &t)) {
                ui_text_set_content(g_make_status, "请输入 5–60000 ms 的整数。");
                return;
        }
        if (!make_apply_frame(false)) return;
        const anim_build_t *build = make_current_build();
        if (!animtools_export(build, g_sdcard, wname, msg, sizeof(msg))) {
                ui_text_set_content(g_make_status, msg);
                return;
        }
        index = espcfg_add_anim(name, build->frames, build->w, build->h, t,
                                msg, sizeof(msg));
        if (index < 0) {
                animtools_discard_export(g_sdcard, wname);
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
        apply_resource_row(g_ui_items[i], g_ui_item_labels[i],
                           u && u->index == g_ui_sel_index, hovered);
}

static void set_meter_open(bool open)
{
        g_meter_open = open;
        g_meter_preview_valid = false;
        g_meter_reveal_pending = open;
        if (g_meter_panel) st(g_meter_panel, "display", open ? "flex" : "none");
        if (g_meter_toggle_label) {
                ui_text_set_content(g_meter_toggle_label, open ? "收起仪表" : "仪表设置");
        }
        if (g_ui_list_scroll.view) scroll_box_move(&g_ui_list_scroll, false);
}

static void ui_clear_preview(void)
{
        set_meter_open(false);
        g_ui_sel = -1;
        g_ui_sel_index = -1;
        if (g_ui_layer_label) ui_text_set_content(g_ui_layer_label, "切换图层");
        if (g_ui_canvas) {
                set_canvas_blank(g_ui_canvas);
        }
        if (g_ui_bitmap[0]) {
                DeleteFileW(g_ui_bitmap);
                g_ui_bitmap[0] = L'\0';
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
        if (g_ui_list_scroll.view) scroll_box_move(&g_ui_list_scroll, false);
}

static bool render_ui_preview(int arr, const uipreview_meter_t *meter)
{
        const ui_info_t *u = espcfg_ui(arr);
        wchar_t bmp[MAX_PATH];
        wchar_t desc[MAX_PATH];
        wchar_t wlab[128];
        char err[1024];
        int pixel;

        if (u == NULL || g_ui_canvas == NULL) {
                return false;
        }
        ui_text_set_content(g_ui_name_value, u->name[0] ? u->name : "未命名");
        ui_text_set_content(g_ui_file_value, u->dir[0] ? u->dir : "文本界面");
        ui_text_set_content(g_ui_layer_label, u->lv ? "图层 · 动画上方" : "图层 · 动画下方");
        pixel = MulDiv(g_ui_canvas_side, app_window_dpi(), 96);
        swprintf(bmp, MAX_PATH, L"%ls\\u%u.bmp", g_preview_dir, ++g_ui_seq);
        err[0] = '\0';
        if (u->dir[0] != '\0') {
                if (!espcfg_ui_file_path(u, desc, MAX_PATH)) {
                        set_canvas_blank(g_ui_canvas);
                        ui_text_set_content(g_ui_status, "无法解析描述文件路径。");
                        return false;
                }
                bool ok = meter ?
                    uipreview_render_meter(desc, espcfg_sdcard(), pixel, bmp, meter,
                                           err, sizeof(err)) :
                    uipreview_render(desc, NULL, espcfg_sdcard(), pixel, bmp, err, sizeof(err));
                if (!ok) {
                        if (!meter) set_canvas_blank(g_ui_canvas);
                        ui_text_set_content(meter ? g_meter_status : g_ui_status, err);
                        return false;
                }
        } else if (u->lab[0] != '\0') {
                MultiByteToWideChar(CP_UTF8, 0, u->lab, -1, wlab, 128);
                if (!uipreview_render(NULL, wlab, espcfg_sdcard(), pixel, bmp,
                                      err, sizeof(err))) {
                        set_canvas_blank(g_ui_canvas);
                        ui_text_set_content(g_ui_status, err);
                        return false;
                }
        } else {
                set_canvas_blank(g_ui_canvas);
                ui_text_set_content(g_ui_status, "该 UI 没有 dir= 或 lab=。");
                return false;
        }
        set_canvas_image_240(g_ui_canvas, bmp, 240, 240);
        if (g_ui_bitmap[0]) DeleteFileW(g_ui_bitmap);
        wcscpy(g_ui_bitmap, bmp);
        g_ui_preview_pixels = pixel;
        if (!meter) ui_text_set_content(g_ui_status, "");
        return true;
}

static bool render_ui(int arr)
{
        return render_ui_preview(arr, NULL);
}

static void select_ui(int arr)
{
        const ui_info_t *u = espcfg_ui(arr);
        int i;

        if (u == NULL) {
                return;
        }
        set_meter_open(false);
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
        refresh_anim_list();
        refresh_event_list();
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
        swprintf(text, 512, L"从配置移除 [ui:%d]？描述文件会保留。\n请更新引用该编号的触摸事件。",
                 g_ui_sel_index);
        if (MessageBoxW(app_window_hwnd(), text, L"移除界面",
                        MB_YESNO | MB_ICONWARNING) != IDYES) {
                return;
        }
        if (!espcfg_delete_ui(g_ui_sel_index, msg, sizeof(msg))) {
                ui_text_set_content(g_ui_status, msg);
                return;
        }
        snprintf(msg, sizeof(msg), "已从配置移除 [ui:%d]，描述文件已保留。", g_ui_sel_index);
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

static void on_ui_layer(ui_widget_t *w, ui_event_t *event, void *arg)
{
        (void)w;
        (void)event;
        (void)arg;
        int index = g_ui_sel_index;
        const ui_info_t *ui = espcfg_ui(espcfg_find_ui(index));
        char error[512];
        if (!ui) {
                ui_text_set_content(g_ui_status, "请先选择界面。");
                return;
        }
        if (!espcfg_save_ui_layer(index, !ui->lv, error, sizeof(error))) {
                ui_text_set_content(g_ui_status, error);
                return;
        }
        select_ui(espcfg_find_ui(index));
}

static void refresh_meter_inputs(void)
{
        const ui_meter_t *meter = &g_meters[g_meter_index];
        char label[128];
        snprintf(label, sizeof(label), "%s %d/%d",
                 meter->arc ? "圆弧" : "进度条", g_meter_index + 1, g_meter_count);
        ui_text_set_content(g_meter_label, label);
        set_int_input(g_meter_inputs[0], meter->min);
        set_int_input(g_meter_inputs[1], meter->max);
        set_int_input(g_meter_inputs[2], meter->value);
}

static void on_meter_toggle(ui_widget_t *w, ui_event_t *event, void *arg)
{
        (void)w;
        (void)event;
        (void)arg;
        if (g_meter_open) {
                set_meter_open(false);
                render_ui(g_ui_sel);
                return;
        }
        const ui_info_t *ui = espcfg_ui(espcfg_find_ui(g_ui_sel_index));
        g_meter_count = espcfg_read_meters(ui, g_meters);
        if (g_meter_count <= 0) {
                ui_text_set_content(g_ui_status, g_meter_count == 0 ?
                    "此界面没有进度条或圆弧仪表。" : "请选中可读取描述文件的界面。");
                return;
        }
        g_meter_index = 0;
        refresh_meter_inputs();
        set_meter_open(true);
        ui_text_set_content(g_ui_status, "");
}

static bool read_meter_override(uipreview_meter_t *draft)
{
        draft->index = g_meter_index;
        return read_int_range(g_meter_inputs[0], -32768, 32767, &draft->min) &&
               read_int_range(g_meter_inputs[1], -32768, 32767, &draft->max) &&
               read_int_range(g_meter_inputs[2], -32768, 32767, &draft->value) &&
               draft->min < draft->max && draft->value >= draft->min && draft->value <= draft->max;
}

static void meter_preview_frame(void)
{
        static uint64_t last_update;
        static bool invalid;
        if (!g_meter_open || g_active_page != PAGE_UI || g_ui_sel < 0) {
                invalid = false;
                return;
        }
        if (g_meter_reveal_pending) {
                g_meter_reveal_pending = false;
                ui_widget_t *row = g_ui_items[g_ui_sel];
                float item_y, view_y;
                ui_widget_get_offset(row, NULL, NULL, &item_y);
                ui_widget_get_offset(g_ui_list_scroll.view, NULL, NULL, &view_y);
                float bottom = item_y - view_y + row->border_box.height;
                float height = g_ui_list_scroll.view->content_box.height;
                if (bottom > height) {
                        g_ui_list_scroll.offset += bottom - height;
                } else if (item_y < view_y) {
                        g_ui_list_scroll.offset -= view_y - item_y;
                }
                scroll_box_move(&g_ui_list_scroll, false);
        }
        uint64_t now = GetTickCount64();
        if (now - last_update < 120) return;
        last_update = now;
        uipreview_meter_t draft;
        if (!read_meter_override(&draft)) {
                if (!invalid) ui_text_set_content(g_meter_status, "输入超出有效范围");
                invalid = true;
                return;
        }
        bool changed = !g_meter_preview_valid || draft.index != g_meter_preview.index ||
            draft.min != g_meter_preview.min || draft.max != g_meter_preview.max ||
            draft.value != g_meter_preview.value;
        if (changed) {
                g_meter_preview = draft;
                g_meter_preview_valid = true;
                if (!render_ui_preview(g_ui_sel, &draft)) return;
        }
        if (changed || invalid) {
                const ui_meter_t *stored = &g_meters[g_meter_index];
                bool unsaved = draft.min != stored->min || draft.max != stored->max ||
                               draft.value != stored->value;
                ui_text_set_content(g_meter_status, unsaved ? "预览中 · 尚未保存" : "");
        }
        invalid = false;
}

static void on_meter_next(ui_widget_t *w, ui_event_t *event, void *arg)
{
        (void)w;
        (void)event;
        (void)arg;
        if (g_meter_count > 1) {
                const ui_meter_t *meter = &g_meters[g_meter_index];
                int values[] = {meter->min, meter->max, meter->value};
                for (int i = 0; i < 3; i++) {
                        int current;
                        if (!read_int_range(g_meter_inputs[i], INT_MIN, INT_MAX, &current) ||
                            current != values[i]) {
                                ui_text_set_content(g_ui_status, "请先保存当前仪表，或关闭设置放弃修改。");
                                return;
                        }
                }
                g_meter_index = (g_meter_index + 1) % g_meter_count;
                g_meter_preview_valid = false;
                refresh_meter_inputs();
                ui_text_set_content(g_ui_status, "");
        }
}

static void on_meter_save(ui_widget_t *w, ui_event_t *event, void *arg)
{
        (void)w;
        (void)event;
        (void)arg;
        uipreview_meter_t draft;
        if (!read_meter_override(&draft)) {
                ui_text_set_content(g_ui_status, "请填入 −32768 至 32767 的整数，并检查当前值是否在范围内。");
                return;
        }
        const ui_info_t *ui = espcfg_ui(espcfg_find_ui(g_ui_sel_index));
        char error[512];
        if (!espcfg_save_meter(ui, g_meter_index, &g_meters[g_meter_index],
                               draft.min, draft.max, draft.value, error, sizeof(error))) {
                ui_text_set_content(g_ui_status, error);
                return;
        }
        int index = g_meter_index;
        g_meter_count = espcfg_read_meters(ui, g_meters);
        if (index >= g_meter_count) {
                set_meter_open(false);
        } else {
                refresh_meter_inputs();
                g_meter_preview_valid = false;
                ui_text_set_content(g_meter_status, "");
        }
        if (render_ui(g_ui_sel)) ui_text_set_content(g_ui_status, "仪表设置已保存。");
}

static void build_meter_panel(ui_widget_t *parent)
{
        static const char *const labels[] = {"最小值", "最大值", "当前值"};
        g_meter_panel = theme_box("pp-column");
        st(g_meter_panel, "display", "none");
        st(g_meter_panel, "width", "100%");
        st(g_meter_panel, "padding", "8px");
        st(g_meter_panel, "margin-top", "8px");
        st(g_meter_panel, "border-radius", "8px");
        st(g_meter_panel, "flex-shrink", "0");
        set_paint(g_meter_panel, "fill-raised");
        ui_widget_t *header = theme_box("pp-row");
        ui_widget_append(g_meter_panel, header);
        g_meter_label = make_text("", "14px", "fg-title", 1);
        ui_widget_add_class(g_meter_label, "pp-fill");
        ui_widget_append(header, g_meter_label);
        ui_widget_t *next = make_action_button("下一个", on_meter_next, NULL, NULL);
        st(next, "height", "27px");
        st(next, "padding", "0px 8px");
        ui_widget_append(header, next);
        for (int i = 0; i < 3; i++) {
                ui_widget_t *row = theme_box("pp-row");
                st(row, "margin-top", "5px");
                ui_widget_t *label = make_text(labels[i], "12px", "fg-body", 0);
                ui_widget_add_class(label, "pp-fill");
                ui_widget_append(row, label);
                g_meter_inputs[i] = make_text_input("", "110px", NULL);
                st(g_meter_inputs[i], "height", "27px");
                st(g_meter_inputs[i], "font-size", "13px");
                ui_widget_append(row, g_meter_inputs[i]);
                ui_widget_append(g_meter_panel, row);
        }
        ui_widget_t *footer = theme_box("pp-row");
        st(footer, "margin-top", "7px");
        g_meter_status = make_text("", "11px", "fg-muted", 0);
        ui_widget_add_class(g_meter_status, "pp-fill");
        ui_widget_append(footer, g_meter_status);
        ui_widget_t *save = make_action_button("保存", on_meter_save, NULL, NULL);
        st(save, "height", "27px");
        st(save, "padding", "0px 8px");
        ui_widget_append(footer, save);
        ui_widget_append(g_meter_panel, footer);
        ui_widget_append(parent, g_meter_panel);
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
        ui_widget_t *inp = make_text_input(cmd, "300px", "例如 sa:0");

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
static bool event_value_from_inputs(int i, int skip, char *value, size_t cap)
{
        int k;
        char u8[1024];
        char one[84];

        if (value == NULL || cap == 0) return false;
        value[0] = '\0';
        for (k = 0; k < g_event_input_count[i]; k++) {
                if (k == skip) {
                        continue;
                }
                event_input_text(g_event_inputs[i][k], u8, sizeof(u8));
                if (u8[0] == '\0') {
                        continue;
                }
                if (strlen(u8) > 80 || strpbrk(u8, "[]\r\n")) return false;
                snprintf(one, sizeof(one), "[%.80s]", u8);
                if (strlen(value) + strlen(one) + 2 > cap) return false;
                if (value[0]) {
                        strncat(value, ",", cap - strlen(value) - 1);
                }
                strncat(value, one, cap - strlen(value) - 1);
        }
        return true;
}

static void event_body_fill(int i);
static void event_update_header(int i)
{
        const event_info_t *event = espcfg_event(i);
        char label[128], count[32];
        int n = event_command_count(event->value);
        snprintf(label, sizeof(label), "%s   %s", g_event_open[i] ? "−" : "+", event->label);
        snprintf(count, sizeof(count), "%d / 4", n);
        ui_text_set_content(g_event_value_labels[i], label);
        ui_text_set_content(g_event_counts[i], n ? count : "未配置");
        set_paint(g_event_counts[i], n ? "fg-accent" : "fg-muted");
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
        if (!event_value_from_inputs(i, k, value, sizeof(value))) {
                event_set_status("请检查其他指令，每行最多 80 字节，无需方括号。");
                return;
        }
        if (!espcfg_event_set(i, value, msg, sizeof(msg))) {
                event_set_status(msg);
                return;
        }
        event_body_fill(i);
        event_update_header(i);
        ui_text_set_content(g_event_transfer, "工作区已更新，待发送");
        event_set_status("已从工作区删除一条指令。");
}

static void on_event_move_up(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w; (void)arg;
        int code = (int)(intptr_t)e->data;
        int i = code >> 4, k = code & 15;
        if (g_event_play_mode || i < 0 || i >= ESPCFG_EVENT_COUNT ||
            k < 1 || k >= g_event_input_count[i]) return;
        ui_widget_t **inputs = g_event_inputs[i];
        char current[1024], previous[1024];
        event_input_text(inputs[k], current, sizeof(current));
        event_input_text(inputs[k - 1], previous, sizeof(previous));
        ui_textinput_set_text(inputs[k - 1], current);
        ui_textinput_set_text(inputs[k], previous);
        ui_set_focus(inputs[k - 1]);
        event_set_status("已调整执行顺序，请保存。");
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
        if (cmd_index > 0) {
                ui_widget_t *up = ed_button("上移", on_event_move_up,
                                            (void *)(intptr_t)((i << 4) | cmd_index), 0);
                st(up, "padding", "0 6px");
                st(up, "height", "26px");
                st(up, "margin-left", "6px");
                ui_widget_append(row, up);
        }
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

static bool event_collect_inputs(char *msg, size_t cap)
{
        char values[ESPCFG_EVENT_COUNT][512];
        const char *changes[ESPCFG_EVENT_COUNT] = {0};
        bool changed = false;
        for (int i = 0; i < ESPCFG_EVENT_COUNT; i++) {
                const event_info_t *e = espcfg_event(i);

                if (e == NULL || g_event_input_count[i] <= 0) {
                        continue;
                }
                if (!event_value_from_inputs(i, -1, values[i], sizeof(values[i]))) {
                        snprintf(msg, cap, "请检查「%s」：每行一条指令，最多 80 字节，无需方括号。", e->label);
                        return false;
                }
                if (strcmp(values[i], e->value) == 0) continue;
                changes[i] = values[i];
                changed = true;
        }
        if (changed && !espcfg_events_save(changes, msg, cap)) return false;
        if (changed) ui_text_set_content(g_event_transfer, "工作区已更新，待发送");
        if (msg && cap) {
                snprintf(msg, cap, "已保存到工作区。点击「保存并发送配置」更新设备。");
        }
        return true;
}

static void event_update_target(void)
{
        if (!g_event_target) return;
        if (g_event_hint) {
                static const char *steps[] = {
                        "松开时立即执行。新动画可能打断按下动画。",
                        "按下时立即执行。按住期间不会进入接续阶段。",
                        "松开后执行。若按下或抬起动画开启了完成回报，会先等回报。",
                        "接续动作后执行。没有要等的回报时立即执行，可用来恢复待机。"
                };
                const char *tip = !espcfg_event(g_event_sel) ? "设备测试使用卡上已生效的指令。" :
                        g_event_sel == ESPCFG_EVENT_COUNT - 1 ? "首次成功加载配置时执行。" :
                        steps[g_event_sel % 4];
                ui_text_set_content(g_event_hint, tip);
        }
        const event_info_t *event = espcfg_event(g_event_sel);
        char label[128];
        if (event) {
                snprintf(label, sizeof(label), "%s   ·   ev:%d", event->label, g_event_sel);
                ui_text_set_content(g_event_target, label);
        } else {
                ui_text_set_content(g_event_target, "请选择事件");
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

static int event_group_default(void)
{
        return g_event_filter < 2 ? ESPCFG_EVENT_COUNT - 1 : (g_event_filter - 2) * 4 + 1;
}

static void on_event_filter(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w; (void)arg;
        if (g_event_play_mode) return;
        g_event_filter = (int)(intptr_t)e->data;
        for (int i = 0; i < 5; ++i) {
                bool selected = i == g_event_filter;
                set_paint(g_event_filters[i], selected ? "fill-secondary-press" : "fill-chrome");
                set_paint(ui_widget_get_child(g_event_filters[i], 0),
                          selected ? "fg-title" : "fg-muted");
        }
        for (int i = 0; i < ESPCFG_EVENT_COUNT; ++i) {
                int group = i == ESPCFG_EVENT_COUNT - 1 ? 1 : 2 + i / 4;
                st(g_event_items[i]->parent, "display",
                   !g_event_filter || g_event_filter == group ? "flex" : "none");
        }
        if (g_event_filter) {
                g_event_sel = event_group_default();
                if (!g_event_open[g_event_sel]) {
                        g_event_open[g_event_sel] = true;
                        if (!g_event_add_rows[g_event_sel]) event_body_fill(g_event_sel);
                        st(g_event_bodies[g_event_sel], "display", "flex");
                        event_update_header(g_event_sel);
                }
        }
        event_update_target();
        for (int i = 0; i < ESPCFG_EVENT_COUNT; ++i) apply_event_item_style(i);
        g_event_scroll = 0;
        event_list_clamp_scroll();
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
        event_update_target();

        for (i = 0; i < ESPCFG_EVENT_COUNT; i++) {
                const event_info_t *e = espcfg_event(i);
                if (e == NULL || g_event_items[i] == NULL) {
                        continue;
                }
                event_update_header(i);
                if (g_event_bodies[i]) {
                        bool open = g_event_open[i];

                        st(g_event_bodies[i], "display", open ? "flex" : "none");
                        if (open || g_event_add_rows[i]) {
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
        event_update_target();
        g_event_open[arr] = !g_event_open[arr];
        /* Expanding another event must not recreate unsaved text inputs. */
        if (g_event_open[arr] && !g_event_add_rows[arr]) event_body_fill(arr);
        st(g_event_bodies[arr], "display", g_event_open[arr] ? "flex" : "none");
        event_update_header(arr);
        for (int i = 0; i < ESPCFG_EVENT_COUNT; ++i) apply_event_item_style(i);
        event_list_clamp_scroll();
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
        set_canvas_image_240(g_event_preview, g_ev_bmps[0], g_ev_iw, g_ev_ih);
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
        set_canvas_image_240(g_event_preview, bmp, 240, 240);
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
        static const char *stage_name[4] = {"按下", "抬起", "接续", "收尾"};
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
        set_canvas_image_240(g_event_canvas, p->bmps[0], p->w, p->h);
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
                set_canvas_image_240(g_event_canvas, p->bmps[0], p->w, p->h);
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
                set_canvas_blank(g_event_canvas);
                g_pin_state = 0;
                event_release_prepared();
                event_apply_pin_state();
                refresh_event_list();
                if (g_event_play_label) {
                        ui_text_set_content(g_event_play_label, "开始模拟");
                }
                event_set_status("已停止模拟，可继续编辑事件。");
                return;
        }
        if (!event_collect_inputs(msg, sizeof(msg))) {
                event_set_status(msg);
                return;
        }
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
                ui_text_set_content(g_event_play_label, "停止模拟");
        }
        if (g_event_sel >= 0 && g_ev_prep[g_event_sel].kind) {
                event_show_stage(g_event_sel, 4);
        }
        event_set_status("模拟中，可按住或松开左、中、右键。停止模拟后可继续编辑。");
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
                set_canvas_blank(g_event_canvas);
                g_pin_state = 0;
                event_release_prepared();
                if (g_event_play_label) {
                        ui_text_set_content(g_event_play_label, "开始模拟");
                }
        }
        if (!espcfg_load(espcfg_sdcard(), msg, sizeof(msg))) {
                event_set_status(msg);
                return;
        }
        g_event_sel = event_group_default();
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
        if (event_collect_inputs(msg, sizeof(msg))) refresh_event_list();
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
                                                     p->w, p->h);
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
                                                    p->h);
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
static void device_received(const char *line);
static void query_animations(ui_widget_t *, ui_event_t *, void *);
static anim_info_t remote_anim[ESPCFG_MAX_ANIMS], pending_anim[ESPCFG_MAX_ANIMS];
static bool listing, list_invalid, checking_config;
static ULONGLONG query_deadline;
static char cfg_header[64];

static const anim_info_t *ed_anim(int pos)
{
        if (pos < ESPCFG_MAX_ANIMS) return espcfg_anim(pos);
        int id = pos - ESPCFG_MAX_ANIMS;
        return id < ESPCFG_MAX_ANIMS && remote_anim[id].frames ? &remote_anim[id] : NULL;
}
static void ed_build_sa(void);
static void ed_build_ml(void);
static void ed_build_su(void);
static void ed_build_res(void);
static void ed_build_cn(void);
static void ed_build_misc(void);
static void ed_update_canvas(void);
static void ed_build_content(void);
static bool ed_collect_fields(char *err, size_t cap);
static bool ed_refresh_command(bool collect);
static void ed_update_event_label(void);
static void ed_defaults(void);
static void ed_release_sa_frames(void);
static void ed_sa_center(void);
static void ed_show_event_picker(bool open);
static void ed_prepare_sa_frames(void);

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
        ui_widget_t *l = make_text(text, "13px",
                                   primary ? "fg-white" : "fg-title", 0);

        st(b, "height", "32px");
        st(b, "padding", "0 18px");
        st(b, "box-sizing", "border-box");
        st(b, "display", "flex");
        st(b, "align-items", "center");
        st(b, "justify-content", "center");
        st(b, "border-radius", "7px");
        st(b, "flex-shrink", "0");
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

static void on_ed_field_change(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)e;
        (void)arg;
        g_ed_command_dirty = true;
        ui_text_set_content(g_ed_status, "");
}

static ui_widget_t *ed_make_field(ui_widget_t *row, const char *label,
                                  const char *value, const char *width)
{
        ui_widget_t *column = theme_box("pp-column");
        ui_widget_t *input = make_text_input(value, width, NULL);

        st(row, "min-height", "54px");
        st(row, "align-items", "flex-start");
        char column_width[24];
        snprintf(column_width, sizeof(column_width), "%dpx", atoi(width) + 10);
        st(column, "width", strcmp(width, "100%") == 0 ? width : column_width);
        st(column, "height", "54px");
        st(column, "flex-shrink", "0");
        ui_widget_t *caption = make_text(label, "12px", "fg-body", 0);
        st(caption, "height", "17px");
        st(caption, "flex-shrink", "0");
        ui_widget_append(column, caption);
        st(input, "margin-top", "3px");
        st(input, "height", "30px");
        st(input, "min-width", "0px");
        st(input, "flex-shrink", "0");
        st(input, "font-size", "14px");
        ui_widget_on(input, "change", on_ed_field_change, NULL);
        ui_widget_append(column, input);
        ui_widget_append(row, column);
        return input;
}

static ui_widget_t *ed_number(ui_widget_t *row, const char *label, const char *width,
                              int *value, int min, int max)
{
        char text[24];
        snprintf(text, sizeof(text), "%d", *value);
        ui_widget_t *input = ed_make_field(row, label, text, width);
        if (g_ed_field_count < ED_MAX_FIELDS) {
                g_ed_fields[g_ed_field_count++] = (ed_field){input, label, value, min, max, NULL, 0};
        }
        return input;
}

static ui_widget_t *ed_text(ui_widget_t *row, const char *label, const char *width,
                            char *value, size_t capacity)
{
        ui_widget_t *input = ed_make_field(row, label, value, width);
        if (g_ed_field_count < ED_MAX_FIELDS) {
                g_ed_fields[g_ed_field_count++] = (ed_field){input, label, NULL, 0, 0, value, capacity};
        }
        return input;
}

static bool ed_collect_fields(char *err, size_t cap)
{
        bool ok = true;
        for (int i = 0; i < g_ed_field_count; i++) {
                const ed_field *field = &g_ed_fields[i];
                char issue[120] = "";
                if (field->number) {
                        if (!read_int_range(field->input, field->min, field->max, field->number)) {
                                snprintf(issue, sizeof(issue), "%s须为 %d 到 %d 的整数。",
                                         field->label, field->min, field->max);
                        }
                } else {
                        wchar_t text[256];
                        size_t n = ui_textinput_get_text_w(field->input, 0, 255, text);
                        text[n < 255 ? n : 255] = L'\0';
                        char utf8[1024];
                        int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text, -1,
                                                       utf8, sizeof(utf8), NULL, NULL);
                        if (n >= 255 || size <= 0 || (size_t)size > field->capacity) {
                                snprintf(issue, sizeof(issue), "%s过长或包含无效字符。", field->label);
                        } else {
                                memcpy(field->text, utf8, (size_t)size);
                        }
                }
                if (issue[0] && ok) {
                        if (err) snprintf(err, cap, "%s", issue);
                        ok = false;
                }
        }
        return ok;
}

static void on_ed_close(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)e;
        (void)arg;
        g_ed_open = false;
        g_ed_playing = false;
        ed_release_sa_frames();
        if (g_editor_standalone) {
                app_window_close();
                return;
        }
        st(g_ed_win, "display", "none");
}

static bool copy_clipboard(const char *utf8)
{
        int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8, -1, NULL, 0);
        if (length <= 0) return false;
        HGLOBAL buffer = GlobalAlloc(GMEM_MOVEABLE, sizeof(wchar_t) * (size_t)length);
        if (!buffer) return false;
        wchar_t *text = GlobalLock(buffer);
        if (!text) {
                GlobalFree(buffer);
                return false;
        }
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8, -1, text, length);
        GlobalUnlock(buffer);
        bool copied = false;
        if (OpenClipboard(app_window_hwnd())) {
                copied = EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, buffer) != NULL;
                CloseClipboard();
        }
        if (!copied) GlobalFree(buffer);
        return copied;
}

static bool device_send(const char *command, ui_widget_t *status);
static bool device_connect(ui_widget_t *status);

static void on_ed_send(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w; (void)e; (void)arg;
        if (!ed_refresh_command(true)) return;
        if (g_editor_standalone && !esp_link_is_open()) {
                char msg[256];
                if (!esp_link_connect_auto(NULL, msg, sizeof(msg))) {
                        ui_text_set_content(g_ed_status, msg);
                        return;
                }
        } else if (!device_connect(g_ed_status)) return;
        device_send(g_ed_cmd, g_ed_status);
}

/* Accept the editor's sa/su syntax without discarding empty CSV fields. */
static bool ed_import_command(wchar_t *text)
{
        wchar_t *fields[8] = {text + 3};
        int count = 1, index;
        if (wcslen(text) < 4 || text[2] != L':') return false;
        for (wchar_t *p = fields[0]; *p; ++p) {
                if (*p != L',') continue;
                if (count == 8) return false;
                *p = 0;
                fields[count++] = p + 1;
        }
        if (!parse_int_range(fields[0], 0, 32767, &index)) return false;
        if (!_wcsnicmp(text, L"su:", 3)) {
                int pos = espcfg_find_ui(index), layer = 0;
                if (pos < 0 || count > 2 ||
                    (count == 2 && !parse_int_range(fields[1], 0, 1, &layer))) return false;
                g_ed_su_idx = pos;
                g_ed_su_use_cfg = count == 1;
                g_ed_su_lv = layer;
                g_ed_kind = ED_K_SU;
                return true;
        }
        if (_wcsnicmp(text, L"sa:", 3)) return false;
        int pos = espcfg_find_anim(index);
        if (pos < 0 && index >= 0 && index < ESPCFG_MAX_ANIMS) pos = ESPCFG_MAX_ANIMS + index;
        const anim_info_t *anim = ed_anim(pos);
        if (!anim) return false;
        int x = 0, y = 0, times = 0, mirror = 0, mode = 0, frame = 0;
        bool back = false;
        if (count > 1 && *fields[1] && !parse_int_range(fields[1], -32768, 32767, &x)) return false;
        if (count > 2 && *fields[2] && !parse_int_range(fields[2], -32768, 32767, &y)) return false;
        if (count > 3) {
                if (wcsspn(fields[3], L"xXyY") != wcslen(fields[3])) return false;
                if (wcspbrk(fields[3], L"xX")) mirror |= 1;
                if (wcspbrk(fields[3], L"yY")) mirror |= 2;
        }
        if (count > 4 && *fields[4] && !parse_int_range(fields[4], 0, 100000, &times)) return false;
        for (int i = 5; i < count; ++i) {
                if (!*fields[i]) continue;
                if (i >= 6 && i == count - 1 && !_wcsicmp(fields[i], L"b")) {
                        back = true;
                } else if (i < 7 && times && parse_int_range(fields[i], 0, anim->frames - 1, &frame)) {
                        mode = i - 4;
                } else return false;
        }
        g_ed_kind = ED_K_SA;
        g_ed_sa_anim = pos;
        ed_sa_center();
        if (anim->x != INT_MIN) g_ed_x = anim->x;
        if (anim->y != INT_MIN) g_ed_y = anim->y;
        if (count > 1 && *fields[1]) g_ed_x = x;
        if (count > 2 && *fields[2]) g_ed_y = y;
        g_ed_times = times;
        g_ed_mirror = mirror;
        g_ed_finish_mode = mode;
        g_ed_finish_frame = frame;
        g_ed_back = back;
        g_ed_sa_advanced = mode || back;
        ed_prepare_sa_frames();
        return true;
}

static void on_ed_paste(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w; (void)e; (void)arg;
        wchar_t command[256] = {0};
        if (OpenClipboard(app_window_hwnd())) {
                HANDLE data = GetClipboardData(CF_UNICODETEXT);
                const wchar_t *text = data ? GlobalLock(data) : NULL;
                if (text) {
                        size_t cap = GlobalSize(data) / sizeof(wchar_t);
                        size_t length = wcsnlen(text, cap);
                        if (length < cap && length < 256) wcscpy(command, text);
                        GlobalUnlock(data);
                }
                CloseClipboard();
        }
        if (!ed_import_command(command)) {
                ui_text_set_content(g_ed_status, "请复制一条有效的 sa 或 su 指令，并检查工作区资源编号。");
                return;
        }
        ed_show_event_picker(false);
        ed_rebuild();
}

static void on_ed_copy(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)e;
        (void)arg;
        if (!ed_refresh_command(true)) {
                ui_text_set_content(g_ed_status, "请先修正指令预览中的参数。");
                return;
        }
        bool copied = copy_clipboard(g_ed_cmd);
        ui_text_set_content(g_ed_status, copied ? "已复制指令。" : "剪贴板暂不可用，请重试。");
}

static void ed_show_event_picker(bool open)
{
        g_ed_event_picker_open = open;
        st(g_ed_event_panel, "display", open ? "flex" : "none");
}

static void on_ed_event_picker(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)e;
        (void)arg;
        ed_show_event_picker(!g_ed_event_picker_open);
}

static void on_ed_target(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)arg;
        g_ed_target = (int)(intptr_t)e->data;
        ed_show_event_picker(false);
        ed_update_event_label();
        ui_text_set_content(g_ed_status, "已选择事件，点击「添加到事件」保存当前指令。");
}

static void on_ed_bind(ui_widget_t *w, ui_event_t *e, void *arg)
{
        char msg[1024];

        (void)w;
        (void)e;
        (void)arg;
        if (!ed_refresh_command(true)) {
                ui_text_set_content(g_ed_status, "请先修正指令预览中的参数。");
                return;
        }
        if (strlen(g_ed_cmd) > 80) {
                ui_text_set_content(g_ed_status, "事件动作最多 80 字节。可缩短参数或复制指令使用。");
                return;
        }
        if (!espcfg_event(g_ed_target)) {
                ed_show_event_picker(true);
                ui_text_set_content(g_ed_status, "请先选择要添加指令的触摸事件。");
                return;
        }
        if (!g_editor_standalone && !event_collect_inputs(msg, sizeof(msg))) {
                ui_text_set_content(g_ed_status, msg);
                return;
        }
        if (espcfg_event_append(g_ed_target, g_ed_cmd, msg, sizeof(msg))) {
                const event_info_t *ev = espcfg_event(g_ed_target);
                if (g_event_transfer) ui_text_set_content(g_event_transfer, "工作区已更新，待发送");
                snprintf(msg, sizeof(msg), "已添加到「%s」。请在事件页保存并发送配置。", ev->label);
                refresh_event_list();
        }
        ed_update_event_label();
        ui_text_set_content(g_ed_status, msg);
}

static void ed_update_event_label(void)
{
        const event_info_t *event = espcfg_event(g_ed_target);
        char label[100];

        if (event) {
                int count = 0;
                for (const char *p = event->value; *p; p++) {
                        if (*p == '[') count++;
                }
                snprintf(label, sizeof(label), "目标 · %s  %d/4", event->label, count);
        } else {
                snprintf(label, sizeof(label), "选择绑定事件");
        }
        ui_text_set_content(g_ed_event_label, label);
}

static void on_ed_kind_click(ui_widget_t *w, ui_event_t *e, void *arg)
{
        int kind = (int)(intptr_t)e->data;

        (void)w;
        (void)arg;
        if (kind == g_ed_kind) return;
        ed_collect_fields(NULL, 0);
        if (g_ed_kind <= ED_K_ML) {
                g_ed_position[g_ed_kind][0] = g_ed_x;
                g_ed_position[g_ed_kind][1] = g_ed_y;
        }
        g_ed_kind = kind;
        if (kind == ED_K_SA && !g_ed_images[0]) ed_prepare_sa_frames();
        if (kind <= ED_K_ML) {
                g_ed_x = g_ed_position[kind][0];
                g_ed_y = g_ed_position[kind][1];
        }
        ed_show_event_picker(false);
        g_editor_scroll.offset = 0;
        ed_rebuild();
}

static void ed_build_event_picker(void)
{
        g_ed_event_panel = theme_box("pp-column");
        st(g_ed_event_panel, "position", "absolute");
        st(g_ed_event_panel, "right", "16px");
        st(g_ed_event_panel, "bottom", "112px");
        st(g_ed_event_panel, "z-index", "1");
        st(g_ed_event_panel, "width", "436px");
        st(g_ed_event_panel, "padding", "12px");
        st(g_ed_event_panel, "box-sizing", "border-box");
        st(g_ed_event_panel, "border-radius", "10px");
        set_paint(g_ed_event_panel, "fill-surface");
        set_paint(g_ed_event_panel, "edge-panel");
        set_paint(g_ed_event_panel, "shadow-popup");
        ui_widget_append(g_ed_event_panel, make_text("选择触发事件", "15px", "fg-title", 1));
        for (int group = 0; group < 4; group++) {
                ui_widget_t *row = ed_row();
                ui_widget_append(g_ed_event_panel, row);
                int order[] = {1, 0, 2, 3};
                for (int i = 0; i < (group < 3 ? 4 : 1); i++) {
                        int index = group < 3 ? group * 4 + order[i] : ESPCFG_EVENT_COUNT - 1;
                        const event_info_t *event = espcfg_event(index);
                        ui_widget_t *button = ed_button(event->label, on_ed_target,
                                                        (void *)(intptr_t)index, 0);
                        st(button, "padding", "0 8px");
                        st(button, "margin-right", "6px");
                        ui_widget_append(row, button);
                }
        }
        ui_widget_append(g_ed_win, g_ed_event_panel);
        ed_show_event_picker(false);
}

static void ed_build_output(void)
{
        ui_widget_t *footer = theme_box("pp-column");
        st(footer, "width", "100%");
        st(footer, "box-sizing", "border-box");
        st(footer, "padding", "8px 16px 6px");
        st(footer, "flex-shrink", "0");
        set_paint(footer, "fill-chrome");
        set_paint(footer, "top-divider");
        ui_widget_append(g_ed_win, footer);

        ui_widget_t *row = theme_box("pp-row");
        st(row, "align-items", "center");
        ui_widget_append(footer, row);
        ui_widget_t *preview = theme_box("pp-column");
        ui_widget_add_class(preview, "pp-fill");
        st(preview, "min-width", "0px");
        st(preview, "margin-right", "12px");
        ui_widget_append(row, preview);
        g_ed_output_caption = make_text("指令预览", "12px", "fg-muted", 0);
        ui_widget_append(preview, g_ed_output_caption);
        g_ed_output = make_text("", "13px", "fg-accent", 0);
        make_wrap(g_ed_output);
        st(g_ed_output, "width", "100%");
        st(g_ed_output, "height", "60px");
        st(g_ed_output, "flex-shrink", "0");
        ui_widget_append(preview, g_ed_output);

        ui_widget_t *actions = theme_box("pp-column");
        st(actions, "flex-shrink", "0");
        ui_widget_append(row, actions);
        ui_widget_t *buttons = theme_box("pp-row");
        ui_widget_append(actions, buttons);
        ui_widget_append(buttons, ed_button("立即执行", on_ed_send, NULL, 1));
        ui_widget_t *copy = ed_button("复制指令", on_ed_copy, NULL, 0);
        st(copy, "margin-left", "6px");
        ui_widget_append(buttons, copy);
        ui_widget_t *bind = ed_button("添加到事件", on_ed_bind, NULL, 0);
        st(bind, "margin-left", "6px");
        ui_widget_append(buttons, bind);
        ui_widget_t *target = ed_button("", on_ed_event_picker, NULL, 0);
        st(target, "width", "100%");
        st(target, "height", "26px");
        st(target, "margin-top", "4px");
        g_ed_event_label = ui_widget_get_child(target, 0);
        ui_widget_append(actions, target);
        ed_update_event_label();

        g_ed_status = make_text("", "12px", "fg-muted", 0);
        st(g_ed_status, "height", "20px");
        st(g_ed_status, "width", "100%");
        ui_widget_append(footer, g_ed_status);
        ed_build_event_picker();
}

static ui_widget_t *main_drag_area, *editor_drag_area;

static void ed_build_chrome(void)
{
        ui_widget_t *titlebar;
        ui_widget_t *title_drag;
        ui_widget_t *btns;
        ui_widget_t *title;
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
        editor_drag_area = title_drag;
        ui_widget_append(titlebar, title_drag);
        btns = ui_create_widget(NULL);
        st(btns, "display", "flex");
        st(btns, "align-items", "center");
        st(btns, "flex-shrink", "0");
        ui_widget_append(titlebar, btns);
        ui_widget_t *paste = ed_button("粘贴 sa / su", on_ed_paste, NULL, 0);
        st(paste, "margin-right", "8px");
        ui_widget_append(btns, paste);
        ui_widget_append(btns, make_theme_button(&g_ed_theme_label, &g_ed_theme_icon));
        if (g_editor_standalone) {
                close = theme_box("pp-editor-control");
                ui_widget_add_class(close, "pp-editor-close");
                ui_widget_append(close, make_icon(ICON_CLOSE, 16, "fg-title"));
                ui_widget_on(close, "click", on_ed_close, NULL);
        } else {
                close = ed_button("返回", on_ed_close, NULL, 0);
                st(close, "margin-left", "8px");
        }
        ui_widget_append(btns, close);

        static const char *names[] = {
                "播放动画", "屏幕组件", "显示界面", "资源管理", "设备维护", "快捷指令",
        };
        ui_widget_t *tabs = theme_box("pp-row");
        st(tabs, "padding", "10px 16px");
        st(tabs, "flex-shrink", "0");
        set_paint(tabs, "bottom-divider");
        ui_widget_append(g_ed_win, tabs);
        for (int i = 0; i < 6; i++) {
                g_ed_tabs[i] = ed_button(names[i], on_ed_kind_click, (void *)(intptr_t)i, 0);
                st(g_ed_tabs[i], "padding", "0 12px");
                st(g_ed_tabs[i], "margin-right", "6px");
                ui_widget_append(tabs, g_ed_tabs[i]);
        }
        g_ed_body = make_scroll_box(g_ed_win, &g_editor_scroll);
        st(g_ed_body, "padding", "12px 16px");
        ui_widget_on(g_editor_scroll.view, "mousewheel", on_scroll_box_wheel, &g_editor_scroll);
        ed_build_output();
}

static void ed_build_content(void)
{
        g_ed_choice_count = 0;
        ui_widget_empty(g_ed_body);
        g_ed_playing = false;
        g_ed_drag = false;
        g_ed_field_count = 0;
        g_ed_progress = g_ed_frame_label = NULL;
        g_ed_seek = -1;
        g_ed_play_frame = 0;
        g_ed_canvas = g_ed_res = g_ed_res_text = g_ed_coord = NULL;
        g_ed_preview_panel = NULL;
        g_ed_play_label = g_ed_in_x = g_ed_in_y = g_ed_in_rtc = NULL;
        for (int i = 0; i < 6; i++) {
                set_paint(g_ed_tabs[i], i == g_ed_kind ? "edge-selected" : "edge-panel");
                set_paint(ui_widget_get_child(g_ed_tabs[i], 0), i == g_ed_kind ? "fg-accent" : "fg-title");
        }
        switch (g_ed_kind) {
        case ED_K_SA: ed_build_sa(); break;
        case ED_K_ML: ed_build_ml(); break;
        case ED_K_SU: ed_build_su(); break;
        case ED_K_RES: ed_build_res(); break;
        case ED_K_CN: ed_build_cn(); break;
        default: ed_build_misc(); break;
        }
        ui_widget_request_refresh_children(g_ed_body);
        ui_widget_reflow(g_ed_body);
        scroll_box_move(&g_editor_scroll, false);
        ui_text_set_content(g_ed_status, "");
        ed_refresh_command(false);
}


static void ed_rebuild(void)
{
        g_ed_rebuild_pending = true;
}

static void ed_open(void)
{
        if (g_ed_open || resource_sync_active()) return;
        g_ed_open = true;
        if (!esp_link_is_open()) memset(remote_anim, 0, sizeof(remote_anim));
        if (g_active_page == PAGE_RES) g_ed_target = g_event_sel;
        ed_update_event_label();
        ed_show_event_picker(false);
        if (!g_ed_initialized) {
                g_ed_initialized = true;
                ed_defaults();
        } else {
                ed_collect_fields(NULL, 0);
                if (!ed_anim(g_ed_sa_anim)) g_ed_sa_anim = 0;
                if (g_ed_su_idx >= espcfg_ui_count()) g_ed_su_idx = 0;
                if (g_ed_kind == ED_K_SA) ed_prepare_sa_frames();
        }
        st(g_ed_win, "display", "flex");
        ed_rebuild();
        if (esp_link_is_open()) query_animations(NULL, NULL, NULL);
}

static void on_event_editor_open(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)e;
        (void)arg;
        ed_open();
}

/* ---------------- 指令编辑器：参数/画布 ---------------- */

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
                const anim_info_t *a = ed_anim(g_ed_sa_anim);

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
        const anim_info_t *a = ed_anim(g_ed_sa_anim);
        int w = a && a->w > 0 ? a->w : 80;
        int h = a && a->h > 0 ? a->h : 80;

        g_ed_x = (240 - w) / 2;
        g_ed_y = (240 - h) / 2;

}

static void ed_release_sa_frames(void)
{
        for (int i = 0; i < MAX_FRAMES; ++i) {
                if (!g_ed_images[i]) continue;
                ui_image_destroy(g_ed_images[i]);
                g_ed_images[i] = NULL;
                DeleteFileW(g_ed_frames[i]);
        }
        g_ed_play_frame = 0;
        g_ed_seek = -1;
}

/* Pin decoded frames across loops. Only convert one new frame per tick. */
static bool ed_cache_sa_frame(const anim_info_t *anim, int index)
{
        wchar_t esp[MAX_PATH];
        char url[MAX_PATH * 3], err[512];

        if (index < 0 || index >= MAX_FRAMES) return false;
        if (g_ed_images[index]) return true;
        if (!anim || !anim->dir[0] ||
            index >= anim->frames || !espcfg_frame_path(anim, index, esp, MAX_PATH)) {
                return false;
        }
        wchar_t *bmp = g_ed_frames[index];
        if (swprintf(bmp, MAX_PATH, L"%ls\\e%u_%d.bmp", g_preview_dir,
                     ++g_ed_bmp_seq, index) < 0 ||
            !animtools_esp_to_bmp_mirror(esp, bmp, g_ed_mirror, err, sizeof(err))) {
                return false;
        }
        w_to_u8_url(bmp, url, sizeof(url));
        g_ed_images[index] = url[0] ? ui_image_create(url) : NULL;
        if (!g_ed_images[index]) {
                DeleteFileW(bmp);
                return false;
        }
        return true;
}

static void ed_prepare_sa_frames(void)
{
        ed_release_sa_frames();
        ed_cache_sa_frame(ed_anim(g_ed_sa_anim), 0);
}

static void ed_update_progress(void)
{
        const anim_info_t *a = ed_anim(g_ed_sa_anim);
        if (!g_ed_progress || !a || a->frames <= 0) return;
        int count = a->frames < MAX_FRAMES ? a->frames : MAX_FRAMES;
        char text[48];
        snprintf(text, sizeof(text), "%d / %d", g_ed_play_frame + 1, count);
        ui_text_set_content(g_ed_frame_label, text);
        snprintf(text, sizeof(text), "%.2f%%", 100.0 * (g_ed_play_frame + 1) / count);
        st(g_ed_progress, "width", text);
}

static void on_ed_center(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w; (void)e; (void)arg;
        if (!ed_collect_fields(NULL, 0)) return;
        ed_sa_center();
        set_int_input(g_ed_in_x, g_ed_x);
        set_int_input(g_ed_in_y, g_ed_y);
        ed_update_canvas();
        ed_refresh_command(false);
}

static void on_ed_seek(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)arg;
        const anim_info_t *a = ed_anim(g_ed_sa_anim);
        if (!a || a->frames <= 0) return;
        int count = a->frames < MAX_FRAMES ? a->frames : MAX_FRAMES;
        int step = (int)(intptr_t)e->data;
        if (step) {
                int current = g_ed_seek >= 0 ? g_ed_seek : g_ed_play_frame;
                g_ed_seek = (current + step + count) % count;
        } else {
                float x;
                ui_widget_get_offset(w, NULL, &x, NULL);
                if (w->border_box.width <= 0) return;
                int frame = (int)((e->mouse.x - x) * count / w->border_box.width);
                g_ed_seek = frame < 0 ? 0 : frame >= count ? count - 1 : frame;
        }
        g_ed_playing = false;
        ui_text_set_content(g_ed_play_label, "继续");
        ui_text_set_content(g_ed_status, "正在定位动画帧…");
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
                ed_build_content();
        }
        if (!g_ed_open) return;
        if (g_ed_canvas && g_ed_preview_panel) {
                int width = 0, height = 0;
                app_window_get_client_size(&width, &height);
                int side = bound_size(width / 3, 180, 300);
                side = bound_size(side, 180, bound_size(height - 350, 180, 300));
                if (g_ed_canvas_side != side) {
                        char size[24];
                        g_ed_canvas_side = side;
                        ui_widget_resize(g_ed_canvas, side, side);
                        snprintf(size, sizeof(size), "%dpx", side + 26);
                        st(g_ed_preview_panel, "width", size);
                        if (!g_ed_playing || g_ed_kind == ED_K_SA) ed_update_canvas();
                }
        }
        if (g_ed_drag && !(GetAsyncKeyState(VK_LBUTTON) & 0x8000)) g_ed_drag = false;
        if (g_ed_command_dirty) {
                g_ed_command_dirty = false;
                if (ed_refresh_command(true) && (!g_ed_playing || g_ed_kind == ED_K_SA)) ed_update_canvas();
        }
        char buf[32];

        if (g_ed_seek >= 0 && g_ed_res) {
                if (!ed_cache_sa_frame(ed_anim(g_ed_sa_anim), g_ed_seek)) {
                        g_ed_seek = -1;
                        ui_text_set_content(g_ed_status, "无法读取动画帧。");
                        return;
                }
                if (g_ed_images[g_ed_seek]->state != UI_IMAGE_STATE_COMPLETE) return;
                if (ui_image_valid(g_ed_images[g_ed_seek])) {
                        g_ed_play_frame = g_ed_seek;
                        ed_update_canvas();
                        ed_update_progress();
                        ui_text_set_content(g_ed_status, "预览已暂停。");
                } else {
                        ui_text_set_content(g_ed_status, "动画帧解码失败。");
                }
                g_ed_seek = -1;
                return;
        }
        if (!g_ed_playing || g_ed_res == NULL) {
                return;
        }
        if (g_ed_kind == ED_K_SA) {
                const anim_info_t *a = ed_anim(g_ed_sa_anim);
                int t = a && a->t > 0 ? a->t : 100;

                if (!a || a->frames <= 0 || !g_ed_images[0]) return;
                int count = a->frames < MAX_FRAMES ? a->frames : MAX_FRAMES;
                int next = (g_ed_play_frame + 1) % count;
                if (!g_ed_play_last && !ui_image_valid(g_ed_images[0])) {
                        if (g_ed_images[0]->state != UI_IMAGE_STATE_COMPLETE) return;
                        next = 0;
                }
                if (!ed_cache_sa_frame(a, next) ||
                    (g_ed_images[next]->state == UI_IMAGE_STATE_COMPLETE &&
                     !ui_image_valid(g_ed_images[next]))) {
                        g_ed_playing = false;
                        ui_text_set_content(g_ed_play_label, "播放预览");
                        snprintf(buf, sizeof(buf), "帧 %d 加载失败", next);
                        ui_text_set_content(g_ed_status, buf);
                        ed_update_canvas();
                        return;
                }
                if (!g_ed_play_last) g_ed_play_last = timestamp;
                /* Keep the current background until LCUI has decoded its successor. */
                if (count == 1 || timestamp - g_ed_play_last < (uint64_t)t ||
                    !ui_image_valid(g_ed_images[next])) return;
                g_ed_play_last = timestamp;
                g_ed_play_frame = next;
                ed_update_progress();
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
                snprintf(buf, sizeof(buf), "%.1fpx", nx * (g_ed_canvas_side / 240.0f));
                st(g_ed_res, "left", buf);
                snprintf(buf, sizeof(buf), "%.1fpx", ny * (g_ed_canvas_side / 240.0f));
                st(g_ed_res, "top", buf);
                if (p >= 1.0f) {
                        if (g_ed_ml_repeat <= 0) {
                                g_ed_ml_play_start = timestamp;
                                g_ed_ml_play_x = g_ed_x;
                                g_ed_ml_play_y = g_ed_y;
                        } else {
                                g_ed_playing = false;
                                ui_text_set_content(g_ed_play_label, "播放预览");
                                ui_text_set_content(g_ed_status, "移动预览已结束。");
                        }
                }
        }
}

static void on_ed_play_preview(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)e;
        (void)arg;
        g_ed_seek = -1;
        if (g_ed_playing) {
                g_ed_playing = false;
                if (g_ed_kind == ED_K_SA) {
                        ui_text_set_content(g_ed_play_label, "继续");
                        ui_text_set_content(g_ed_status, "预览已暂停。");
                        return;
                }
                ed_update_canvas();
                ui_text_set_content(g_ed_play_label, "播放预览");
                ui_text_set_content(g_ed_status, "预览已停止。");
                return;
        }
        if (!ed_refresh_command(true)) return;
        if (g_ed_kind == ED_K_SA) {
                if (!g_ed_images[0]) ed_prepare_sa_frames();
                if (!g_ed_images[0]) {
                        ui_text_set_content(g_ed_status, "没有可预览的动画帧。");
                        return;
                }
                g_ed_playing = true;
                g_ed_play_last = 0;
                set_bg_image(g_ed_res, g_ed_frames[g_ed_play_frame]);
                st(g_ed_res, "background-size", "100% 100%");
                ui_text_set_content(g_ed_status,
                                    "动画预览中，点击进度条可定位。");
        } else if (g_ed_kind == ED_K_ML) {
                if (g_ed_ml_mov == 0) {
                        ui_text_set_content(g_ed_status,
                                            "可在进阶设置中开启移动效果。");
                        return;
                }
                g_ed_playing = true;
                g_ed_ml_play_start = 0;
                g_ed_ml_play_x = g_ed_x;
                g_ed_ml_play_y = g_ed_y;
                ui_text_set_content(g_ed_status,
                                    "移动预览中。");
        }
        if (g_ed_playing) ui_text_set_content(g_ed_play_label, g_ed_kind == ED_K_SA ? "暂停" : "停止预览");
}

static void ed_update_canvas(void)
{
        int w, h;
        float sc = g_ed_canvas_side / 240.0f;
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
                if (g_ed_images[g_ed_play_frame]) {
                        set_bg_image(g_ed_res, g_ed_frames[g_ed_play_frame]);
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
        if (g_ed_canvas == NULL || g_ed_kind == ED_K_SU ||
            e->mouse.button != UI_MOUSE_BUTTON_LEFT) {
                return;
        }
        ed_canvas_local(e, &lx, &ly);
        dev_x = lx * 240.0f / g_ed_canvas_side;
        dev_y = ly * 240.0f / g_ed_canvas_side;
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
        dev_x = lx * 240.0f / g_ed_canvas_side - g_ed_drag_dx;
        dev_y = ly * 240.0f / g_ed_canvas_side - g_ed_drag_dy;
        if (dev_x < 0) dev_x = 0;
        if (dev_x > 239) dev_x = 239;
        if (dev_y < 0) dev_y = 0;
        if (dev_y > 239) dev_y = 239;
        g_ed_x = (int)(dev_x + 0.5f);
        g_ed_y = (int)(dev_y + 0.5f);
        if (g_ed_in_x) set_int_input(g_ed_in_x, g_ed_x);
        if (g_ed_in_y) set_int_input(g_ed_in_y, g_ed_y);
        ed_update_canvas();
        ed_refresh_command(false);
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

        ui_widget_resize(canvas, g_ed_canvas_side, g_ed_canvas_side);
        st(canvas, "overflow", "hidden");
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

static void ed_cmd_sa(void)
{
        const anim_info_t *anim = ed_anim(g_ed_sa_anim);
        static const char *mirror[] = {"", "x", "y", "xy"};
        char frame[24];

        snprintf(frame, sizeof(frame), "%d", g_ed_finish_frame);
        snprintf(g_ed_cmd, sizeof(g_ed_cmd), "sa:%d,%d,%d,%s,%d,%s,%s%s",
                 anim->index, g_ed_x, g_ed_y, mirror[g_ed_mirror], g_ed_times,
                 g_ed_finish_mode == 1 ? frame : "",
                 g_ed_finish_mode == 2 ? frame : "", g_ed_back ? ",b" : "");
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
        const ui_info_t *item = espcfg_ui(g_ed_su_idx);
        if (g_ed_su_use_cfg) {
                snprintf(g_ed_cmd, sizeof(g_ed_cmd), "su:%d", item->index);
        } else {
                snprintf(g_ed_cmd, sizeof(g_ed_cmd), "su:%d,%d", item->index, g_ed_su_lv);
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
        static const char *names[] = {"esp", "ram", "rtc"};

        if (g_ed_cn_kind == 2) {
                snprintf(g_ed_cmd, sizeof(g_ed_cmd), "cn:rtc,%s", g_ed_rtc);
        } else {
                snprintf(g_ed_cmd, sizeof(g_ed_cmd), "cn:%s",
                         names[g_ed_cn_kind]);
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

static bool ed_valid_rtc(void)
{
        static const int min[] = {2000, 1, 1, 0, 0, 0};
        static const int max[] = {2099, 12, 31, 23, 59, 59};
        int v[6] = {0};
        const char *p = g_ed_rtc;
        for (int i = 0; i < 6; i++) {
                char *end;
                long number = strtol(p, &end, 10);
                if (end == p || number < min[i] || number > max[i]) return false;
                v[i] = (int)number;
                while (*end == ' ') end++;
                if (!*end && i >= 4) {
                        SYSTEMTIME time = {(WORD)v[0], (WORD)v[1], 0, (WORD)v[2],
                                           (WORD)v[3], (WORD)v[4], (WORD)v[5], 0};
                        FILETIME date;
                        return SystemTimeToFileTime(&time, &date) != 0;
                }
                if (*end != ',') return false;
                p = end + 1;
        }
        return false;
}

static bool ed_refresh_command(bool collect)
{
        char issue[160] = "";
        bool ok = !collect || ed_collect_fields(issue, sizeof(issue));

        g_ed_cmd[0] = '\0';
        if (ok) {
                switch (g_ed_kind) {
                case ED_K_SA: {
                        const anim_info_t *anim = ed_anim(g_ed_sa_anim);
                        if (!anim) {
                                snprintf(issue, sizeof(issue), "工作区没有动画。可先在动画助手导入。");
                        } else if (g_ed_finish_mode && g_ed_times == 0) {
                                snprintf(issue, sizeof(issue), "请将播放次数设为大于 0，再设置结束帧。");
                        } else {
                                ed_cmd_sa();
                        }
                        break;
                }
                case ED_K_ML:
                        if (g_ed_ml_kind == 2 && !g_ed_ml_src[0]) {
                                snprintf(issue, sizeof(issue), "请填写图片的资源路径。");
                        } else if (g_ed_ml_kind == 5 && !g_ed_ml_points[0]) {
                                snprintf(issue, sizeof(issue), "请填写折线的坐标点。");
                        } else if (g_ed_ml_ak == 1 && g_ed_ml_mov == 0) {
                                snprintf(issue, sizeof(issue), "请先设置移动，才能在移动结束后移除组件。");
                        } else {
                                ed_cmd_ml();
                        }
                        break;
                case ED_K_SU:
                        if (espcfg_ui(g_ed_su_idx)) ed_cmd_su();
                        else snprintf(issue, sizeof(issue), "工作区没有可显示的界面。");
                        break;
                case ED_K_RES: ed_cmd_res(); break;
                case ED_K_CN:
                        if (g_ed_cn_kind == 2 && !ed_valid_rtc()) {
                                snprintf(issue, sizeof(issue), "请输入有效日期和时间，格式为 年,月,日,时,分,秒。");
                        } else {
                                ed_cmd_cn();
                        }
                        break;
                default: ed_cmd_misc(); break;
                }
        }
        bool valid = g_ed_cmd[0] != '\0';
        char caption[120] = "指令预览";
        if (valid) {
                size_t bytes = strlen(g_ed_cmd);
                snprintf(caption, sizeof(caption), "指令预览 · %zu 字节%s", bytes,
                         bytes > 80 ? "（事件上限 80）" : "");
        }
        ui_text_set_content(g_ed_output_caption, caption);
        set_paint(g_ed_output, valid ? "fg-accent" : "fg-warning");
        ui_text_set_content(g_ed_output, valid ? g_ed_cmd : issue);
        return valid;
}

static void on_ed_sa_pick(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)arg;
        ed_collect_fields(NULL, 0);
        g_ed_sa_anim = (int)(intptr_t)e->data;
        const anim_info_t *anim = ed_anim(g_ed_sa_anim);
        if (anim && g_ed_finish_frame >= anim->frames) g_ed_finish_frame = 0;
        ed_sa_center();
        ed_prepare_sa_frames();
        ed_rebuild();
}

static void on_ed_sa_mirror(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)arg;
        ed_collect_fields(NULL, 0);
        g_ed_mirror = (int)(intptr_t)e->data;
        ed_prepare_sa_frames();
        ed_rebuild();
}

static void on_ed_sa_finish(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)arg;
        ed_collect_fields(NULL, 0);
        g_ed_finish_mode = (int)(intptr_t)e->data;
        if (g_ed_finish_mode && !g_ed_times) g_ed_times = 1;
        ed_rebuild();
}

static void on_ed_sa_back(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)e;
        (void)arg;
        ed_collect_fields(NULL, 0);
        g_ed_back = !g_ed_back;
        ed_rebuild();
}

static void on_ed_advanced(ui_widget_t *w, ui_event_t *e, void *arg)
{
        bool *open = e->data;
        (void)w;
        (void)arg;
        ed_collect_fields(NULL, 0);
        *open = !*open;
        ed_rebuild();
}

static void on_ed_ml_kind(ui_widget_t *w, ui_event_t *e, void *arg)
{
        int kind = (int)(intptr_t)e->data;
        static const int sizes[][2] = {{120, 32}, {100, 50}, {80, 80}, {100, 12},
                                       {64, 64}, {60, 34}, {80, 36}};
        (void)w;
        (void)arg;
        if (kind == g_ed_ml_kind) return;
        ed_collect_fields(NULL, 0);
        g_ed_ml_kind = kind;
        g_ed_ml_w = sizes[kind][0];
        g_ed_ml_h = sizes[kind][1];
        ed_rebuild();
}

static void on_ed_ml_choice(ui_widget_t *w, ui_event_t *e, void *arg)
{
        int value = (int)(intptr_t)e->data;
        (void)w;
        (void)arg;
        ed_collect_fields(NULL, 0);
        if (value < 10) g_ed_ml_lv = value;
        else if (value < 20) {
                g_ed_ml_mov = value - 10;
                if (g_ed_ml_mov == 0 && g_ed_ml_ak == 1) g_ed_ml_ak = 0;
        } else if (value < 30) g_ed_ml_ak = value - 20;
        else g_ed_ml_path = value - 30;
        ed_rebuild();
}

static void on_ed_su_pick(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)arg;
        g_ed_su_idx = (int)(intptr_t)e->data;
        ed_rebuild();
}

static void on_ed_su_choice(ui_widget_t *w, ui_event_t *e, void *arg)
{
        int value = (int)(intptr_t)e->data;
        (void)w;
        (void)arg;
        g_ed_su_use_cfg = value == 0;
        if (value) g_ed_su_lv = value - 1;
        ed_rebuild();
}

static void on_ed_res_mode(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)arg;
        ed_collect_fields(NULL, 0);
        g_ed_ul_mode = (int)(intptr_t)e->data;
        ed_rebuild();
}

static void on_ed_res_class(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)arg;
        ed_collect_fields(NULL, 0);
        g_ed_res_class = (int)(intptr_t)e->data;
        ed_rebuild();
}

static void on_ed_cn_kind(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)arg;
        ed_collect_fields(NULL, 0);
        g_ed_cn_kind = (int)(intptr_t)e->data;
        ed_rebuild();
}

static void ed_set_local_time(void)
{
        SYSTEMTIME now;
        GetLocalTime(&now);
        snprintf(g_ed_rtc, sizeof(g_ed_rtc), "%u,%02u,%02u,%02u,%02u,%02u",
                 now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond);
}

static void on_ed_local_time(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)e;
        (void)arg;
        ed_set_local_time();
        if (g_ed_in_rtc) ui_textinput_set_text(g_ed_in_rtc, g_ed_rtc);
}

static void on_ed_misc_kind(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)arg;
        ed_collect_fields(NULL, 0);
        g_ed_misc_kind = (int)(intptr_t)e->data;
        ed_rebuild();
}

static void ed_defaults(void)
{
        g_ed_sa_anim = 0;
        g_ed_x = g_ed_y = 0;
        g_ed_mirror = 0;
        g_ed_times = 0;
        g_ed_finish_mode = 0;
        g_ed_finish_frame = 0;
        g_ed_back = 0;
        if (espcfg_anim_count() > 0) ed_sa_center();
        ed_prepare_sa_frames();
        g_ed_position[ED_K_SA][0] = g_ed_x;
        g_ed_position[ED_K_SA][1] = g_ed_y;
        g_ed_position[ED_K_ML][0] = 0;
        g_ed_position[ED_K_ML][1] = 0;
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
        ed_set_local_time();
        g_ed_misc_kind = 0;
        g_ed_ev_num = 0;
}

static void ed_heading(ui_widget_t *parent, const char *title)
{
        ui_widget_t *label = make_text(title, "14px", "fg-title", 1);
        st(label, "margin-top", "10px");
        st(label, "flex-shrink", "0");
        ui_widget_append(parent, label);
}

static void ed_hint(ui_widget_t *parent, const char *text)
{
        ui_widget_t *label = make_text(text, "12px", "fg-muted", 0);
        make_wrap(label);
        st(label, "width", "100%");
        st(label, "margin-top", "5px");
        st(label, "flex-shrink", "0");
        ui_widget_append(parent, label);
}

static ui_widget_t *ed_form_row(ui_widget_t *parent)
{
        ui_widget_t *row = ed_row();
        st(row, "width", "100%");
        st(row, "flex-shrink", "0");
        ui_widget_append(parent, row);
        return row;
}

static ui_widget_t *ed_wrap_row(ui_widget_t *parent)
{
        ui_widget_t *row = ed_form_row(parent);
        st(row, "flex-wrap", "wrap");
        st(row, "align-items", "flex-start");
        st(row, "min-height", "31px");
        if (g_ed_choice_count < (int)(sizeof(g_ed_choice_rows) / sizeof(g_ed_choice_rows[0]))) {
                g_ed_choice_rows[g_ed_choice_count].row = row;
                g_ed_choice_rows[g_ed_choice_count++].height = 31;
        }
        return row;
}

static void ed_choices(ui_widget_t *parent, const char *const names[], int count,
                       int selected, int id, ui_event_handler_t handler)
{
        ui_widget_t *row = ed_wrap_row(parent);
        for (int i = 0; i < count; i++) {
                ui_widget_append(row, ed_choice(names[i], i == selected, handler,
                                                (void *)(intptr_t)(id + i)));
        }
}

static ui_widget_t *ed_preview_form(const char *title, const char *hint, bool playable)
{
        ui_widget_t *layout = theme_box("pp-row");
        st(layout, "width", "100%");
        st(layout, "align-items", "flex-start");
        st(layout, "flex-shrink", "0");
        ui_widget_append(g_ed_body, layout);

        ui_widget_t *preview = theme_box("pp-column");
        char size[24];
        snprintf(size, sizeof(size), "%dpx", g_ed_canvas_side + 26);
        st(preview, "width", size);
        g_ed_preview_panel = preview;
        st(preview, "flex-shrink", "0");
        st(preview, "padding", "12px");
        st(preview, "box-sizing", "border-box");
        st(preview, "border-radius", "10px");
        set_paint(preview, "edge-panel");
        set_paint(preview, "fill-raised");
        ui_widget_append(layout, preview);
        ui_widget_t *caption = make_text(title, "14px", "fg-title", 1);
        st(caption, "margin-bottom", "8px");
        ui_widget_append(preview, caption);
        ui_widget_append(preview, ed_make_canvas());

        if (playable) {
                ui_widget_t *row = ed_form_row(preview);
                ui_widget_t *play = ed_button("播放预览", on_ed_play_preview, NULL, 0);
                g_ed_play_label = ui_widget_get_child(play, 0);
                ui_widget_append(row, play);
                g_ed_coord = make_text("", "12px", "fg-muted", 0);
                st(g_ed_coord, "margin-left", "8px");
                ui_widget_append(row, g_ed_coord);
                if (g_ed_kind == ED_K_SA) {
                        row = ed_form_row(preview);
                        for (int step = -1; step <= 1; step += 2) {
                                ui_widget_t *btn = ed_button(step < 0 ? "上一帧" : "下一帧",
                                    on_ed_seek, (void *)(intptr_t)step, 0);
                                st(btn, "padding", "0 6px");
                                st(btn, "margin-right", "5px");
                                ui_widget_append(row, btn);
                        }
                        g_ed_frame_label = make_text("", "12px", "fg-muted", 0);
                        ui_widget_append(row, g_ed_frame_label);
                        ui_widget_t *track = theme_box("pp-row");
                        st(track, "height", "10px");
                        st(track, "margin-top", "8px");
                        set_paint(track, "fill-secondary");
                        ui_widget_on(track, "click", on_ed_seek, NULL);
                        ui_widget_append(preview, track);
                        g_ed_progress = theme_box("pp-row");
                        st(g_ed_progress, "height", "10px");
                        st(g_ed_progress, "pointer-events", "none");
                        set_paint(g_ed_progress, "fill-accent");
                        ui_widget_append(track, g_ed_progress);
                        ed_update_progress();
                }
        }
        ed_hint(preview, hint);

        ui_widget_t *form = theme_box("pp-column");
        ui_widget_add_class(form, "pp-fill");
        st(form, "min-width", "0px");
        st(form, "padding-left", "16px");
        ui_widget_append(layout, form);
        return form;
}

static void ed_advanced_toggle(ui_widget_t *form, bool *open, const char *title)
{
        ui_widget_t *row = ed_form_row(form);
        st(row, "margin-top", "12px");
        ui_widget_append(row, ed_button(*open ? "收起进阶设置" : title,
                                        on_ed_advanced, open, *open));
}

static void ed_build_sa(void)
{
        static const char *mirrors[] = {"原图", "水平翻转", "垂直翻转", "双向翻转"};
        static const char *finish[] = {"默认结束", "停在指定帧", "在指定帧清屏"};
        const int count = espcfg_anim_count();
        ui_widget_t *form = ed_preview_form("设备画面 · 240 x 240", "拖动画面可调整动画位置。", count > 0);

        ui_widget_append(ed_form_row(form), ed_button("读取设备动画", query_animations, NULL, 0));
        int extra = 0;
        for (int i = 0; i < ESPCFG_MAX_ANIMS; ++i)
                if (remote_anim[i].frames && espcfg_find_anim(i) < 0) ++extra;
        if (extra) ed_hint(form, "仅设备：可立即执行。预览和写配置前，请从 TF 卡复制 config.txt 和 anim 到本地 sdcard。");
        if (!count && !extra) {
                st(g_ed_res, "display", "none");
                ed_hint(form, "工作区还没有动画。请先在动画助手导入或加载已有配置。");
                return;
        }
        ui_widget_t *list = ed_wrap_row(form);
        for (int i = 0; i < 2 * ESPCFG_MAX_ANIMS; i++) {
                const anim_info_t *anim = ed_anim(i);
                bool remote = i >= ESPCFG_MAX_ANIMS;
                if (!anim || (remote && espcfg_find_anim(anim->index) >= 0)) continue;
                char label[96];
                snprintf(label, sizeof(label), "%s%d · %s", remote ? "仅设备 " : "", anim->index,
                         anim->name[0] ? anim->name : "未命名");
                ui_widget_t *choice = ed_choice(label, i == g_ed_sa_anim,
                                                on_ed_sa_pick, (void *)(intptr_t)i);
                if (!remote && g_anim_thumbnails[i].bitmap[0]) {
                        ui_widget_t *thumb = ui_create_widget(NULL);
                        ui_widget_add_class(thumb, "pp-resource-thumb");
                        st(thumb, "width", "22px");
                        st(thumb, "height", "22px");
                        set_bg_image(thumb, g_anim_thumbnails[i].bitmap);
                        ui_widget_prepend(choice, thumb);
                }
                ui_widget_append(list, choice);
        }

        ed_heading(form, "位置和播放次数");
        ui_widget_t *row = ed_form_row(form);
        g_ed_in_x = ed_number(row, "横向 X（px）", "100px", &g_ed_x, -32768, 32767);
        g_ed_in_y = ed_number(row, "纵向 Y（px）", "100px", &g_ed_y, -32768, 32767);
        ed_number(row, "次数（0 为循环）", "124px", &g_ed_times, 0, 100000);
        ui_widget_t *center = ed_button("居中", on_ed_center, NULL, 0);
        st(center, "padding", "0 8px");
        ui_widget_append(row, center);
        ed_heading(form, "方向");
        ed_choices(form, mirrors, 4, g_ed_mirror, 0, on_ed_sa_mirror);
        ed_advanced_toggle(form, &g_ed_sa_advanced, "进阶设置 · 结束方式、回报");
        if (!g_ed_sa_advanced) {
                ed_update_canvas();
                return;
        }

        ed_heading(form, "有限次数播完后的处理");
        ed_choices(form, finish, 3, g_ed_finish_mode, 0, on_ed_sa_finish);
        if (g_ed_finish_mode) {
                const anim_info_t *anim = ed_anim(g_ed_sa_anim);
                int last = anim && anim->frames > 0 ? anim->frames - 1 : 0;
                ed_number(ed_form_row(form), "下一轮帧号（从 0 起）", "150px",
                          &g_ed_finish_frame, 0, last);
        }
        row = ed_form_row(form);
        ui_widget_append(row, ed_choice(g_ed_back ? "完成时回报 · 已开启" : "完成时回报 · 未开启",
                                        g_ed_back, on_ed_sa_back, NULL));
        ed_hint(form, "触摸事件需要等动画播完再继续时，可以开启回报。");
        ed_update_canvas();
}

static void ed_build_ml(void)
{
        static const char *kinds[] = {"文本", "矩形", "图片", "进度条", "圆弧", "折线", "按钮"};
        static const char *layers[] = {"动画下方", "动画上方"};
        static const char *motion[] = {"不移动", "按偏移移动", "移动到坐标"};
        static const char *paths[] = {"匀速", "加速", "减速", "先加速后减速", "过冲", "弹跳", "阶跃"};
        static const char *removal[] = {"保留", "移动后移除", "定时移除"};
        ui_widget_t *form = ed_preview_form("设备画面 · 240 x 240",
                                            "拖动轮廓设置位置。组件预览为示意。", true);
        const int kind = g_ed_ml_kind;

        ed_heading(form, "组件类型");
        ed_choices(form, kinds, 7, kind, 0, on_ed_ml_kind);
        ui_widget_t *row = ed_form_row(form);
        ed_number(row, "组件编号", "84px", &g_ed_ml_num, 0, 31);
        g_ed_in_x = ed_number(row, "横向 X", "66px", &g_ed_x, -32768, 32767);
        g_ed_in_y = ed_number(row, "纵向 Y", "66px", &g_ed_y, -32768, 32767);
        ed_number(row, "宽度", "62px", &g_ed_ml_w, 1, 2047);
        ed_number(row, "高度", "62px", &g_ed_ml_h, 1, 2047);

        ed_heading(form, "内容与样式");
        if (kind == 0 || kind == 6) {
                ed_text(ed_form_row(form), "显示文字", "100%", g_ed_ml_text, sizeof(g_ed_ml_text));
        } else if (kind == 2) {
                ed_text(ed_form_row(form), "图片路径（相对于 SD 根目录）", "100%",
                        g_ed_ml_src, sizeof(g_ed_ml_src));
        } else if (kind == 5) {
                ed_text(ed_form_row(form), "折线坐标，例如 0,0;60,0;60,34", "100%",
                        g_ed_ml_points, sizeof(g_ed_ml_points));
        }
        if (kind != 2) {
                row = ed_form_row(form);
                if (kind == 0 || kind == 5 || kind == 6) {
                        ed_text(row, kind == 5 ? "线条颜色" : "文字颜色", "96px",
                                g_ed_ml_color, sizeof(g_ed_ml_color));
                }
                if (kind != 0 && kind != 5) {
                        ed_text(row, "背景颜色", "96px", g_ed_ml_bg, sizeof(g_ed_ml_bg));
                }
                if (kind == 0 || kind == 6) ed_number(row, "字号", "58px", &g_ed_ml_font, 1, 128);
                if (kind == 1 || kind == 6) ed_number(row, "圆角", "58px", &g_ed_ml_radius, 0, 240);
        }
        ed_advanced_toggle(form, &g_ed_ml_advanced, "进阶设置 · 图层、移动、移除");
        if (!g_ed_ml_advanced) {
                ed_update_canvas();
                return;
        }

        ed_heading(form, "图层");
        ed_choices(form, layers, 2, g_ed_ml_lv, 0, on_ed_ml_choice);
        ed_heading(form, "移动方式");
        ed_choices(form, motion, 3, g_ed_ml_mov, 10, on_ed_ml_choice);
        if (g_ed_ml_mov) {
                row = ed_form_row(form);
                ed_number(row, g_ed_ml_mov == 1 ? "X 偏移" : "目标 X", "84px",
                          &g_ed_ml_dx, -32768, 32767);
                ed_number(row, g_ed_ml_mov == 1 ? "Y 偏移" : "目标 Y", "84px",
                          &g_ed_ml_dy, -32768, 32767);
                ed_number(row, "耗时（ms）", "96px", &g_ed_ml_ms, 1, 600000);
                row = ed_form_row(form);
                ed_number(row, "延迟（ms）", "96px", &g_ed_ml_delay, 0, 600000);
                ed_number(row, "次数（0 为循环）", "124px", &g_ed_ml_repeat, 0, 100000);
                ed_heading(form, "速度变化");
                ed_choices(form, paths, 7, g_ed_ml_path, 30, on_ed_ml_choice);
        }
        ed_heading(form, "何时移除组件");
        ed_choices(form, removal, 3, g_ed_ml_ak, 20, on_ed_ml_choice);
        if (g_ed_ml_ak == 2) {
                ed_number(ed_form_row(form), "保留时长（ms）", "120px", &g_ed_ml_ak_ms, 1, 600000);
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
        pixel = (int)(g_ed_canvas_side * scale + 0.5f);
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
        set_canvas_image_240(g_ed_canvas, bmp, 240, 240);
        return 1;
}

static void ed_build_su(void)
{
        static const char *layers[] = {"按界面配置", "显示在动画下方", "显示在动画上方"};
        ui_widget_t *form = ed_preview_form("界面预览 · 240 x 240", "所选界面会显示在这里。", false);
        st(g_ed_res, "display", "none");
        ed_heading(form, "选择界面");
        const int count = espcfg_ui_count();
        if (!count) {
                ed_hint(form, "工作区没有界面。请先加载包含界面定义的配置。");
                return;
        }
        ui_widget_t *row = ed_wrap_row(form);
        for (int i = 0; i < count; i++) {
                const ui_info_t *item = espcfg_ui(i);
                char label[120];
                snprintf(label, sizeof(label), "%d · %s", item->index,
                         item->name[0] ? item->name : "未命名");
                ui_widget_append(row, ed_choice(label, i == g_ed_su_idx,
                                                on_ed_su_pick, (void *)(intptr_t)i));
        }
        ed_heading(form, "显示层级");
        ed_choices(form, layers, 3, g_ed_su_use_cfg ? 0 : g_ed_su_lv + 1, 0, on_ed_su_choice);
        if (!ed_su_render()) ed_hint(form, "无法渲染预览，请检查该界面的描述文件。");
}

static void on_ed_resource_pick(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)arg;
        g_ed_res_num = (int)(intptr_t)e->data;
        ed_rebuild();
}

static void ed_build_res(void)
{
        static const char *modes[] = {"提前加载", "卸载指定资源", "卸载全部资源", "保留指定资源"};
        static const char *details[] = {
                "把指定资源加载到内存，之后可更快显示。",
                "释放指定资源占用的内存。",
                "释放设备中已加载的资源。固件会处理常驻资源。",
                "保留指定资源，释放其他非常驻资源。",
        };
        static const char *types[] = {"动画", "图片", "界面"};
        static const int max_numbers[] = {15, 7, 7};

        ed_heading(g_ed_body, "要对资源做什么？");
        ed_choices(g_ed_body, modes, 4, g_ed_ul_mode, 0, on_ed_res_mode);
        ed_hint(g_ed_body, details[g_ed_ul_mode]);

        if (g_ed_ul_mode != 2) {
                ed_heading(g_ed_body, "资源类型");
                ed_choices(g_ed_body, types, 3, g_ed_res_class, 0, on_ed_res_class);
                if (g_ed_res_class != 1) {
                        int count = g_ed_res_class == 0 ? espcfg_anim_count() : espcfg_ui_count();
                        if (count > 0) {
                                ui_widget_t *row = ed_wrap_row(g_ed_body);
                                for (int i = 0; i < count; i++) {
                                        const anim_info_t *animation = g_ed_res_class == 0 ? espcfg_anim(i) : NULL;
                                        const ui_info_t *screen = animation ? NULL : espcfg_ui(i);
                                        int number = animation ? animation->index : screen->index;
                                        char name[100];
                                        snprintf(name, sizeof(name), "%d · %s", number,
                                                 animation ? animation->name : screen->name);
                                        ui_widget_append(row, ed_choice(name, number == g_ed_res_num,
                                                                        on_ed_resource_pick,
                                                                        (void *)(intptr_t)number));
                                }
                        }
                }
                ed_number(ed_form_row(g_ed_body), "配置中的资源编号", "150px",
                          &g_ed_res_num, 0, max_numbers[g_ed_res_class]);
        }
}

static void ed_build_cn(void)
{
        static const char *actions[] = {"检查连接", "查询内存", "设置设备时间"};
        static const char *details[] = {
                "询问设备是否在线，设备正常时回复 bk:esp。",
                "读取 ESP32 的 PSRAM 占用。",
                "设置设备内部时钟。设备显示时间的组件会使用这个时间。",
        };
        ed_heading(g_ed_body, "选择设备操作");
        ed_choices(g_ed_body, actions, 3, g_ed_cn_kind, 0, on_ed_cn_kind);
        ed_hint(g_ed_body, details[g_ed_cn_kind]);
        if (g_ed_cn_kind == 2) {
                g_ed_in_rtc = ed_text(ed_form_row(g_ed_body), "年,月,日,时,分,秒", "260px",
                                      g_ed_rtc, sizeof(g_ed_rtc));
                ui_widget_append(ed_form_row(g_ed_body),
                                 ed_button("填入电脑时间", on_ed_local_time, NULL, 0));
        }
}

static void on_ed_quick_event(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)arg;
        g_ed_ev_num = (int)(intptr_t)e->data;
        ed_rebuild();
}

static void ed_build_misc(void)
{
        static const char *actions[] = {
                "开启时钟刷新", "关闭时钟刷新", "停止动画", "列出设备动画",
                "重载配置", "查询帮助", "手动触发事件",
        };
        ed_heading(g_ed_body, "选择快捷操作");
        ed_choices(g_ed_body, actions, 7, g_ed_misc_kind, 0, on_ed_misc_kind);
        if (g_ed_misc_kind == 6) {
                ed_heading(g_ed_body, "要触发的事件");
                ui_widget_t *row = ed_wrap_row(g_ed_body);
                for (int i = 0; i < ESPCFG_EVENT_COUNT; i++) {
                        ui_widget_append(row, ed_choice(espcfg_event(i)->label, i == g_ed_ev_num,
                                                        on_ed_quick_event, (void *)(intptr_t)i));
                }
        }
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
                                     width, height);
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

static bool do_load(void)
{
        char msg[1024];

        if (!espcfg_load(g_sdcard, msg, sizeof(msg))) {
                g_load_attempted = true;
                ui_text_set_content(g_load_status, msg);
                set_paint(g_load_status, "fg-error");
                return false;
        }
        g_ready = true;
        complete_workspace_load(msg);
        clear_anim_frames();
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
        return true;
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
        clear_anim_frames();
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

        if ((resource_sync_active() && page != PAGE_DEVICE)) return;
        if (!nav_enabled(page)) {
                page = PAGE_LOAD;
        }
        if (page != g_active_page) {
                stop_playback();
                if (g_active_page == PAGE_UI) set_meter_open(false);
        }
        if (page != PAGE_MON) {
                mon_uninstall_key_hook();
                if (monrun_active()) {
                        monrun_stop();
                }
        }
        if (page != PAGE_MON && g_mon_log_open) {
                g_mon_log_open = false;
                st(g_mon_sim_popup, "display", "none");
        }
        for (i = 0; i < NAV_COUNT; i++) {
                if (g_pages[i]) {
                        st(g_pages[i], "display", i == page ? "flex" : "none");
                }
        }
        g_active_page = page;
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
                        g_event_sel = event_group_default();
                }
                event_update_target();
                for (i = 0; i < ESPCFG_EVENT_COUNT; ++i) apply_event_item_style(i);
                event_list_clamp_scroll();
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
        g_workspace_hero = hero;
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
        btn = make_action_button_ex("设备", "fill-hero-button", "fill-hero-hover",
                                    "fill-hero-press", "fg-white", on_nav_click,
                                    (void *)(intptr_t)PAGE_DEVICE, NULL);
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
                g_workspace_stats[i] = card;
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

static ui_widget_t *animation_controls(ui_widget_t *left)
{
        st(left, "justify-content", "center");
        ui_widget_t *controls = theme_box("pp-column");
        st(controls, "width", "100%");
        st(controls, "max-width", "560px");
        st(controls, "box-sizing", "border-box");
        st(controls, "padding", "12px");
        st(controls, "margin-top", "10px");
        st(controls, "border-radius", "10px");
        st(controls, "flex-shrink", "0");
        set_paint(controls, "edge-panel");
        set_paint(controls, "fill-chrome");
        ui_widget_append(left, controls);
        return controls;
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
        st(left, "height", "100%");

        ui_widget_t *controls = animation_controls(left);
        g_anim_controls = controls;
        g_anim_empty_action = make_action_button("去制作动画", on_tab_click,
                                                (void *)(intptr_t)1, NULL);
        st(g_anim_empty_action, "margin-top", "12px");
        st(g_anim_empty_action, "display", "none");
        ui_widget_append(left, g_anim_empty_action);

        row = theme_box("pp-row");
        ui_widget_append(controls, row);
        g_anim_label_value = make_text_input("", "auto", "动画名称");
        ui_widget_add_class(g_anim_label_value, "pp-fill");
        ui_widget_append(row, g_anim_label_value);
        ui_widget_t *save = make_action_button("保存", on_anim_save, NULL, NULL);
        st(save, "margin-left", "8px");
        ui_widget_append(row, save);
        ui_widget_t *remove = make_danger_button("移除", on_anim_delete, NULL);
        st(remove, "margin-left", "6px");
        ui_widget_append(row, remove);

        g_anim_size_value = make_text("", "12px", "fg-muted", 0);
        st(g_anim_size_value, "margin-top", "4px");
        ui_widget_append(controls, g_anim_size_value);

        row = theme_box("pp-row");
        st(row, "margin-top", "8px");
        ui_widget_append(controls, row);
        g_anim_play_btn = make_action_button_ex("本地播放", "fill-primary", "fill-primary-hover",
                                               "fill-primary-press", "fg-primary",
                                               on_anim_play, NULL, &g_anim_play_label);
        st(g_anim_play_btn, "min-width", "94px");
        ui_widget_append(row, g_anim_play_btn);
        ui_widget_t *interval_label = make_text("间隔", "13px", "fg-muted", 0);
        st(interval_label, "margin-left", "10px");
        ui_widget_append(row, interval_label);
        g_anim_interval_input = make_text_input("100", "58px", "间隔");
        st(g_anim_interval_input, "min-width", "0px");
        st(g_anim_interval_input, "margin-left", "6px");
        ui_widget_append(row, g_anim_interval_input);
        ui_widget_t *unit = make_text("ms", "12px", "fg-muted", 0);
        st(unit, "margin-left", "4px");
        ui_widget_append(row, unit);
        g_anim_frame_value = make_text("", "12px", "fg-subtle", 0);
        st(g_anim_frame_value, "margin-left", "8px");
        ui_widget_append(row, g_anim_frame_value);

        row = theme_box("pp-row");
        st(row, "margin-top", "8px");
        ui_widget_append(controls, row);
        ui_widget_t *device_play = make_action_button("播放到设备", on_device_play_anim, NULL, NULL);
        ui_widget_add_class(device_play, "pp-fill");
        st(device_play, "padding", "0px 6px");
        ui_widget_append(row, device_play);
        ui_widget_append(row, make_action_button("打开资源目录", on_open_workspace, NULL, NULL));

        g_anim_status = make_text("", "13px", "fg-muted", 0);
        make_wrap(g_anim_status);
        st(g_anim_status, "margin-top", "6px");
        ui_widget_append(controls, g_anim_status);

        right = ui_create_widget(NULL);
        g_resource_panels[0] = right;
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

        g_anim_search = make_text_input("", "100%", "按编号或名称搜索");
        st(g_anim_search, "margin-bottom", "8px");
        ui_widget_on(g_anim_search, "change", filter_anim_list, NULL);
        ui_widget_append(right, g_anim_search);
        content = make_scroll_box(right, &g_anim_list_scroll);
        ui_widget_on(g_anim_list_scroll.view, "mousewheel", on_scroll_box_wheel, &g_anim_list_scroll);
        for (i = 0; i < ESPCFG_MAX_ANIMS; i++) {
                ui_widget_t *item = theme_box("pp-row");
                ui_widget_add_class(item, "pp-resource-row");
                void *data = (void *)(intptr_t)i;
                ui_widget_t *thumb = ui_create_widget(NULL);
                ui_widget_add_class(thumb, "pp-resource-thumb");
                ui_widget_append(item, thumb);
                ui_widget_t *label = make_text("", "13px", "fg-body", 0);
                ui_widget_add_class(label, "pp-fill");
                st(label, "white-space", "nowrap");
                st(label, "pointer-events", "none");
                ui_widget_append(item, label);
                ui_widget_on(item, "click", on_anim_item_click, data);
                ui_widget_on(item, "mouseover", on_anim_item_over, data);
                ui_widget_on(item, "mouseout", on_anim_item_out, data);
                st(item, "display", "none");
                ui_widget_append(content, item);
                g_anim_items[i] = item;
                g_anim_thumb_widgets[i] = thumb;
                g_anim_item_labels[i] = label;
        }
        g_anim_list_empty = make_text("暂无动画", "14px", "fg-subtle", 0);
        st(g_anim_list_empty, "display", "none");
        ui_widget_append(content, g_anim_list_empty);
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
        g_make_canvas = make_preview_canvas("导入 GIF 或图片序列");
        st(g_make_canvas, "width", "264px");
        st(g_make_canvas, "height", "264px");
        ui_widget_append(left, g_make_canvas);
        ui_widget_on(g_make_canvas, "mousedown", on_make_canvas_down, NULL);
        st(left, "height", "100%");

        ui_widget_t *controls = animation_controls(left);
        row = theme_box("pp-row");
        ui_widget_append(controls, row);
        g_make_name_input = make_text_input("", "auto", "动画名称");
        ui_widget_add_class(g_make_name_input, "pp-fill");
        ui_widget_append(row, g_make_name_input);
        ui_widget_t *interval = make_text("间隔", "13px", "fg-muted", 0);
        st(interval, "margin-left", "10px");
        ui_widget_append(row, interval);
        g_make_interval_input = make_text_input("100", "58px", "ms");
        st(g_make_interval_input, "min-width", "0px");
        st(g_make_interval_input, "margin-left", "6px");
        ui_widget_append(row, g_make_interval_input);
        ui_widget_t *unit = make_text("ms", "12px", "fg-muted", 0);
        st(unit, "margin-left", "4px");
        ui_widget_append(row, unit);

        row = theme_box("pp-row");
        st(row, "width", "100%");
        st(row, "margin-top", "8px");
        st(row, "flex-shrink", "0");
        ui_widget_append(controls, row);
        g_make_play_btn = make_action_button_ex("本地播放", "fill-primary", "fill-primary-hover",
                                               "fill-primary-press", "fg-primary",
                                               on_make_play, NULL, &g_make_play_label);
        st(g_make_play_btn, "min-width", "94px");
        ui_widget_append(row, g_make_play_btn);
        ui_widget_t *clear = make_danger_button("清除", on_make_clear, NULL);
        st(clear, "margin-left", "6px");
        ui_widget_append(row, clear);
        g_make_size_value = make_text("—", "12px", "fg-muted", 0);
        st(g_make_size_value, "margin-left", "10px");
        ui_widget_append(row, g_make_size_value);
        g_make_frames_value = make_text("0", "12px", "fg-muted", 0);
        st(g_make_frames_value, "margin-left", "8px");
        ui_widget_append(row, g_make_frames_value);
        ui_widget_append(row, make_text(" 帧", "12px", "fg-muted", 0));

        right = ui_create_widget(NULL);
        g_resource_panels[1] = right;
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

        ui_widget_t *settings = make_scroll_box(right, &g_make_settings_scroll);
        ui_widget_on(g_make_settings_scroll.view, "mousewheel", on_scroll_box_wheel,
                     &g_make_settings_scroll);
        title = make_text("导入素材", "16px", "fg-title", 1);
        st(title, "margin-bottom", "8px");
        ui_widget_append(settings, title);
        ui_widget_append(settings, make_action_button_ex("导入 GIF", "fill-primary",
            "fill-primary-hover", "fill-primary-press", "fg-primary",
            on_make_import_asset, (void *)(intptr_t)1, NULL));
        ui_widget_t *sequence = make_action_button("导入图片序列", on_make_import_asset, NULL, NULL);
        st(sequence, "margin-top", "6px");
        ui_widget_append(settings, sequence);

        title = make_text("移动与裁剪", "16px", "fg-title", 1);
        st(title, "margin-top", "16px");
        st(title, "margin-bottom", "8px");
        ui_widget_append(settings, title);
        const char *labels[] = {"水平偏移 X", "垂直偏移 Y", "缩放比例 (%)", "画幅宽 (px)", "画幅高 (px)"};
        const char *defaults[] = {"0", "0", "100", "240", "240"};
        row = NULL;
        for (int i = 0; i < 5; ++i) {
                if (i != FRAME_Y && i != FRAME_H) {
                        row = theme_box("pp-row");
                        st(row, "margin-bottom", "8px");
                        ui_widget_append(settings, row);
                }
                ui_widget_t *field = theme_box("pp-column");
                ui_widget_add_class(field, "pp-fill");
                if (i == FRAME_Y || i == FRAME_H) st(field, "margin-left", "8px");
                ui_widget_append(row, field);
                ui_widget_t *label = make_text(labels[i], "12px", "fg-muted", 0);
                st(label, "margin-bottom", "4px");
                ui_widget_append(field, label);
                g_make_frame_inputs[i] = make_text_input(defaults[i], "100%", "");
                st(g_make_frame_inputs[i], "min-width", "0px");
                ui_widget_append(field, g_make_frame_inputs[i]);
        }

        row = theme_box("pp-row");
        ui_widget_append(settings, row);
        const char *actions[] = {"应用", "适配", "还原"};
        ui_event_handler_t handlers[] = {on_make_apply, on_make_fit_frame, on_make_reset_frame};
        for (int i = 0; i < 3; ++i) {
                ui_widget_t *btn = make_action_button(actions[i], handlers[i], NULL, NULL);
                ui_widget_add_class(btn, "pp-fill");
                st(btn, "padding", "0px 4px");
                if (i) st(btn, "margin-left", "6px");
                ui_widget_append(row, btn);
        }

        hint = make_text("拖动画布调整位置，画幅外裁去，留白保持透明。", "12px", "fg-muted", 0);
        make_wrap(hint);
        st(hint, "margin-top", "8px");
        ui_widget_append(settings, hint);

        ui_widget_t *output = theme_box("pp-column");
        set_paint(output, "top-divider");
        st(output, "flex-shrink", "0");
        st(output, "padding-top", "8px");
        ui_widget_append(right, output);
        ui_widget_append(output, make_action_button_ex("导出到工作区", "fill-primary",
            "fill-primary-hover", "fill-primary-press", "fg-primary", on_make_export, NULL, NULL));
        ui_widget_append(output, make_action_button("打开资源目录", on_open_workspace, NULL, NULL));
        g_make_status = make_text("", "12px", "fg-muted", 0);
        make_wrap(g_make_status);
        st(g_make_status, "margin-top", "6px");
        ui_widget_append(output, g_make_status);
}

static void on_ui_edit_source(ui_widget_t *w, ui_event_t *e, void *arg)
{
        const ui_info_t *ui = espcfg_ui(g_ui_sel);
        wchar_t path[MAX_PATH];

        if (!ui || !ui->dir[0] || !espcfg_ui_file_path(ui, path, MAX_PATH)) {
                ui_text_set_content(g_ui_status, "请选择带描述文件的界面。");
                return;
        }
        if ((INT_PTR)ShellExecuteW(app_window_hwnd(), L"open", path,
                                    NULL, NULL, SW_SHOWNORMAL) <= 32) {
                ui_text_set_content(g_ui_status, "无法打开描述文件，请检查文件关联。");
                return;
        }
        ui_text_set_content(g_ui_status, "保存描述文件后，点击重载查看效果。");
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

        row = theme_box("pp-row");
        st(row, "margin-top", "12px");
        st(row, "width", "100%");
        st(row, "height", "24px");
        st(row, "flex-shrink", "0");
        st(row, "overflow", "hidden");
        g_ui_name_value = make_text("—", "14px", "fg-title", 1);
        st(g_ui_name_value, "margin-right", "10px");
        st(g_ui_name_value, "max-width", "35%");
        ui_widget_append(row, g_ui_name_value);
        g_ui_file_value = make_text("", "12px", "fg-muted", 0);
        ui_widget_add_class(g_ui_file_value, "pp-fill");
        st(g_ui_file_value, "white-space", "nowrap");
        ui_widget_append(row, g_ui_file_value);
        ui_widget_append(left, row);

        row = theme_box("pp-row");
        st(row, "width", "100%");
        st(row, "margin-top", "8px");
        st(row, "justify-content", "center");
        st(row, "flex-shrink", "0");
        ui_widget_t *controls[] = {
                make_action_button("重载", on_ui_reset, NULL, NULL),
                make_action_button("编辑文件", on_ui_edit_source, NULL, NULL),
                make_action_button("仪表设置", on_meter_toggle, NULL, &g_meter_toggle_label),
                make_action_button("切换图层", on_ui_layer, NULL, &g_ui_layer_label),
                make_danger_button("移除", on_ui_delete, NULL),
        };
        for (int i = 0; i < 5; i++) {
                st(controls[i], "height", "32px");
                st(controls[i], "padding", "0px 6px");
                if (i > 0) st(controls[i], "margin-left", "6px");
                ui_widget_append(row, controls[i]);
        }
        ui_widget_append(left, row);

        g_ui_status = make_text("", "13px", "fg-body", 0);
        make_wrap(g_ui_status);
        st(g_ui_status, "width", "95%");
        st(g_ui_status, "min-height", "32px");
        st(g_ui_status, "margin-top", "6px");
        st(g_ui_status, "flex-shrink", "0");
        ui_widget_append(left, g_ui_status);

        right = ui_create_widget(NULL);
        g_resource_panels[2] = right;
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

        content = make_scroll_box(right, &g_ui_list_scroll);
        ui_widget_on(g_ui_list_scroll.view, "mousewheel", on_scroll_box_wheel, &g_ui_list_scroll);
        for (i = 0; i < ESPCFG_MAX_UIS; i++) {
                ui_widget_t *item = theme_box("pp-row");
                ui_widget_add_class(item, "pp-resource-row");
                void *data = (void *)(intptr_t)i;
                ui_widget_t *label = make_text("", "13px", "fg-body", 0);
                st(label, "pointer-events", "none");
                st(label, "white-space", "nowrap");
                ui_widget_add_class(label, "pp-fill");
                ui_widget_append(item, label);
                ui_widget_on(item, "click", on_ui_item_click, data);
                ui_widget_on(item, "mouseover", on_ui_item_over, data);
                ui_widget_on(item, "mouseout", on_ui_item_out, data);
                st(item, "display", "none");
                ui_widget_append(content, item);
                g_ui_items[i] = item;
                g_ui_item_labels[i] = label;
        }
        build_meter_panel(right);
}

static void build_editor_page(void)
{
        g_ed_win = theme_box("pp-column");
        st(g_ed_win, "position", "absolute");
        st(g_ed_win, "left", "0px");
        st(g_ed_win, "top", "0px");
        st(g_ed_win, "width", "100%");
        st(g_ed_win, "height", "100%");
        st(g_ed_win, "z-index", "5");
        set_paint(g_ed_win, "fill-surface");
        ui_widget_append(g_frame, g_ed_win);
        ed_build_chrome();
        st(g_ed_win, "display", "none");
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

                ui_widget_t *bar = theme_box("pp-row");
                st(bar, "margin-bottom", "12px");
                st(bar, "flex-shrink", "0");
                ui_widget_append(page, bar);
                ui_widget_append(bar, heading);
                g_event_transfer = make_text("", "12px", "fg-muted", 0);
                ui_widget_add_class(g_event_transfer, "pp-fill");
                st(g_event_transfer, "margin-left", "12px");
                make_wrap(g_event_transfer);
                ui_widget_append(bar, g_event_transfer);
                ui_widget_t *reload = ed_button("重新加载", on_event_reload, NULL, 0);
                st(reload, "padding", "0 12px");
                st(reload, "margin-left", "8px");
                ui_widget_append(bar, reload);
                ui_widget_t *read_cfg = ed_button("读取设备配置", on_read_config, NULL, 0);
                st(read_cfg, "margin-left", "8px");
                ui_widget_append(bar, read_cfg);
                ui_widget_t *save = ed_button("保存到本地", on_event_save, NULL, 0);
                st(save, "padding", "0 12px");
                st(save, "margin-left", "8px");
                ui_widget_append(bar, save);
                ui_widget_t *send = ed_button("保存并发送配置", on_event_send, NULL, 1);
                st(send, "margin-left", "8px");
                ui_widget_append(bar, send);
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
        st(left, "width", "44%");
        st(left, "min-width", "312px");
        st(left, "max-width", "610px");
        st(left, "height", "100%");
        st(left, "flex-shrink", "0");
        ui_widget_append(body, left);

        style_preview_panel(left);
        st(left, "justify-content", "center");
        ui_widget_t *preview_bar = theme_box("pp-row");
        st(preview_bar, "width", "100%");
        st(preview_bar, "margin-bottom", "10px");
        st(preview_bar, "flex-shrink", "0");
        ui_widget_t *preview_title = make_text("本地模拟", "16px", "fg-title", 1);
        ui_widget_add_class(preview_title, "pp-fill");
        ui_widget_append(preview_bar, preview_title);
        ui_widget_append(preview_bar, make_action_button(
            "开始模拟", on_event_play, NULL, &g_event_play_label));
        ui_widget_append(left, preview_bar);
        g_event_canvas = make_preview_canvas("选择事件后开始模拟");
        ui_widget_append(left, g_event_canvas);
        pinrow = ui_create_widget(NULL);
        st(pinrow, "display", "flex");
        st(pinrow, "flex-direction", "row");
        st(pinrow, "width", "100%");
        st(pinrow, "margin-top", "10px");
        st(pinrow, "flex-shrink", "0");
        ui_widget_append(left, pinrow);
        for (pin = 0; pin < 3; pin++) {
                ui_widget_t *b = ui_create_widget(NULL);
                ui_widget_t *pl = make_text(pin_names[pin], "15px",
                                            "fg-title", 0);

                ui_widget_add_class(b, "pp-fill");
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
            "开始模拟后，按住和松开按键可预览触摸动作。",
            "13px", "fg-body", 0);
        make_wrap(g_event_status);
        st(g_event_status, "word-break", "break-all");
        st(g_event_status, "width", "100%");
        st(g_event_status, "min-height", "38px");
        st(g_event_status, "margin-top", "10px");
        st(g_event_status, "flex-shrink", "0");
        ui_widget_append(left, g_event_status);

        event_apply_pin_state();

        right = ui_create_widget(NULL);
        st(right, "display", "flex");
        st(right, "flex-direction", "column");
        st(right, "flex-grow", "1");
        st(right, "flex-basis", "0");
        st(right, "min-width", "0");
        st(right, "min-height", "0");
        st(right, "padding", "12px");
        st(right, "box-sizing", "border-box");
        st(right, "border-radius", "12px");
        set_paint(right, "fill-surface");
        set_paint(right, "edge-panel");
        ui_widget_append(body, right);

        static const char *groups[] = {"全部", "开机", "左键", "中键", "右键"};
        ui_widget_t *filters = theme_box("pp-row");
        st(filters, "padding", "3px");
        st(filters, "border-radius", "9px");
        st(filters, "margin-bottom", "12px");
        st(filters, "flex-shrink", "0");
        set_paint(filters, "fill-chrome");
        ui_widget_append(right, filters);
        for (int i = 0; i < 5; ++i) {
                ui_widget_t *tab = theme_box("pp-row");
                g_event_filters[i] = tab;
                ui_widget_add_class(tab, "pp-fill");
                st(tab, "justify-content", "center");
                st(tab, "height", "32px");
                st(tab, "border-radius", "7px");
                set_paint(tab, i ? "fill-chrome" : "fill-secondary-press");
                ui_widget_t *label = make_text(groups[i], "13px", i ? "fg-muted" : "fg-title", 1);
                st(label, "pointer-events", "none");
                ui_widget_append(tab, label);
                ui_widget_on(tab, "click", on_event_filter, (void *)(intptr_t)i);
                ui_widget_append(filters, tab);
        }

        ui_widget_t *tools = theme_box("pp-row");
        st(tools, "flex-shrink", "0");
        ui_widget_append(right, tools);
        title = make_text("", "14px", "fg-title", 1);
        g_event_target = title;
        ui_widget_add_class(title, "pp-fill");
        ui_widget_append(tools, title);
        ui_widget_t *edit = ed_button("编辑指令", on_event_editor_open, NULL, 0);
        st(edit, "padding", "0 8px");
        ui_widget_append(tools, edit);
        ui_widget_t *test = ed_button("设备测试", on_event_test, NULL, 0);
        st(test, "padding", "0 8px");
        st(test, "margin-left", "6px");
        ui_widget_append(tools, test);
        g_event_hint = hint = make_text("设备测试使用卡上已生效的指令。", "12px", "fg-muted", 0);
        st(hint, "width", "100%");
        st(hint, "margin-top", "6px");
        ui_widget_append(right, hint);

        list = ui_create_widget(NULL);
        st(list, "display", "flex");
        st(list, "flex-direction", "column");
        st(list, "flex-grow", "1");
        st(list, "flex-basis", "0");
        st(list, "min-height", "0");
        st(list, "margin-top", "8px");
        st(list, "box-sizing", "border-box");
        st(list, "position", "relative");
        st(list, "overflow", "hidden");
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

        /* 显示顺序：每个键按 按下(D)、抬起(U)、接续(B)、收尾(O) 排列 */
        {
                static const int order[ESPCFG_EVENT_COUNT] = {
                        12,          /* 开机动作 */
                        1, 0, 2, 3,  /* 左键 D U B O */
                        5, 4, 6, 7,  /* 中键 D U B O */
                        9, 8, 10, 11,/* 右键 D U B O */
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
                        st(wrap, "margin-bottom", k % 4 == 0 ? "8px" : "3px");
                        ui_widget_append(list_content, wrap);

                st(header, "height", "38px");
                st(header, "padding", "0 12px");
                st(header, "box-sizing", "border-box");
                st(header, "display", "flex");
                st(header, "align-items", "center");
                st(header, "border-radius", "6px");
                set_paint(header, "fill-raised");
                set_paint(header, "edge-panel");
                label = make_text("", "13px", "fg-title", 1);
                st(label, "pointer-events", "none");
                ui_widget_add_class(label, "pp-fill");
                ui_widget_append(header, label);
                g_event_counts[i] = make_text("", "12px", "fg-muted", 0);
                st(g_event_counts[i], "pointer-events", "none");
                ui_widget_append(header, g_event_counts[i]);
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
        if (resource_sync_active()) {
                strcpy(detail, "ESP32 同步中");
        } else if (open) {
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
                show_pending(CHECK_SERIAL, "未连接", "可在「设备」页连接 ESP32。");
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
        ui_text_set_content(node->status_label,
                            !p->api_ready || p->config_error[0] ? "!" :
                            p->enabled ? "●" : "○");
        set_paint(node->status_label, !p->api_ready || p->config_error[0] ? "fg-error" :
                  p->enabled ? (node->kind == 0 ? "fg-accent" : "fg-warning") : "fg-subtle");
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
        g_mon_scene_picker = false;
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
                float x1 = m->x + m->w - 10 - g_mon_pan_x;
                float y1 = m->y + MON_M_OUT_Y - g_mon_pan_y;
                float x2 = r->x + 10 - g_mon_pan_x;
                float y2 = r->y + MON_R_FIRST_Y + wire->in_row * MON_R_ROW_H - g_mon_pan_y;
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
                mon_set_rect(wire->h1, fminf(x1, mid), y1 - 1, fabsf(mid - x1), 2);
                mon_set_rect(wire->v, mid - 1, top, 2, height);
                mon_set_rect(wire->h2, fminf(mid, x2), y2 - 1, fabsf(x2 - mid), 2);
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

        mon_set_px(node->node, "left", node->x - g_mon_pan_x);
        mon_set_px(node->node, "top", node->y - g_mon_pan_y);
}

static void mon_clamp_graph_pan(void)
{
        if (!g_mon_graph) return;
        float width = g_mon_graph->content_box.width;
        float height = g_mon_graph->content_box.height;
        if (width <= 0 || height <= 0) return;
        float extent_x = 0, extent_y = 0;
        for (int i = 0; i < g_mon_node_count; i++) {
                mon_node_ui *node = &g_mon_nodes[i];
                extent_x = fmaxf(extent_x, node->x + node->w + 12);
                extent_y = fmaxf(extent_y, node->y + node->h + 28);
        }
        g_mon_pan_x = fminf(fmaxf(0, g_mon_pan_x), fmaxf(0, extent_x - width));
        g_mon_pan_y = fminf(fmaxf(0, g_mon_pan_y), fmaxf(0, extent_y - height));
        for (int i = 0; i < g_mon_node_count; i++) mon_apply_node_pos(i);
        mon_update_wire_geometry();
}

static void on_mon_graph_wheel(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)arg;
        if (g_mon_drag >= 0) return;
        if (GetKeyState(VK_SHIFT) < 0) g_mon_pan_x -= e->wheel.delta_y / 3.0f;
        else g_mon_pan_y -= e->wheel.delta_y / 3.0f;
        g_mon_pan_x -= e->wheel.delta_x / 3.0f;
        mon_clamp_graph_pan();
        e->cancel_bubble = true;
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
        float scale = app_window_dpi() / 96.0f;
        *lx = (float)pt.x / scale - ox + g_mon_pan_x;
        *ly = (float)pt.y / scale - oy + g_mon_pan_y;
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
                LONG head = g_mon_key_head;
                if (head - g_mon_key_tail < 256) {
                        mon_key_ev *ev = &g_mon_key_ring[head & 255];
                        ev->vk = k->vkCode;
                        ev->len = len;
                        memset(ev->text, 0, sizeof(ev->text));
                        if (len > 0) {
                                ev->text[0] = text[0];
                        }
                        InterlockedIncrement(&g_mon_key_head);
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

        if (g_mon_log_open && g_mon_log_scroll_pending) {
                g_mon_log_scroll_pending = false;
                scroll_box_move(&g_mon_log_scroll, g_mon_log_follow);
        }
        if (!monrun_active()) {
                if (g_mon_key_hook) {
                        mon_uninstall_key_hook();
                }
                return;
        }
        mon_drain_keys();
        monrun_poll();
        now = GetTickCount64();
        if (g_mon_log_open && g_mon_log_follow && now - g_mon_log_last_update >= 250) {
                g_mon_log_last_update = now;
                mon_log_refresh(false);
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

static void on_mon_graph_click(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)arg;
        if (e->target != g_mon_graph && e->target != g_mon_nodes_layer) return;
        if (g_mon_sel_kind < 0 && !g_mon_wire_sel[0] && g_mon_out_selected < 0) return;
        g_mon_out_selected = -1;
        mon_select_node(-1);
}

/* ---------- 节点/端口点击 ---------- */

static void on_mon_node_click(ui_widget_t *w, ui_event_t *e, void *arg)
{
        int index = (int)(intptr_t)e->data;
        mon_node_ui *node;

        (void)w;
        (void)arg;
        e->cancel_bubble = true;
        if (index < 0 || index >= g_mon_node_count) return;
        node = &g_mon_nodes[index];
        if (g_mon_sel_kind != node->kind || g_mon_sel_index != node->index) {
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

static void on_mon_apply_settings(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)e;
        (void)arg;
        if (!g_mon_loaded) {
                mon_set_status("配置尚未加载。");
                return;
        }
        int old_interval = g_moncfg.analysis_interval_ms;
        int old_probability = g_moncfg.min_probability;
        int interval = old_interval, probability = old_probability;
        if ((g_mon_interval_input &&
             !read_int_range(g_mon_interval_input, 500, 600000, &interval)) ||
            (g_mon_minprob_input &&
             !read_int_range(g_mon_minprob_input, 1, 100, &probability))) {
                mon_set_status("分析周期须为 500–600000 ms，最低概率须为 1–100。");
                return;
        }
        if (!g_mon_interval_input && g_mon_settings_draft) {
                wchar_t pending_interval[64], pending_probability[64];
                MultiByteToWideChar(CP_UTF8, 0, g_mon_interval_draft, -1, pending_interval, 64);
                MultiByteToWideChar(CP_UTF8, 0, g_mon_probability_draft, -1, pending_probability, 64);
                if (!parse_int_range(pending_interval, 500, 600000, &interval) ||
                    !parse_int_range(pending_probability, 1, 100, &probability)) {
                        mon_set_status("分析周期须为 500–600000 ms，最低概率须为 1–100。");
                        return;
                }
        }
        moncfg_plugin *monitor = NULL;
        int old_cooldown = 0, cooldown = 0;
        if (g_mon_cooldown_input && g_mon_sel_kind == 0 && g_mon_sel_index >= 0 &&
            g_mon_sel_index < g_moncfg.monitor_count) {
                if (!read_int_range(g_mon_cooldown_input, 0, 600000, &cooldown)) {
                        mon_set_status("冷却时间须为 0–600000 ms。");
                        return;
                }
                monitor = &g_moncfg.monitors[g_mon_sel_index];
                old_cooldown = monitor->cooldown_ms;
                monitor->cooldown_ms = cooldown;
        }
        g_moncfg.analysis_interval_ms = interval;
        g_moncfg.min_probability = probability;
        if (!moncfg_save(&g_moncfg)) {
                g_moncfg.analysis_interval_ms = old_interval;
                g_moncfg.min_probability = old_probability;
                if (monitor) monitor->cooldown_ms = old_cooldown;
                mon_set_status("保存失败，请检查 config.json 是否可写。");
                return;
        }
        g_mon_dirty = 0;
        mon_set_status("设置已保存。分析周期 %d ms，最低概率 %d。", interval, probability);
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

static bool log_prefix(const char *line, const char *prefix)
{
        return strncmp(line, prefix, strlen(prefix)) == 0;
}

static int log_class(const char *msg, const char **label, const char **color)
{
        if (log_prefix(msg, "[错误]") || log_prefix(msg, "[警告]") ||
            log_prefix(msg, "[ESP] E (") || log_prefix(msg, "[ESP] W (") ||
            (log_prefix(msg, "[行为]") && strstr(msg, "超时"))) {
                *label = "问题";
                *color = "fg-warning";
                return MON_LOG_ISSUES;
        }
        if (log_prefix(msg, "[ESP]")) {
                *label = "接收";
                *color = "fg-success";
                return MON_LOG_SERIAL;
        }
        if (log_prefix(msg, "[串口]")) {
                *label = "发送";
                *color = "fg-accent";
                return MON_LOG_SERIAL;
        }
        if (log_prefix(msg, "[插件]") || log_prefix(msg, "[加载]") ||
            log_prefix(msg, "[卸载]") || log_prefix(msg, "[启用]") ||
            log_prefix(msg, "[运行]")) {
                *label = "插件";
                *color = "fg-accent";
                return MON_LOG_PLUGIN;
        }
        *label = log_prefix(msg, "[分析]") ? "分析" : "流程";
        *color = "fg-muted";
        return MON_LOG_ALL;
}

static void mon_log_add_row(const char *time, const char *tag, const char *color,
                            const char *message)
{
        ui_widget_t *row = theme_box("pp-row");
        st(row, "width", "100%");
        st(row, "flex-shrink", "0");
        st(row, "align-items", "flex-start");
        st(row, "padding", "7px 6px");
        set_paint(row, "bottom-divider");

        ui_widget_t *stamp = make_text(time, "12px", "fg-subtle", 0);
        st(stamp, "width", "94px");
        st(stamp, "flex-shrink", "0");
        ui_widget_append(row, stamp);
        ui_widget_t *badge = make_text(tag, "12px", color, 1);
        st(badge, "width", "46px");
        st(badge, "flex-shrink", "0");
        ui_widget_append(row, badge);
        ui_widget_t *body = make_text(message, "13px", "fg-title", 0);
        ui_widget_add_class(body, "pp-fill");
        make_wrap(body);
        ui_widget_append(row, body);
        ui_widget_append(g_mon_log_scroll.content, row);
}

static void mon_log_refresh(bool force)
{
        if (!g_mon_log_open) return;
        if (g_mon_log_follow) {
                const char *source = g_mon_log_runtime ? monrun_log() : g_mon_sim_text;
                if (!force && strcmp(source, g_mon_log_snapshot) == 0) return;
                snprintf(g_mon_log_snapshot, sizeof(g_mon_log_snapshot), "%s", source);
        }
        ui_widget_empty(g_mon_log_scroll.content);
        const char *matches[MON_LOG_ROWS_MAX];
        int match_count = 0;
        size_t exported = 0;
        g_mon_log_copy[0] = '\0';

        for (const char *line = g_mon_log_snapshot; *line;) {
                const char *next = strchr(line, '\n');
                size_t len = next ? (size_t)(next - line) : strlen(line);
                if (len) {
                        char message[1450];
                        size_t count = len < sizeof(message) ? len : sizeof(message) - 1;
                        memcpy(message, line, count);
                        message[count] = '\0';
                        char *body = message;
                        if (count > 13 && message[2] == ':' && message[5] == ':' &&
                            message[8] == '.' && message[12] == ' ') body += 13;
                        while (*body == ' ') body++;
                        const char *tag, *color;
                        int kind = log_class(body, &tag, &color);
                        bool serial_issue = kind == MON_LOG_ISSUES && log_prefix(body, "[ESP]");
                        if (g_mon_log_filter == MON_LOG_ALL || kind == g_mon_log_filter ||
                            (g_mon_log_filter == MON_LOG_SERIAL && serial_issue)) {
                                matches[match_count % MON_LOG_ROWS_MAX] = line;
                                match_count++;
                                if (exported + len + 1 < sizeof(g_mon_log_copy)) {
                                        memcpy(g_mon_log_copy + exported, line, len);
                                        exported += len;
                                        g_mon_log_copy[exported++] = '\n';
                                }
                        }
                }
                line = next ? next + 1 : line + len;
        }
        g_mon_log_copy[exported] = '\0';

        int first = match_count > MON_LOG_ROWS_MAX ? match_count - MON_LOG_ROWS_MAX : 0;
        for (int i = first; i < match_count; i++) {
                const char *line = matches[i % MON_LOG_ROWS_MAX];
                size_t len = strcspn(line, "\n");
                char message[1450], time[16] = "—";
                if (len >= sizeof(message)) {
                        len = sizeof(message) - 1;
                        while (len && ((unsigned char)line[len] & 0xc0) == 0x80) len--;
                }
                memcpy(message, line, len);
                message[len] = '\0';
                const char *body = message;
                if (len > 13 && line[2] == ':' && line[5] == ':' && line[8] == '.' && line[12] == ' ') {
                        memcpy(time, line, 12);
                        time[12] = '\0';
                        body += 13;
                }
                while (*body == ' ') body++;
                const char *tag, *color;
                log_class(body, &tag, &color);
                if (log_prefix(body, "[ESP] ")) body += strlen("[ESP] ");
                else if (log_prefix(body, "[串口] ")) body += strlen("[串口] ");
                else if (log_prefix(body, "[插件] ")) body += strlen("[插件] ");
                mon_log_add_row(time, tag, color, body);
        }
        if (!match_count) {
                ui_widget_t *empty = make_text("暂无匹配日志", "14px", "fg-muted", 0);
                st(empty, "margin", "16px 10px");
                ui_widget_append(g_mon_log_scroll.content, empty);
        }
        for (int i = 0; i < 4; i++) {
                set_paint(g_mon_log_filters[i], i == g_mon_log_filter ?
                          "fill-hover" : "fill-secondary");
                if (i == g_mon_log_filter) set_paint(g_mon_log_filters[i], "edge-accent");
                else st(g_mon_log_filters[i], "border", "1px solid transparent");
        }
        char info[96];
        snprintf(info, sizeof(info), "显示 %d / %d 条%s",
                 match_count - first, match_count, g_mon_log_follow ? "" : " · 已暂停跟随");
        ui_text_set_content(g_mon_log_info, info);
        ui_text_set_content(g_mon_log_follow_label, g_mon_log_follow ? "暂停跟随" : "跟随最新");
        g_mon_log_scroll_pending = true;
}

static void mon_show_sim_popup(void)
{
        if (!g_mon_sim_popup) return;
        g_mon_log_open = true;
        g_mon_log_follow = true;
        g_mon_log_filter = MON_LOG_ALL;
        g_mon_log_scroll.offset = 0;
        ui_text_set_content(g_mon_log_title, g_mon_log_runtime ? "插件运行日志" :
                                            g_mon_sim_text[0] ? "离线调试日志" : "运行日志");
        ui_text_set_content(g_mon_log_close_label, monrun_active() ? "停止并关闭" : "关闭");
        st(g_mon_sim_popup, "display", "flex");
        ui_widget_reflow(g_mon_sim_popup);
        mon_log_refresh(true);
}

static void on_mon_open_log(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w; (void)e; (void)arg;
        if (!g_mon_log_open) mon_show_sim_popup();
}

static void on_mon_log_filter(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w; (void)arg;
        g_mon_log_filter = (int)(intptr_t)e->data;
        g_mon_log_scroll.offset = 0;
        mon_log_refresh(true);
}

static void on_mon_log_follow(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w; (void)e; (void)arg;
        g_mon_log_follow = !g_mon_log_follow;
        mon_log_refresh(true);
}

static void on_mon_log_wheel(ui_widget_t *w, ui_event_t *e, void *arg)
{
        if (e->wheel.delta_y && g_mon_log_follow) {
                g_mon_log_follow = false;
                ui_text_set_content(g_mon_log_follow_label, "跟随最新");
                ui_text_set_content(g_mon_log_info, "已暂停跟随 · 滚轮查看历史");
        }
        on_scroll_box_wheel(w, e, arg);
}

static void on_mon_log_copy(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w; (void)e; (void)arg;
        if (g_mon_log_copy[0]) copy_clipboard(g_mon_log_copy);
}

static void on_mon_sim_close(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w; (void)e; (void)arg;
        mon_uninstall_key_hook();
        if (monrun_active()) {
                monrun_stop();
                mon_set_status("已停止插件运行。");
        }
        g_mon_log_open = false;
        st(g_mon_sim_popup, "display", "none");
}

static moncfg_plugin *mon_selected_plugin(void)
{
        if (!g_mon_loaded || g_mon_sel_index < 0) return NULL;
        if (g_mon_sel_kind == 0 && g_mon_sel_index < g_moncfg.monitor_count) {
                return &g_moncfg.monitors[g_mon_sel_index];
        }
        if (g_mon_sel_kind == 1 && g_mon_sel_index < g_moncfg.executor_count) {
                return &g_moncfg.executors[g_mon_sel_index];
        }
        return NULL;
}

static void on_mon_scene_picker(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)e;
        (void)arg;
        g_mon_scene_picker = !g_mon_scene_picker;
        mon_refresh_inspector();
}

static void on_mon_offline_test(ui_widget_t *w, ui_event_t *e, void *arg)
{
        moncfg_scene scene = (moncfg_scene)(intptr_t)e->data;
        moncfg_plugin *p;
        int ok;

        (void)w;
        (void)arg;
        if (!g_mon_loaded) return;

        p = mon_selected_plugin();
        mon_uninstall_key_hook();
        monrun_stop();
        ok = moncfg_simulate(&g_moncfg, p ? p->kind : 0, p ? p->name : NULL,
                             scene, g_mon_sim_text, sizeof(g_mon_sim_text));
        g_mon_scene_picker = false;
        mon_refresh_inspector();
        g_mon_log_runtime = false;
        mon_set_status("离线测试%s · %s", ok ? "完成" : "发现问题",
                       moncfg_scene_name(scene));
        mon_show_sim_popup();
}

static void on_mon_open_plugin_file(ui_widget_t *w, ui_event_t *e, void *arg)
{
        moncfg_plugin *p = mon_selected_plugin();
        wchar_t params[544];
        const wchar_t *path;
        DWORD attributes;
        INT_PTR result;

        (void)w;
        (void)arg;
        if (!p) return;
        if ((intptr_t)e->data) {
                path = p->config_path_w[0] ? p->config_path_w : g_moncfg.config_path;
        } else {
                path = p->dll_path_w;
        }
        attributes = GetFileAttributesW(path);
        if (attributes == INVALID_FILE_ATTRIBUTES ||
            (attributes & FILE_ATTRIBUTE_DIRECTORY)) {
                mon_set_status("文件不存在。重新读取配置可刷新路径。");
                return;
        }
        if ((intptr_t)e->data) {
                result = (INT_PTR)ShellExecuteW(app_window_hwnd(), L"open", path,
                                                NULL, NULL, SW_SHOWNORMAL);
                if (result == SE_ERR_NOASSOC) {
                        result = (INT_PTR)ShellExecuteW(app_window_hwnd(), L"open",
                                                        L"notepad.exe", path, NULL,
                                                        SW_SHOWNORMAL);
                }
        } else {
                swprintf(params, sizeof(params) / sizeof(params[0]), L"/select,\"%ls\"", path);
                result = (INT_PTR)ShellExecuteW(app_window_hwnd(), L"open",
                                                L"explorer.exe", params, NULL,
                                                SW_SHOWNORMAL);
        }
        if (result <= 32) mon_set_status("无法打开文件（%lld）。", (long long)result);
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
                mon_set_status("%s；关闭运行日志即停止。", msg);
        } else {
                mon_set_status("启用失败：%s", msg);
        }
        g_mon_log_runtime = true;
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
        st(w, "min-width", width);
        st(w, "max-width", width);
        st(w, "flex-shrink", "0");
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
                        snprintf(buf, sizeof(buf), "已连接 %s%s", port, esp_link_shared() ? " · 与 Monitor 共享" : "");
                } else {
                        strcpy(buf, "未连接");
                }
                ui_text_set_content(g_mon_conn_status, buf);
                set_paint(g_mon_conn_status, esp_link_is_open() ? "fg-success" : "fg-subtle");
        }
        if (g_device_connection) {
                char detail[96];
                if (resource_sync_active()) {
                        snprintf(detail, sizeof(detail), "正在同步");
                } else if (esp_link_is_open()) {
                        snprintf(detail, sizeof(detail), "已连接 %s%s", port, esp_link_shared() ? " · 与 Monitor 共享" : "");
                } else {
                        snprintf(detail, sizeof(detail), "未连接");
                }
                ui_text_set_content(g_device_connection, detail);
                ui_text_set_content(g_device_connect_label,
                                    esp_link_is_open() ? "断开" : "连接");
                set_paint(g_device_connection, esp_link_is_open() ?
                          "fg-success" : "fg-muted");
        }
        update_connection_indicator();
}

static bool connect_device(const char *manual, bool full_scan, char *msg, size_t cap)
{
        char preferred[64];
        wchar_t wpreferred[64];
        char actual[64] = "";

        if (esp_link_is_open()) {
                return true;
        }
        mon_default_port(preferred, sizeof(preferred));
        if (preferred[0] == '\0') {
                strcpy(preferred, "COM6");
        }
        MultiByteToWideChar(CP_UTF8, 0, preferred, -1, wpreferred, 64);

        bool connected;
        if (manual && manual[0]) {
                wchar_t port[64];
                if (!MultiByteToWideChar(CP_UTF8, 0, manual, -1, port, 64) ||
                    !esp_link_valid_com(port)) {
                        snprintf(msg, cap, "请输入 COM 口编号，例如 COM7，留空可自动查找。");
                        return false;
                }
                connected = esp_link_probe(port, msg, cap, 1600);
        } else if (full_scan) {
                connected = esp_link_connect_auto(wpreferred, msg, cap);
        } else {
                connected = esp_link_probe(wpreferred, msg, cap, 600);
        }
        if (connected) {
                WideCharToMultiByte(CP_UTF8, 0, esp_link_port(), -1,
                                    actual, 64, NULL, NULL);
                mon_save_port(actual);
        }
        mon_update_conn_ui();
        return connected;
}

static void mon_auto_connect(int full_scan)
{
        char msg[256];

        if (resource_sync_active() || esp_link_is_open()) return;
        if (full_scan && g_mon_port_input) {
                read_input_u8(g_mon_port_input, g_mon_manual_port,
                              sizeof(g_mon_manual_port));
        }
        bool connected = connect_device(full_scan ? g_mon_manual_port : NULL,
                                        full_scan, msg, sizeof(msg));
        if (full_scan) {
                mon_set_status(connected ? "%s。节点仿真的 ml 指令将发送到设备。"
                                         : "连接失败：%s", msg);
        }
}

static void device_record(const char *prefix, const char *text)
{
        char line[1152];
        size_t used = strlen(prefix);
        memcpy(line, prefix, used);
        while (*text && used < sizeof(line) - 2) {
                if (text[0] == '\x1b' && text[1] == '[') {
                        text += 2;
                        while (*text && !((unsigned char)*text >= '@' &&
                                          (unsigned char)*text <= '~')) ++text;
                        if (*text) ++text;
                } else {
                        unsigned char ch = (unsigned char)*text++;
                        if (ch >= ' ' && ch != 127) line[used++] = (char)ch;
                }
        }
        line[used++] = '\n';
        size_t length = strlen(g_device_lines);
        while (length + used >= sizeof(g_device_lines)) {
                const char *next = strchr(g_device_lines, '\n') + 1;
                length -= (size_t)(next - g_device_lines);
                memmove(g_device_lines, next, length);
        }
        memcpy(g_device_lines + length, line, used);
        g_device_lines[length + used] = '\0';
        g_device_log_dirty = true;
}

static unsigned cfg_length, cfg_sent;
static ULONGLONG cfg_deadline;
static bool cfg_wait_commit, cfg_download, cfg_received;
static unsigned cfg_expected_crc;
static bool touch_write;
static int touch_values[6];
static ui_widget_t *touch_inputs[6], *touch_feedback;

static void cfg_status(const char *status)
{
        if (touch_write && touch_feedback) ui_text_set_content(touch_feedback,status);
        if (g_device_status) ui_text_set_content(g_device_status, status);
        if (g_event_transfer) ui_text_set_content(g_event_transfer, status);
}

static void cfg_complete(const char *status)
{
        free(cfg_bytes);
        cfg_bytes = NULL;
        cfg_download = cfg_received = false;
        checking_config = false;
        cfg_status(status);
        touch_write = false;
}

static void cfg_send(const char *line)
{
        cfg_deadline = GetTickCount64() + (cfg_wait_commit ? 20000 : 5000);
        if (!esp_link_send_line(line)) cfg_complete("配置发送失败，请检查连接后重试。");
}

static unsigned cfg_checksum(void)
{
        unsigned crc = 0xffffffffu;
        for (unsigned i = 0; i < cfg_length; ++i) {
                crc ^= cfg_bytes[i];
                for (int bit = 0; bit < 8; ++bit)
                        crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320u : 0);
        }
        return ~crc;
}

static void on_read_config(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w; (void)e; (void)arg;
        if (cfg_bytes) return;
        if (g_event_play_mode || query_deadline || resource_sync_active()) {
                cfg_status("请停止模拟并等待其他传输完成。");
                return;
        }
        if (!device_connect(g_active_page == PAGE_RES ? g_event_transfer : g_device_status)) return;
        cfg_bytes = malloc(65537);
        if (!cfg_bytes) {
                cfg_status("配置接收内存不足。");
                return;
        }
        cfg_length = cfg_sent = 0;
        cfg_download = true;
        cfg_wait_commit = false;
        cfg_status("正在读取 ESP32 配置…");
        cfg_send("cfg:read,0");
}

static void cfg_receive_file(const char *line)
{
        unsigned size, crc, offset;
        int pos = 0;
        if (!strcmp(line, "cfg:err,session")) {
                cfg_complete("请先更新支持 cfg:read 的 ESP32 固件。");
                return;
        }
        if (!strncmp(line, "cfg:err,", 8)) {
                cfg_complete("设备无法读取配置，请检查存储和 config.txt。");
                return;
        }
        if (sscanf(line, "cfg:file,%5u,%8x,%5u,%n", &size, &crc, &offset, &pos) != 3 ||
            !pos || !size || size > 65536 || offset != cfg_sent || offset >= size ||
            (offset && (size != cfg_length || crc != cfg_expected_crc))) goto invalid;
        cfg_length = size;
        cfg_expected_crc = crc;
        const char *data = line + pos;
        size_t len = strlen(data);
        if (!len || len % 2 || len > 192 || len / 2 > size - offset) goto invalid;
        const char *hex = "0123456789abcdef";
        for (size_t i = 0; i < len; i += 2) {
                const char *hi = strchr(hex, data[i]), *lo = strchr(hex, data[i+1]);
                if (!hi || !lo) goto invalid;
                unsigned byte = (unsigned)((hi - hex) * 16 + (lo - hex));
                if (!byte) goto invalid;
                cfg_bytes[cfg_sent++] = (unsigned char)byte;
        }
        if (cfg_sent == size) {
                if (cfg_checksum() != crc) goto invalid;
                cfg_bytes[size] = 0;
                cfg_received = true;
        } else {
                char msg[80];
                snprintf(msg, sizeof(msg), "正在读取 ESP32 配置 · %u%%", cfg_sent * 100 / size);
                cfg_status(msg);
                snprintf(msg, sizeof(msg), "cfg:read,%u", cfg_sent);
                cfg_send(msg);
        }
        return;
invalid:
        cfg_complete("接收数据不完整或校验失败，本地配置未修改。");
}

static void cfg_restore_local(void)
{
        wchar_t path[MAX_PATH], temp[MAX_PATH], backup[MAX_PATH];
        cfg_received = false;
        if (g_ed_open || g_event_play_mode || resource_sync_active()) {
                cfg_complete("请关闭编辑器、停止模拟和同步后重新读取。");
                return;
        }
        if (MessageBoxW(app_window_hwnd(),
            L"设备配置校验通过。要替换本地 sdcard\\config.txt 并重新加载吗？\n"
            L"原文件会备份为 config.txt.*.bak，未保存的编辑将丢失。\n"
            L"不会修改设备。图片和动画帧仍需从 TF 卡复制。",
            L"读取 ESP32 配置", MB_OKCANCEL | MB_DEFBUTTON2 | MB_ICONQUESTION) != IDOK) {
                cfg_complete("已取消，本地配置未修改。");
                return;
        }
        if (wcslen(g_sdcard) + 40 >= MAX_PATH ||
            (!CreateDirectoryW(g_sdcard, NULL) && GetLastError() != ERROR_ALREADY_EXISTS)) {
                cfg_complete("无法创建工作区，请检查目录权限和路径长度。");
                return;
        }
        path_join(path, MAX_PATH, g_sdcard, L"config.txt");
        swprintf(backup, MAX_PATH, L"%ls.%llu.bak", path, (unsigned long long)GetTickCount64());
        if (!CopyFileW(path, backup, TRUE) && GetLastError() != ERROR_FILE_NOT_FOUND) {
                cfg_complete("备份失败，本地配置未修改。");
                return;
        }
        FILE *fp = config_open_temp(path, temp);
        if (!fp || fwrite(cfg_bytes, 1, cfg_length, fp) != cfg_length) {
                if (fp) { fclose(fp); DeleteFileW(temp); }
                cfg_complete("写入临时文件失败，本地配置未修改。");
                return;
        }
        if (!config_replace(fp, temp, path)) {
                cfg_complete("无法替换本地配置，请检查文件权限。");
                return;
        }
        g_ed_initialized = false;
        memset(remote_anim, 0, sizeof(remote_anim));
        cfg_complete(do_load() ? "配置已恢复。预览素材需从 TF 卡复制。" : "配置已写入，但加载失败，请检查工作区。");
}

static void cfg_response(const char *line)
{
        if (!strcmp(line, "cfg:ok") && cfg_wait_commit) {
                cfg_complete("配置已写入 TF 卡并重载。开机动作将在下次启动时执行。");
                return;
        }
        if (!strncmp(line, "cfg:err,", 8)) {
                if (!strcmp(line + 8, "card")) cfg_complete("未挂载 TF 卡，请断电插卡后重试。");
                else if (!strcmp(line + 8, "invalid")) cfg_complete("配置无法加载，已撤回本次替换。");
                else cfg_complete("设备未确认配置更新，请查看日志。");
                return;
        }
        unsigned offset;
        if (cfg_wait_commit || sscanf(line, "cfg:ack,%u", &offset) != 1 ||
            offset != cfg_sent) return;
        if (cfg_sent == cfg_length) {
                cfg_wait_commit = true;
                cfg_status("正在校验并重载配置…");
                cfg_send("cfg:end");
                return;
        }
        static const char hex[] = "0123456789abcdef";
        char command[360], status[96];
        int pos = snprintf(command, sizeof(command), "cfg:data,%u,", cfg_sent);
        for (int i = 0; i < 160 && cfg_sent < cfg_length; ++i) {
                unsigned byte = cfg_bytes[cfg_sent++];
                command[pos++] = hex[byte >> 4];
                command[pos++] = hex[byte & 15];
        }
        command[pos] = 0;
        snprintf(status, sizeof(status), "正在发送 config.txt · %u%%", offset * 100 / cfg_length);
        cfg_status(status);
        cfg_send(command);
}

static void inventory_line(const char *line)
{
        if (strstr(line, "----- animations: sa:")) {
                memset(pending_anim, 0, sizeof(pending_anim));
                listing = true;
                list_invalid = false;
                return;
        }
        if (!listing) return;
        if (*line == '[' && line[1] != '\0' &&
            (line[1] == ' ' || (line[1] >= '0' && line[1] <= '9'))) {
                if (!strstr(line, " frames=")) {
                        list_invalid = true;
                        return;
                }
                anim_info_t a = {0};
                int offset = 0;
                sscanf(line, "[%d]%n", &a.index, &offset);
                const char *start = line + offset;
                const char *end = strstr(line, " frames=");
                while (*start == ' ') ++start;
                const char *tail = end;
                while (tail > start && tail[-1] == ' ') --tail;
                if (!offset || a.index < 0 || a.index >= ESPCFG_MAX_ANIMS ||
                    tail <= start || (size_t)(tail - start) >= sizeof(a.name) ||
                    sscanf(end, " frames=%d start=%d t=%dms x=%d y=%d w=%d h=%d",
                           &a.frames, &a.start, &a.t, &a.x, &a.y, &a.w, &a.h) != 7 ||
                    a.frames <= 0 || a.w < 0 || a.h < 0 || a.w > 32768 || a.h > 32768) {
                        list_invalid = true;
                        return;
                }
                memcpy(a.name, start, tail - start);
                a.name[tail - start] = 0;
                pending_anim[a.index] = a;
                return;
        }
        if (strncmp(line, "images=", 7) || !strstr(line, "anim-cache=")) return;
        listing = false;
        query_deadline = 0;
        bool conflict = false;
        for (int i = 0; i < ESPCFG_MAX_ANIMS; ++i) {
                const anim_info_t *a = &pending_anim[i];
                if (!a->frames) continue;
                const anim_info_t *local = espcfg_anim(espcfg_find_anim(i));
                if (!local || strcmp(local->name, a->name) || local->frames != a->frames)
                        conflict = true;
        }
        if (!list_invalid) memcpy(remote_anim, pending_anim, sizeof(remote_anim));
        if (checking_config) {
                checking_config = false;
                if (conflict || list_invalid) {
                        cfg_complete("已停止写卡。动画清单不一致，请备份本地文件并从 TF 卡恢复 config.txt 和 anim。");
                } else {
                        cfg_status("正在请求写入 TF 卡配置…");
                        cfg_send(cfg_header);
                }
                return;
        }
        if (g_ed_open && g_ed_kind == ED_K_SA) {
                if (!list_invalid && ed_collect_fields(NULL, 0)) {
                        if (!ed_anim(g_ed_sa_anim)) {
                                g_ed_sa_anim = 0;
                                ed_prepare_sa_frames();
                        }
                        ed_rebuild();
                }
                ui_text_set_content(g_ed_status, list_invalid ? "设备清单格式异常，请重试。" :
                        conflict ? "设备与本地动画不同，请核对编号。" : "已读取设备动画清单。");
        }
}

static void query_animations(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w; (void)e; (void)arg;
        if (cfg_bytes || query_deadline) return;
        char detail[256];
        if (!esp_link_is_open() && !esp_link_connect_auto(NULL, detail, sizeof(detail))) {
                ui_text_set_content(g_ed_status, "未连接设备，请检查串口。");
                return;
        }
        esp_link_observe_lines(device_received);
        listing = false;
        if (esp_link_send_line("sa:list")) {
                query_deadline = GetTickCount64() + 5000;
                ui_text_set_content(g_ed_status, "正在读取设备动画…");
        } else ui_text_set_content(g_ed_status, "查询失败，请检查连接。");
}

/* Modeless window: the existing device observer owns all serial I/O. */
static HWND sd_window, sd_output, sd_status;
static HFONT sd_font;
static ULONGLONG sd_deadline;
static char sd_report[6144];
static double sd_raw_rate, sd_file_rate;
static bool sd_partial;

static void sd_append(const char *fmt, ...)
{
        size_t used = strlen(sd_report);
        va_list args;
        va_start(args, fmt);
        vsnprintf(sd_report + used, sizeof(sd_report) - used, fmt, args);
        va_end(args);
        if (sd_output) {
                wchar_t text[4096];
                if (MultiByteToWideChar(CP_UTF8, 0, sd_report, -1, text, 4096))
                        SetWindowTextW(sd_output, text);
        }
}

static void sd_finish(const wchar_t *message)
{
        sd_deadline = 0;
        if (!sd_window) return;
        SetWindowTextW(sd_status, message);
        EnableWindow(GetDlgItem(sd_window, 101), TRUE);
        EnableWindow(GetDlgItem(sd_window, 102), TRUE);
}

static void sd_line(const char *line)
{
        if (!sd_deadline || strncmp(line, "sd:", 3)) return;
        unsigned a, b, c, d;
        char name[24];
        if (sscanf(line, "sd:boot,%u,%u,%u,%u", &a, &b, &c, &d) == 4) {
                sd_append("本次启动    Logo %u ms", a);
                if (b) sd_append("    开机动画 %u ms", b);
                else sd_append("    开机动画暂无记录");
                if (c) sd_append("\r\n动画缓存    %u ms，其中读卡 %u ms", c, d);
                sd_append("\r\n\r\n");
        } else if (sscanf(line, "sd:card,%23[^,],%u,%u,%u,%u", name, &a, &b, &c, &d) == 5) {
                sd_append("已挂载    %s    SDIO %u 位    %.2f MHz\r\nDMA 可用 %u KiB，最大连续块 %u KiB\r\n",
                          name, a, b / 1000.0, c / 1024, d / 1024);
        } else if (sscanf(line, "sd:volume,%23[^,],%u,%u,%u,%u", name, &a, &b, &c, &d) == 5) {
                sd_append("卡报告容量 %u MiB    %s    每簇 %u B\r\n卷容量 %u MiB，剩余 %u MiB\r\n\r\n",
                          d, name, c, a, b);
        } else if (sscanf(line, "sd:volume,%23[^,],%u,%u", name, &a, &b) == 3) {
                sd_append("%s    卷容量 %u MiB，剩余 %u MiB\r\n\r\n", name, a, b);
        } else if (sscanf(line, "sd:target,%u,%u", &a, &b) == 2) {
                sd_append("动画 %u    共 %u 帧\r\n", a, b);
        } else if (sscanf(line, "sd:sample,%23[^,],%u,%u,%u", name, &a, &b, &c) == 4 && c) {
                double rate = (double)b / c;
                if (!strcmp(name, "raw")) {
                        sd_append("原始扇区 · %u KiB 缓冲", a);
                        if (a == 4) sd_raw_rate = rate;
                } else if (!strcmp(name, "file")) {
                        sd_append("单帧文件 · 4 KiB 缓冲");
                        sd_file_rate = rate;
                } else if (!strcmp(name, "anim")) {
                        sd_append("连续打开 %u 帧 · 4 KiB 缓冲", a);
                } else return;
                sd_append("    %.2f MB/s    %.1f KiB / %.1f ms\r\n", rate, b / 1024.0, c / 1000.0);
        } else if (!strncmp(line, "sd:skip,", 8)) {
                sd_partial = true;
                if (sscanf(line, "sd:skip,dma,%u", &a) == 1)
                        sd_append("%u KiB 缓冲跳过，连续 DMA 内存不足。\r\n", a);
                else if (sscanf(line, "sd:skip,raw,%u", &a) == 1)
                        sd_append("%u KiB 扇区读取失败，请检查卡和接线。\r\n", a);
                else if (!strcmp(line + 8, "volume")) sd_append("无法读取卷容量。\r\n");
                else if (!strcmp(line + 8, "target")) sd_append("没有可测速的动画资源。\r\n");
                else sd_append("帧文件读取失败，请核对目录和帧编号。\r\n");
        } else if (!strncmp(line, "sd:error,", 9)) {
                const char *reason = line + 9;
                sd_append("%s\r\n", !strcmp(reason, "busy") ? "设备正在加载、传输或测速，请稍后重试。" :
                          !strcmp(reason, "flash") ? "TF 卡未挂载，当前使用板载 Flash。" :
                          !strcmp(reason, "memory") ? "设备内存不足，无法启动检测。" : "TF 卡未挂载，请检查插卡和接线。");
                sd_finish(L"检测未完成");
        } else if (!strcmp(line, "sd:done")) {
                if (sd_raw_rate && sd_file_rate) {
                        sd_append("\r\n%s\r\n", sd_file_rate < sd_raw_rate * 0.5 ?
                                  "文件读取明显慢于扇区读取。建议对比缓冲大小，检查文件布局和打开开销。" :
                                  sd_raw_rate < 1.0 ? "扇区读取低于 1 MB/s。建议检查总线频率、接线，并用另一张卡对照。" :
                                  "文件与扇区速度接近。若开机仍慢，请对照动画缓存与读卡耗时。");
                }
                sd_finish(sd_partial ? L"检测结束，部分项目未完成" : L"检测完成");
        }
}

static void sd_begin(bool deep)
{
        if (sd_deadline) return;
        if (cfg_bytes || query_deadline || resource_sync_active()) {
                sd_finish(L"请等待当前传输或查询结束");
                return;
        }
        if (!device_connect(g_device_status) ||
            !device_send(deep ? "sd:bench,deep" : "sd:bench", g_device_status)) {
                sd_finish(L"连接或发送失败，请检查设备页");
                return;
        }
        sd_report[0] = 0;
        sd_partial = false;
        sd_raw_rate = sd_file_rate = 0;
        sd_append("PlugPet · TF 卡%s检测\r\n\r\n", deep ? "深度" : "快速");
        sd_deadline = GetTickCount64() + 45000;
        SetWindowTextW(sd_status, L"正在设备上只读测速…");
        EnableWindow(GetDlgItem(sd_window, 101), FALSE);
        EnableWindow(GetDlgItem(sd_window, 102), FALSE);
}

static LRESULT CALLBACK sd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
        if (msg == WM_COMMAND) {
                switch (LOWORD(wp)) {
                case 101: sd_begin(false); return 0;
                case 102: sd_begin(true); return 0;
                case 103:
                        SetWindowTextW(sd_status, sd_report[0] && copy_clipboard(sd_report) ?
                                       L"报告已复制" : L"暂无报告或剪贴板不可用");
                        return 0;
                }
        } else if (msg == WM_DESTROY) {
                sd_window = sd_output = sd_status = NULL;
                if (sd_font) DeleteObject(sd_font);
                sd_font = NULL;
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
}

static void on_sd_open(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w; (void)e; (void)arg;
        if (sd_window) {
                ShowWindow(sd_window, SW_RESTORE);
                SetForegroundWindow(sd_window);
                return;
        }
        HWND owner = app_window_hwnd();
        HINSTANCE instance = GetModuleHandleW(NULL);
        WNDCLASSW wc = {0};
        wc.hInstance = instance;
        wc.lpfnWndProc = sd_proc;
        wc.lpszClassName = L"PlugPetSDDiagnostics";
        wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
        wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        RegisterClassW(&wc);
        RECT bounds;
        GetWindowRect(owner, &bounds);
        HDC dc = GetDC(owner);
        int dpi = GetDeviceCaps(dc, LOGPIXELSY);
        ReleaseDC(owner, dc);
        int width = MulDiv(610, dpi, 96), height = MulDiv(500, dpi, 96);
        MONITORINFO monitor = { .cbSize = sizeof(monitor) };
        GetMonitorInfoW(MonitorFromWindow(owner, MONITOR_DEFAULTTONEAREST), &monitor);
        RECT area = monitor.rcWork;
        width = min(width, area.right - area.left);
        height = min(height, area.bottom - area.top);
        int x = max(area.left, min(area.right - width, (bounds.left + bounds.right - width) / 2));
        int y = max(area.top, min(area.bottom - height, (bounds.top + bounds.bottom - height) / 2));
        sd_window = CreateWindowExW(0, wc.lpszClassName, L"TF 卡诊断 · PlugPet",
                                    WS_CAPTION | WS_SYSMENU, x, y, width, height,
                                    owner, NULL, instance, NULL);
        if (!sd_window) {
                ui_text_set_content(g_device_status, "无法创建诊断窗口。");
                return;
        }
        GetClientRect(sd_window, &bounds);
        int pad = MulDiv(14, dpi, 96), h = MulDiv(34, dpi, 96);
        int bw = (bounds.right - 4 * pad) / 3;
        sd_font = CreateFontW(-MulDiv(15, dpi, 96), 0, 0, 0, FW_NORMAL, 0, 0, 0,
                              DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei UI");
        const wchar_t *actions[] = {L"快速检测", L"深度检测", L"复制报告"};
        for (int i = 0; i < 3; i++) {
                HWND btn = CreateWindowW(L"BUTTON", actions[i], WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                                         pad + i * (bw + pad), pad, bw, h, sd_window,
                                         (HMENU)(INT_PTR)(101 + i), instance, NULL);
                SendMessageW(btn, WM_SETFONT, (WPARAM)sd_font, FALSE);
                if (sd_deadline && i < 2) EnableWindow(btn, FALSE);
        }
        sd_status = CreateWindowW(L"STATIC", sd_deadline ? L"正在设备上只读测速…" :
                                  L"快速检测读取扇区和单帧。深度检测另测多帧及不同缓冲大小。",
                                  WS_CHILD | WS_VISIBLE, pad, 2 * pad + h, bounds.right - 2 * pad,
                                  h, sd_window, NULL, instance, NULL);
        sd_output = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                    WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_READONLY,
                                    pad, 2 * (pad + h), bounds.right - 2 * pad,
                                    bounds.bottom - 3 * pad - 2 * h, sd_window, NULL, instance, NULL);
        SendMessageW(sd_status, WM_SETFONT, (WPARAM)sd_font, FALSE);
        SendMessageW(sd_output, WM_SETFONT, (WPARAM)sd_font, FALSE);
        sd_append("%s", "");
        ShowWindow(sd_window, SW_SHOW);
}


static void device_received(const char *line)
{
        sd_line(line);
        inventory_line(line);
        if (cfg_bytes && !checking_config && !strncmp(line, "cfg:", 4)) {
                if (cfg_download) {
                        if (!cfg_received) cfg_receive_file(line);
                        return;
                }
                cfg_response(line);
                if (!strncmp(line, "cfg:ack,", 8)) return;
        }
        if (!strncmp(line, "tp:ack,", 7)) return;
        if (g_active_page == PAGE_DEVICE || g_active_page == PAGE_ANIM || g_active_page == PAGE_RES) {
                device_record("← ", line);
        }
}

static void device_sync_line(const char *line)
{
        int sent, skipped, total;
        double kib;
        if (sscanf(line, "PP_PROGRESS %d %d %d %lf", &sent, &skipped, &total, &kib) == 4) {
                char status[192];
                snprintf(status, sizeof(status), "同步 %d/%d · 已传 %d · 跳过 %d · %.1f KiB/s",
                         sent + skipped, total, sent, skipped, kib);
                ui_text_set_content(g_device_status, status);
                return;
        }
        device_record("", line);
}

static bool device_connect(ui_widget_t *status)
{
        char port[64], msg[256], detail[320];
        if (esp_link_is_open()) return true;
        read_input_u8(g_device_port_input, port, sizeof(port));
        if (!connect_device(port, true, msg, sizeof(msg))) {
                snprintf(detail, sizeof(detail), "连接失败：%s", msg);
                ui_text_set_content(status, detail);
                return false;
        }
        ui_text_set_content(status, msg);
        return true;
}

static bool device_send(const char *command, ui_widget_t *status)
{
        if (resource_sync_active()) {
                ui_text_set_content(status, "正在同步，请等待同步完成。");
                return false;
        }
        if (!esp_link_is_open()) {
                ui_text_set_content(status, "请先在「设备」页连接 ESP32。");
                return false;
        }
        if (!esp_link_send_line(command)) {
                ui_text_set_content(status, "发送失败，请检查 USB 数据线和串口连接。");
                return false;
        }
        device_record("→ ", command);
        ui_text_set_content(status, "已发送。");
        return true;
}

static void on_device_connect(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w; (void)e; (void)arg;
        if (resource_sync_active()) return;
        if (esp_link_is_open()) {
                esp_link_close();
                mon_update_conn_ui();
                ui_text_set_content(g_device_status, "已断开设备。");
        } else {
                device_connect(g_device_status);
        }
}

static void on_device_play_anim(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w; (void)arg;
        if (g_sel_index < 0) {
                ui_text_set_content(g_anim_status, "请先选择动画。");
                return;
        }
        (void)e;
        if (device_connect(g_anim_status)) {
                char command[32];
                snprintf(command, sizeof(command), "sa:%d", g_sel_index);
                if (device_send(command, g_anim_status)) {
                        ui_text_set_content(g_anim_status, "已向设备发送播放指令。");
                }
        }
}

static void on_send_config(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w; (void)e; (void)arg;
        if (cfg_bytes) return;
        if (query_deadline) {
                cfg_complete("正在查询动画，请稍后再发送配置。");
                return;
        }
        if (!device_connect(g_active_page == PAGE_RES ? g_event_transfer : g_device_status)) {
                return;
        }
        wchar_t path[MAX_PATH];
        if (swprintf(path, MAX_PATH, L"%ls\\config.txt", g_sdcard) < 0) {
                cfg_complete("工作区路径过长。");
                return;
        }
        FILE *fp = _wfopen(path, L"rb");
        if (!fp) {
                cfg_complete("找不到工作区 config.txt，请先加载配置。");
                return;
        }
        cfg_bytes = malloc(65537);
        cfg_length = cfg_bytes ? (unsigned)fread(cfg_bytes, 1, 65537, fp) : 0;
        bool valid = !ferror(fp) && cfg_length && cfg_length <= 65536;
        fclose(fp);
        if (!valid) {
                cfg_complete("读取配置失败，请确认文件非空且不超过 64 KiB。");
                return;
        }
        snprintf(cfg_header, sizeof(cfg_header), "cfg:begin,%u,%08x", cfg_length, cfg_checksum());
        cfg_sent = 0;
        cfg_wait_commit = false;
        listing = false;
        checking_config = true;
        cfg_status("正在核对设备动画…");
        cfg_send("sa:list");
}

static void on_event_send(ui_widget_t *w, ui_event_t *e, void *arg)
{
        char msg[512];
        if (cfg_bytes) return;
        if (!event_collect_inputs(msg, sizeof(msg))) {
                event_set_status(msg);
                return;
        }
        refresh_event_list();
        event_set_status("已保存到工作区。");
        on_send_config(w, e, arg);
}

static void on_event_test(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w; (void)e; (void)arg;
        const event_info_t *event = espcfg_event(g_event_sel);
        if (!event || cfg_bytes || g_event_play_mode) {
                event_set_status("请先停止模拟、等待发送完成并选择事件。");
                return;
        }
        if (!device_connect(g_event_status)) return;
        char cmd[24], status[160];
        snprintf(cmd, sizeof(cmd), "ev:%d", g_event_sel);
        if (device_send(cmd, g_event_status)) {
                snprintf(status, sizeof(status), "已发送 %s，测试卡上的「%s」。", cmd, event->label);
                event_set_status(status);
        }
}

static void on_device_send(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w; (void)arg;
        const char *command = e->data;
        char input[1024];
        if (!command) {
                wchar_t value[256];
                size_t n = ui_textinput_get_text_w(g_device_command_input, 0,
                                                   255, value);
                value[n < 255 ? n : 255] = L'\0';
                if (!n || n >= 255 || wcspbrk(value, L"\r\n")) {
                        ui_text_set_content(g_device_status, "请输入一条不超过 254 字符的命令。");
                        return;
                }
                w_to_u8(value, input, sizeof(input));
                command = input;
        }
        device_send(command, g_device_status);
}

static void on_device_command_key(ui_widget_t *w, ui_event_t *e, void *arg)
{
        if (e->key.code == KEY_ENTER) on_device_send(w, e, arg);
}

static void device_frame(void)
{
        if (sd_deadline && (!esp_link_is_open() || GetTickCount64() >= sd_deadline)) {
                sd_append("%s\r\n", esp_link_is_open() ? "检测超时，请确认固件支持 sd:bench。" : "串口已断开。");
                sd_finish(L"检测中断");
        }
        if (query_deadline && (!esp_link_is_open() || GetTickCount64() >= query_deadline)) {
                query_deadline = 0;
                listing = false;
                if (g_ed_open) ui_text_set_content(g_ed_status, "设备动画查询超时，请重试。");
        }
        if (cfg_received && touch_write) {
                cfg_received = cfg_download = false;
                cfg_length = espcfg_patch_touch((char *)cfg_bytes,touch_values);
                if (!cfg_length) {
                        cfg_complete("阈值配置重复或文件过大，未写入。");
                } else {
                        cfg_sent = 0;
                        snprintf(cfg_header,sizeof(cfg_header),"cfg:begin,%u,%08x",cfg_length,cfg_checksum());
                        cfg_send(cfg_header);
                }
        } else if (cfg_received) cfg_restore_local();
        if (!g_device_log && !cfg_bytes && !query_deadline) return;
        if (cfg_bytes && (!esp_link_is_open() || GetTickCount64() >= cfg_deadline))
                cfg_complete(cfg_download ? "读取超时，请检查连接和固件是否支持 cfg:read。" : "配置更新未获确认，请检查连接和固件是否支持发送配置。");
        if (resource_sync_active()) {
                int outcome = resource_sync_poll(device_sync_line);
                if (outcome) {
                        bool connected = esp_link_probe(g_device_sync_port, NULL, 0, 1200);
                        mon_update_conn_ui();
                        if (outcome < 0) {
                                ui_text_set_content(g_device_status, "同步失败。请查看下方日志，然后重试。");
                        } else if (!connected) {
                                ui_text_set_content(g_device_status, "已同步资源，重新连接设备后即可操作。");
                        } else if (g_device_sync_anim >= 0) {
                                char command[32];
                                snprintf(command, sizeof(command), "sa:%d", g_device_sync_anim);
                                if (device_send(command, g_device_status)) {
                                        ui_text_set_content(g_device_status, "已同步资源并发送播放指令。");
                                }
                        } else {
                                ui_text_set_content(g_device_status, "同步完成，设备已重新加载配置。");
                        }
                        g_device_sync_anim = -1;
                }
        } else if (esp_link_is_open() &&
                   (sd_deadline || cfg_bytes || query_deadline || g_active_page == PAGE_RES || g_active_page == PAGE_DEVICE || g_active_page == PAGE_ANIM)) {
                char line[512];
                for (int i = 0; i < 24 && esp_link_read_line(line, sizeof(line), 0); ++i) {
                        /* The shared observer records each reply, including touch data. */
                }
        }
        if (g_device_log && g_active_page == PAGE_DEVICE && g_device_log_dirty) {
                g_device_log_dirty = false;
                ui_text_set_content(g_device_log, g_device_lines);
                scroll_box_move(&g_device_scroll, true);
        }
}

static void on_device_copy_log(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w; (void)e; (void)arg;
        if (g_device_lines[0] && copy_clipboard(g_device_lines)) {
                ui_text_set_content(g_device_status, "已复制串口日志。");
        }
}

static void build_device_page(ui_widget_t *page)
{
        ui_widget_add_class(page, "pp-column");
        ui_widget_add_class(page, "pp-page");
        ui_widget_append(page, make_text("设备", "30px", "fg-title", 1));

        ui_widget_t *card = theme_box("pp-panel");
        ui_widget_add_class(card, "pp-column");
        st(card, "margin-top", "12px");
        st(card, "padding", "12px");
        ui_widget_append(page, card);
        ui_widget_t *row = theme_box("pp-row");
        ui_widget_append(card, row);
        g_device_connection = make_text("未连接", "14px", "fg-muted", 1);
        ui_widget_add_class(g_device_connection, "pp-fill");
        ui_widget_append(row, g_device_connection);
        g_device_port_input = make_text_input("", "144px", "COM 口（自动）");
        ui_widget_append(row, g_device_port_input);
        ui_widget_t *button = make_action_button("连接", on_device_connect, NULL,
                                                 &g_device_connect_label);
        st(button, "margin-left", "8px");
        ui_widget_append(row, button);

        row = theme_box("pp-row");
        st(row, "margin-top", "10px");
        ui_widget_append(card, row);
        ui_widget_append(row, make_action_button("打开资源目录", on_open_workspace, NULL, NULL));
        button = make_action_button("读取设备配置", on_read_config, NULL, NULL);
        st(button, "margin-left", "8px");
        ui_widget_append(row, button);
        button = make_action_button_ex("发送配置", "fill-primary", "fill-primary-hover",
                                       "fill-primary-press", "fg-primary", on_send_config, NULL, NULL);
        st(button, "margin-left", "8px");
        ui_widget_append(row, button);
        button = make_action_button("查询动画", on_device_send, "sa:list", NULL);
        st(button, "margin-left", "8px");
        ui_widget_append(row, button);
        button = make_action_button("停止播放", on_device_send, "sa:stop", NULL);
        st(button, "margin-left", "8px");
        ui_widget_append(row, button);

        g_device_status = make_text("插入 USB 数据线后点击连接。", "13px", "fg-muted", 0);
        st(g_device_status, "margin-top", "8px");
        make_wrap(g_device_status);
        ui_widget_append(card, g_device_status);

        row = theme_box("pp-row");
        st(row, "margin-top", "12px");
        st(row, "flex-shrink", "0");
        ui_widget_append(page, row);
        g_device_command_input = make_text_input("", "auto", "串口命令，例如 sa:0");
        ui_widget_add_class(g_device_command_input, "pp-fill");
        ui_widget_on(g_device_command_input, "keyup", on_device_command_key, NULL);
        ui_widget_append(row, g_device_command_input);
        button = make_action_button("发送", on_device_send, NULL, NULL);
        st(button, "margin-left", "8px");
        ui_widget_append(row, button);
        button = make_action_button("TF 卡诊断", on_sd_open, NULL, NULL);
        st(button, "margin-left", "8px");
        ui_widget_append(row, button);
        button = make_action_button("复制日志", on_device_copy_log, NULL, NULL);
        st(button, "margin-left", "8px");
        ui_widget_append(row, button);

        ui_widget_t *log_content = make_scroll_box(page, &g_device_scroll);
        st(g_device_scroll.view, "margin-top", "8px");
        set_paint(g_device_scroll.view, "edge-panel");
        set_paint(g_device_scroll.view, "fill-surface");
        st(g_device_scroll.view, "border-radius", "8px");
        st(log_content, "padding", "8px");
        ui_widget_on(g_device_scroll.view, "mousewheel", on_scroll_box_wheel, &g_device_scroll);
        g_device_log = make_text("", "13px", "fg-body", 0);
        make_wrap(g_device_log);
        st(g_device_log, "word-break", "break-all");
        ui_widget_append(log_content, g_device_log);
        esp_link_observe_lines(device_received);
}

static void on_mon_connect_click(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w;
        (void)e;
        (void)arg;
        if (esp_link_is_open()) {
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
        ui_widget_add_class(g_mon_act_input, "pp-fill");
        st(g_mon_act_input, "min-width", "0px");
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

static void mon_add_debug_button(ui_widget_t *row, const char *label,
                                 ui_event_handler_t handler, void *data, int margin)
{
        ui_widget_t *btn = mon_make_button(label, handler, data, NULL);

        if (!btn) return;
        st(btn, "height", "27px");
        st(btn, "padding", "0px 7px");
        st(btn, "flex-shrink", "0");
        if (margin) st(btn, "margin-left", "4px");
        ui_widget_append(row, btn);
}

static ui_widget_t *g_response_inputs[3], *g_response_delay;

static void on_response_pick(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w; (void)arg;
        int choice = (int)(intptr_t)e->data;
        bool use_ui = choice % 2;
        int count = use_ui ? espcfg_ui_count() : espcfg_anim_count();
        if (!count) {
                mon_set_status("工作区没有可用的%s。", use_ui ? "界面" : "动画");
                return;
        }
        ui_widget_t *input = g_response_inputs[choice / 2];
        char current[768], command[32];
        read_input_u8(input, current, sizeof(current));
        int pos = 0;
        for (int i = 0; i < count; ++i) {
                int id = use_ui ? espcfg_ui(i)->index : espcfg_anim(i)->index;
                snprintf(command, sizeof(command), "%s:%d", use_ui ? "su" : "sa", id);
                if (!strcmp(command, current)) {
                        pos = (i + 1) % count;
                        break;
                }
        }
        int id = use_ui ? espcfg_ui(pos)->index : espcfg_anim(pos)->index;
        const char *name = use_ui ? espcfg_ui(pos)->name : espcfg_anim(pos)->name;
        snprintf(command, sizeof(command), "%s:%d", use_ui ? "su" : "sa", id);
        ui_textinput_set_text(input, command);
        mon_set_status("已选择 %s %d · %s，再次点击可切换。", use_ui ? "界面" : "动画", id, name);
}

static void on_response_save(ui_widget_t *w, ui_event_t *e, void *arg)
{
        (void)w; (void)e; (void)arg;
        moncfg_plugin *p = mon_selected_plugin();
        if (!p || strcmp(p->name, "response") || !p->config_path_w[0]) return;
        int delay;
        if (!read_int_range(g_response_delay, 0, 3600000, &delay)) {
                mon_set_status("等待时间应为 0 到 3600000 毫秒。");
                return;
        }
        char escaped[3][512];
        for (int i = 0; i < 3; ++i) {
                wchar_t value[257];
                size_t n = ui_textinput_get_text_w(g_response_inputs[i], 0, 256, value);
                char line[256];
                value[n < 256 ? n : 256] = 0;
                if (n >= 256 || (!i && !n) ||
                    !WideCharToMultiByte(CP_UTF8, 0, value, -1, line, sizeof(line), NULL, NULL)) {
                        mon_set_status("激活指令必填，每条指令最多 255 字节。");
                        return;
                }
                char *dst = escaped[i];
                for (const char *s = line; *s; ++s) {
                        if (*s == '"' || *s == '\\') *dst++ = '\\';
                        *dst++ = *s;
                }
                *dst = 0;
        }
        char json[MONCFG_CFG_MAX];
        snprintf(json, sizeof(json),
                 "{\n  \"enter\": \"%s\",\n  \"after\": \"%s\",\n  \"exit\": \"%s\",\n  \"delay_ms\": %d\n}\n",
                 escaped[0], escaped[1], escaped[2], delay);
        response_config checked;
        if (!response_parse(json, &checked)) {
                mon_set_status("每个动作只能填写一条串口指令。");
                return;
        }
        wchar_t temp[MAX_PATH];
        FILE *file = config_open_temp(p->config_path_w, temp);
        if (file) fputs(json, file);
        if (!file || !config_replace(file, temp, p->config_path_w)) {
                mon_set_status("无法写入通用响应配置，请检查文件权限。");
                return;
        }
        strcpy(p->config_json, json);
        mon_set_status("通用响应已保存。重新运行节点可测试新配置。");
}

static void mon_response_panel(moncfg_plugin *p)
{
        response_config config;
        if (!p->config_path_w[0] || !response_parse(p->config_json, &config)) {
                mon_add_wrapped(g_mon_inspector, "请检查 response_config.json 的内容和路径。",
                                "12px", "fg-error");
                return;
        }
        const char *labels[] = {"激活时", "停止输入后（可选）", "退出时（可选）"};
        mon_add_wrapped(g_mon_inspector, "点击动画或界面可依次切换资源，也可以粘贴指令。",
                        "11px", "fg-muted");
        for (int i = 0; i < 3; ++i) {
                ui_widget_t *row = mon_row();
                ui_widget_append(g_mon_inspector, row);
                ui_widget_t *label = make_text(labels[i], "11px", "fg-body", 0);
                ui_widget_add_class(label, "pp-fill");
                ui_widget_append(row, label);
                mon_add_debug_button(row, "动画", on_response_pick, (void *)(intptr_t)(2*i), 0);
                mon_add_debug_button(row, "界面", on_response_pick, (void *)(intptr_t)(2*i+1), 1);
                g_response_inputs[i] = make_text_input(config.command[i], "100%", "串口指令");
                ui_widget_append(g_mon_inspector, g_response_inputs[i]);
        }
        ui_widget_t *row = mon_row();
        ui_widget_append(g_mon_inspector, row);
        ui_widget_append(row, make_text("等待 ms ", "12px", "fg-muted", 0));
        g_response_delay = mon_small_input("", "72px");
        set_int_input(g_response_delay, config.delay_ms);
        ui_widget_append(row, g_response_delay);
        row = mon_row();
        ui_widget_append(g_mon_inspector, row);
        mon_add_debug_button(row, "保存响应", on_response_save, NULL, 0);
}

static void mon_build_debug_panel(moncfg_plugin *p)
{
        ui_widget_t *row;
        char buf[MONCFG_PATH_MAX + 32];

        if (!g_mon_loaded) return;
        if (p) {
                mon_add_wrapped(g_mon_inspector, p->display_name, "16px", "fg-title");
                snprintf(buf, sizeof(buf), "%c %s · %s%s", p->kind, p->name,
                         p->api_ready ? "ABI v4" : "加载失败",
                         p->enabled ? "" : " · 停用");
                mon_add_wrapped(g_mon_inspector, buf, "11px",
                                p->api_ready ? "fg-muted" : "fg-error");
        } else {
                ui_widget_append(g_mon_inspector, make_text("插件调试", "16px", "fg-title", 1));
        }
        row = mon_row();
        ui_widget_append(g_mon_inspector, row);
        mon_add_debug_button(row, p ? "离线测试" : "场景联调",
                             on_mon_scene_picker, NULL, 0);
        if (p) mon_add_debug_button(row, "定位 DLL", on_mon_open_plugin_file, NULL, 1);

        if (g_mon_scene_picker) {
                for (int i = 0; i < MONCFG_SCENE_COUNT; i++) {
                        if (i % 2 == 0) {
                                row = mon_row();
                                ui_widget_append(g_mon_inspector, row);
                        }
                        mon_add_debug_button(row, moncfg_scene_name(i), on_mon_offline_test,
                                             (void *)(intptr_t)i, i % 2);
                }
        }
        if (!p) {
                mon_add_wrapped(g_mon_inspector, "选择节点可单独测试 M 或 R。",
                                "11px", "fg-muted");
                return;
        }
        row = mon_row();
        ui_widget_append(g_mon_inspector, row);
        mon_add_debug_button(row, "打开配置", on_mon_open_plugin_file, (void *)(intptr_t)1, 0);
        if (p->metadata_error[0]) {
                mon_add_wrapped(g_mon_inspector, p->metadata_error, "11px",
                                p->api_ready ? "fg-warning" : "fg-error");
        }
        if (p->config_error[0]) {
                mon_add_wrapped(g_mon_inspector, p->config_error, "11px", "fg-error");
        }
        snprintf(buf, sizeof(buf), "%s", p->config_path[0] ? p->config_path :
                 "配置来自 config.json");
        mon_add_wrapped(g_mon_inspector, buf, "10px", "fg-subtle");
}

static void mon_refresh_inspector(void)
{
        ui_widget_t *title;
        ui_widget_t *row;
        char buf[700];
        char buf2[700];
        moncfg_plugin *p;
        int i;

        if (g_mon_inspector == NULL) {
                return;
        }
        if (g_mon_port_input) {
                read_input_u8(g_mon_port_input, g_mon_manual_port,
                              sizeof(g_mon_manual_port));
                g_mon_port_input = NULL;
        }
        if (g_mon_interval_input && g_mon_minprob_input) {
                read_input_u8(g_mon_interval_input, g_mon_interval_draft,
                              sizeof(g_mon_interval_draft));
                read_input_u8(g_mon_minprob_input, g_mon_probability_draft,
                              sizeof(g_mon_probability_draft));
                g_mon_settings_draft = true;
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

        p = mon_selected_plugin();
        mon_build_debug_panel(p);
        if (p && p->kind == 'R' && !strcmp(p->name, "response")) mon_response_panel(p);

        title = make_text("ESP32 真实测试", "16px", "fg-title", 1);
        st(title, "margin-top", "8px");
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
        ui_widget_t *interval_label = make_text("分析周期", "12px", "fg-body", 0);
        st(interval_label, "white-space", "nowrap");
        st(interval_label, "flex-shrink", "0");
        ui_widget_append(row, interval_label);
        snprintf(buf, sizeof(buf), "%d", g_moncfg.analysis_interval_ms);
        g_mon_interval_input = mon_small_input(g_mon_settings_draft ? g_mon_interval_draft : buf, "72px");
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
        g_mon_minprob_input = mon_small_input(g_mon_settings_draft ? g_mon_probability_draft : buf, "56px");
        st(g_mon_minprob_input, "margin-left", "8px");
        ui_widget_append(row, g_mon_minprob_input);
        ui_widget_append(row, make_text(" %", "11px", "fg-muted", 0));

        mon_add_wrapped(g_mon_inspector,
                        "修改上方数值后，点页面顶部的「保存配置」写回 config.json。",
                        "10px", "fg-subtle");

        if (p) {
                title = make_text("插件设置", "16px", "fg-title", 1);
                st(title, "margin-top", "10px");
                ui_widget_append(g_mon_inspector, title);
                if (p->api_ready) {
                        snprintf(buf, sizeof(buf), "版本 %s · Tick %u ms%s",
                                 p->version[0] ? p->version : "未声明",
                                 (unsigned)p->tick_interval_ms,
                                 p->can_reconfigure ? " · 提供 reconfigure" : "");
                        mon_add_wrapped(g_mon_inspector, buf, "11px", "fg-muted");
                }
                if (p->description[0]) {
                        mon_add_wrapped(g_mon_inspector, p->description,
                                        "11px", "fg-muted");
                }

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
                        ui_widget_append(row, make_text(" 保存配置", "10px",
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
                        strncat(buf, buf[0] ? ", always" : "always",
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
        mon_set_px(node->node, "left", node->x - g_mon_pan_x);
        mon_set_px(node->node, "top", node->y - g_mon_pan_y);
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
        g_mon_pan_x = 0;
        g_mon_pan_y = 0;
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
        g_mon_interval_input = NULL;
        g_mon_minprob_input = NULL;
        g_mon_settings_draft = false;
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
        g_mon_scene_picker = false;
        g_mon_log_runtime = false;
        g_mon_log_open = false;
        if (g_mon_sim_popup) {
                st(g_mon_sim_popup, "display", "none");
        }
        if (!moncfg_load(&g_moncfg)) {
                g_mon_loaded = false;
                if (g_mon_path_label) {
                        ui_text_set_content(g_mon_path_label,
                                            "配置：未找到 PC_Monitor\\config.json");
                }
                g_moncfg.monitor_count = 0;
                g_moncfg.executor_count = 0;
                mon_rebuild_graph();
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

        if (!g_mon_touch_open || g_active_page != PAGE_MON || cfg_bytes) {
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

static void touch_edit(ui_widget_t *w, ui_event_t *e, void *arg)
{
        const esp_touch_sample_t *s = esp_link_touch_latest();
        int action = (int)(intptr_t)arg;
        if (cfg_bytes) return;
        if (action!=1 && (!esp_link_is_open() || !s->per_channel ||
                          GetTickCount64()-s->received_ms>1800)) {
                ui_text_set_content(touch_feedback,"请连接设备并等待三路阈值应答。");
                return;
        }
        for (int i=0;i<6;i++) {
                if (action==2) {
                        if (!read_int_range(touch_inputs[i],1,100,&touch_values[i]) ||
                            (i%2 && touch_values[i]>=touch_values[i-1])) {
                                ui_text_set_content(touch_feedback,"请输入整数：1 ≤ 松开 < 按下 ≤ 100。");
                                return;
                        }
                } else {
                        char value[12];
                        const esp_touch_channel_t *c=&s->channels[i/2];
                        snprintf(value,sizeof(value),"%d",action==1?(i%2?5:15):(i%2?c->release_pct:c->press_pct));
                        ui_textinput_set_text(touch_inputs[i],value);
                }
        }
        if (action!=2) {
                ui_text_set_content(touch_feedback,"已填入，点击写入阈值后生效。");
                return;
        }
        if (monrun_active() || sd_deadline) {
                ui_text_set_content(touch_feedback,"请先停止插件调试或等待检测完成。");
                return;
        }
        touch_write=true;
        on_read_config(w,e,NULL);
        if (!cfg_bytes) touch_write=false;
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
                ui_widget_t *edit=theme_box("pp-row");
                st(edit,"margin-top","4px");
                for (int j=0;j<2;j++) {
                        ui_widget_t *label=make_text(j?"松开 %":"按下 %","11px","fg-muted",0);
                        if (j) st(label,"margin-left","8px");
                        ui_widget_append(edit,label);
                        touch_inputs[i*2+j]=mon_small_input("","44px");
                        ui_widget_append(edit,touch_inputs[i*2+j]);
                }
                ui_widget_append(item,edit);
                ui_widget_append(cards, item);
        }
        ui_widget_append(g_mon_touch_panel, cards);
        ui_widget_t *bar=theme_box("pp-row");
        st(bar,"margin-top","5px");
        const char *actions[]={"填入当前值","默认 15/5","写入阈值"};
        for(int i=0;i<3;i++){
                ui_widget_t *btn=make_action_button(actions[i],touch_edit,(void *)(intptr_t)i,NULL);
                st(btn,"margin-right","6px");
                ui_widget_append(bar,btn);
        }
        touch_feedback=make_text("先填入当前值，再调整。仅更新设备配置。","12px","fg-muted",0);
        st(touch_feedback,"flex-shrink","1");
        ui_widget_append(bar,touch_feedback);
        ui_widget_append(g_mon_touch_panel,bar);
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
        g_mon_head = head;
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
        g_mon_toolbar = head_btns;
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
        btn = make_action_button("运行日志", on_mon_open_log, NULL, &bl);
        st(btn, "height", "30px");
        st(btn, "padding", "0px 10px");
        st(btn, "margin-right", "6px");
        if (bl) st(bl, "font-size", "13px");
        ui_widget_append(head_btns, btn);
        btn = make_action_button("重新读取", on_mon_reload, NULL, &bl);
        st(btn, "height", "30px");
        st(btn, "padding", "0px 10px");
        if (bl) st(bl, "font-size", "13px");
        ui_widget_append(head_btns, btn);
        btn = make_action_button("保存配置", on_mon_apply_settings, NULL, &bl);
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

        ui_widget_on(g_mon_graph, "click", on_mon_graph_click, NULL);
        ui_widget_on(g_mon_graph, "mousewheel", on_mon_graph_wheel, NULL);
        ui_widget_on(g_mon_graph, "mousemove", on_mon_graph_move, NULL);
        ui_widget_on(g_mon_graph, "mouseup", on_mon_graph_up, NULL);
        ui_widget_on(g_mon_nodes_layer, "mousemove", on_mon_graph_move, NULL);
        ui_widget_on(g_mon_nodes_layer, "mouseup", on_mon_graph_up, NULL);

        hint = make_text("拖动标题移动节点 · 滚轮平移 · Shift + 滚轮横移",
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

        g_mon_sim_popup = theme_box("pp-column");
        st(g_mon_sim_popup, "position", "absolute");
        st(g_mon_sim_popup, "left", "0px");
        st(g_mon_sim_popup, "top", "38px");
        st(g_mon_sim_popup, "width", "100%");
        st(g_mon_sim_popup, "height", "86%");
        st(g_mon_sim_popup, "display", "none");
        st(g_mon_sim_popup, "padding", "12px");
        st(g_mon_sim_popup, "border-radius", "12px");
        set_paint(g_mon_sim_popup, "fill-surface");
        set_paint(g_mon_sim_popup, "edge-panel");
        set_paint(g_mon_sim_popup, "shadow-popup");
        ui_widget_append(page, g_mon_sim_popup);

        ui_widget_t *log_header = theme_box("pp-row");
        st(log_header, "height", "38px");
        st(log_header, "flex-shrink", "0");
        g_mon_log_title = make_text("插件运行日志", "18px", "fg-title", 1);
        ui_widget_add_class(g_mon_log_title, "pp-fill");
        ui_widget_append(log_header, g_mon_log_title);
        ui_widget_t *log_close = make_action_button("关闭", on_mon_sim_close,
                                                    NULL, &g_mon_log_close_label);
        st(log_close, "height", "30px");
        ui_widget_append(log_header, log_close);
        ui_widget_append(g_mon_sim_popup, log_header);

        static const char *const filters[] = {"全部", "串口", "插件", "问题"};
        ui_widget_t *log_tools = theme_box("pp-row");
        st(log_tools, "margin", "5px 0 8px");
        st(log_tools, "flex-shrink", "0");
        for (int i = 0; i < 4; i++) {
                g_mon_log_filters[i] = make_action_button(filters[i], on_mon_log_filter,
                                                        (void *)(intptr_t)i, NULL);
                st(g_mon_log_filters[i], "height", "30px");
                st(g_mon_log_filters[i], "padding", "0px 8px");
                st(g_mon_log_filters[i], "margin-right", "5px");
                ui_widget_append(log_tools, g_mon_log_filters[i]);
        }
        ui_widget_t *spacer = ui_create_widget(NULL);
        ui_widget_add_class(spacer, "pp-fill");
        ui_widget_append(log_tools, spacer);
        ui_widget_t *follow = make_action_button("暂停跟随", on_mon_log_follow,
                                                NULL, &g_mon_log_follow_label);
        st(follow, "height", "30px");
        ui_widget_append(log_tools, follow);
        ui_widget_t *copy = make_action_button("复制日志", on_mon_log_copy, NULL, NULL);
        st(copy, "height", "30px");
        st(copy, "margin-left", "6px");
        ui_widget_append(log_tools, copy);
        ui_widget_append(g_mon_sim_popup, log_tools);

        make_scroll_box(g_mon_sim_popup, &g_mon_log_scroll);
        set_paint(g_mon_log_scroll.view, "fill-workspace");
        set_paint(g_mon_log_scroll.view, "edge-panel");
        st(g_mon_log_scroll.view, "border-radius", "8px");
        ui_widget_on(g_mon_log_scroll.view, "mousewheel", on_mon_log_wheel, &g_mon_log_scroll);
        g_mon_log_info = make_text("暂无日志", "12px", "fg-muted", 0);
        st(g_mon_log_info, "margin-top", "8px");
        st(g_mon_log_info, "flex-shrink", "0");
        ui_widget_append(g_mon_sim_popup, g_mon_log_info);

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

int app_ui_titlebar_hit(float x, float y)
{
        ui_widget_t *area = g_ed_open || g_editor_standalone ? editor_drag_area : main_drag_area;
        float left, top;
        if (!area) return 0;
        ui_widget_get_offset(area, NULL, &left, &top);
        return x >= left && y >= top && x < left + area->border_box.width &&
               y < top + area->border_box.height;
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

/* LCUI measures a wrapped row as one line inside the editor's flex column.
 * Reserve the full height using the actual thumbnail and label widths. */
static void ed_fit_choices(ui_widget_t *list, int *previous)
{
        if (!list || list->content_box.width <= 0) return;
        float used = 0;
        int rows = 1;
        for (int i = 0; ; ++i) {
                ui_widget_t *button = ui_widget_get_child(list, i);
                if (!button) break;
                float width = button->outer_box.width;
                if (used > 0 && used + width > list->content_box.width) {
                        ++rows;
                        used = 0;
                }
                used += width;
        }
        int height = rows * 31;
        if (*previous != height) {
                *previous = height;
                char size[24];
                snprintf(size, sizeof(size), "%dpx", height);
                st(list, "min-height", size);
        }
}

static void editor_scroll_frame(void)
{
        static ui_widget_t *last_view;
        static float last_height;
        if (!g_ed_open || !g_editor_scroll.view) {
                last_view = NULL;
                return;
        }
        for (int i = 0; i < g_ed_choice_count; ++i)
                ed_fit_choices(g_ed_choice_rows[i].row, &g_ed_choice_rows[i].height);
        ui_widget_t *view = g_editor_scroll.view;
        if (view != last_view || view->content_box.height != last_height) {
                last_view = view;
                last_height = view->content_box.height;
                scroll_box_move(&g_editor_scroll, false);
        }
}

static int bound_size(int value, int min, int max)
{
        return value < min ? min : value > max ? max : value;
}

static void fit_initial_window_to_display(int *width, int *height)
{
        HWND hwnd = app_window_hwnd();
        MONITORINFO monitor = { .cbSize = sizeof(monitor) };
        int max_width = 3000, max_height = 2000;
        if (hwnd && GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST),
                                    &monitor)) {
                int dpi = app_window_dpi();
                max_width = MulDiv(monitor.rcWork.right - monitor.rcWork.left, 96, dpi);
                max_height = MulDiv(monitor.rcWork.bottom - monitor.rcWork.top, 96, dpi);
        }
        if (max_width < APP_MIN_WINDOW_WIDTH) max_width = APP_MIN_WINDOW_WIDTH;
        if (max_height < APP_MIN_WINDOW_HEIGHT) max_height = APP_MIN_WINDOW_HEIGHT;
        *width = bound_size(*width, APP_MIN_WINDOW_WIDTH, max_width);
        *height = bound_size(*height, APP_MIN_WINDOW_HEIGHT, max_height);
}

static void layout_px(ui_widget_t *widget, const char *property, int value)
{
        char text[24];
        snprintf(text, sizeof(text), "%dpx", value);
        st(widget, property, text);
}

static int fit_preview_canvas(ui_widget_t *canvas, int max_side)
{
        if (!canvas || !canvas->parent) return 0;
        ui_widget_t *panel = canvas->parent;
        if (panel->content_box.width < 1 || panel->content_box.height < 1) return 0;
        float height = panel->content_box.height;
        for (size_t i = 0; ; i++) {
                ui_widget_t *child = ui_widget_get_child(panel, i);
                if (!child) break;
                if (child != canvas && ui_widget_is_visible(child)) {
                        height -= child->outer_box.height;
                }
        }
        int side = bound_size((int)(panel->content_box.width < height ?
                                   panel->content_box.width : height), 140, max_side);
        if (canvas->border_box.width != (float)side ||
            canvas->border_box.height != (float)side) {
                layout_px(canvas, "width", side);
                layout_px(canvas, "height", side);
        }
        return side;
}

static void resize_main_layout(int width, int height)
{
        const bool compact = width < 1020;
        const bool short_window = height < 650;
        const int nav_width = compact ? 132 : 196;
        const int side_padding = compact ? 16 : 32;
        const int top_padding = short_window ? 12 : 20;
        const int resource_width = bound_size((width - nav_width) * 29 / 100,
                                             compact ? 194 : 230, 300);
        char padding[48];

        layout_px(g_sidebar, "width", nav_width);
        st(g_sidebar, "padding", compact ? "14px 8px 12px" : "20px 12px 16px");
        for (int i = 0; i < NAV_COUNT; i++) {
                nav_item_t *nav = &g_nav[i];
                st(nav->btn, "padding", compact ? "0 6px" : "0 10px");
                st(nav->label, "font-size", compact ? "13px" : "15px");
                st(nav->marker, "margin-right", compact ? "6px" : "12px");
                st(nav->icon, "margin-right", compact ? "6px" : "9px");
        }
        if (g_sidebar_editor_label) {
                st(g_sidebar_editor_label, "font-size", compact ? "12px" : "14px");
                ui_text_set_content(g_sidebar_editor_label, compact ? "指令编辑" : "指令编辑器");
        }
        snprintf(padding, sizeof(padding), "%dpx %dpx", top_padding, side_padding);
        for (int i = 0; i < NAV_COUNT; i++) {
                st(g_pages[i], "padding", padding);
        }
        st(g_pages[PAGE_MON], "padding", short_window ? "12px 14px" : "18px 20px");
        for (int i = 0; i < 3; i++) {
                layout_px(g_resource_panels[i], "width", i == 1 && resource_width < 222 ? 222 : resource_width);
                layout_px(g_workspace_stats[i], "height", short_window ? 76 : 88);
                st(g_workspace_stats[i], "padding", short_window ? "8px 12px" : "12px 16px");
        }
        layout_px(g_mon_inspector_view, "width",
                  bound_size((width - nav_width) * 26 / 100, compact ? 210 : 238, 310));
        bool stacked = width - nav_width - 28 < 620;
        st(g_mon_head, "flex-direction", stacked ? "column" : "row");
        st(g_mon_toolbar, "margin-left", stacked ? "0px" : "12px");
        st(g_mon_toolbar, "margin-top", stacked ? "6px" : "0px");
        int log_top = stacked ? 94 : 56;
        layout_px(g_mon_sim_popup, "left", 12);
        layout_px(g_mon_sim_popup, "top", log_top);
        layout_px(g_mon_sim_popup, "width", width - nav_width - 24);
        layout_px(g_mon_sim_popup, "height", height - 52 - log_top - 18);
        layout_px(g_workspace_hero, "height", bound_size(height * 30 / 100, 160, 284));
        int screen_size = bound_size(height * 22 / 100, 116, 210);
        layout_px(g_workspace_screen, "width", screen_size);
        layout_px(g_workspace_screen, "height", screen_size);
}

static void responsive_layout_frame(void)
{
        static uint64_t last_layout_change;
        static int last_dpi;
        static int last_page = -1;
        static int inspected_preview_pixels;
        static bool settle_pending;
        int width, height;

        if (g_editor_standalone || !g_sidebar) return;
        app_window_get_client_size(&width, &height);
        if (width <= 0 || height <= 0 || IsIconic(app_window_hwnd())) return;
        int dpi = app_window_dpi();
        uint64_t now = GetTickCount64();
        if (width != g_layout_width || height != g_layout_height ||
            g_active_page != last_page || dpi != last_dpi) {
                if (width != g_layout_width || height != g_layout_height) {
                        resize_main_layout(width, height);
                }
                g_layout_width = width;
                g_layout_height = height;
                last_dpi = dpi;
                last_page = g_active_page;
                last_layout_change = now;
                settle_pending = true;
                inspected_preview_pixels = 0;
        }
        if (g_active_page == PAGE_ANIM) {
                if (g_anim_tab == 0) fit_preview_canvas(g_preview_canvas, 620);
                else fit_preview_canvas(g_make_canvas, 570);
        } else if (g_active_page == PAGE_RES) {
                fit_preview_canvas(g_event_canvas, 570);
        } else if (g_active_page == PAGE_UI) {
                int side = fit_preview_canvas(g_ui_canvas, 620);
                if (side > 0 && side != g_ui_canvas_side) {
                        g_ui_canvas_side = side;
                        last_layout_change = now;
                }
                int pixels = MulDiv(g_ui_canvas_side, dpi, 96);
                if (g_ui_bitmap[0] && g_ui_sel >= 0 &&
                    abs(pixels - g_ui_preview_pixels) >= 4 &&
                    inspected_preview_pixels != pixels && now - last_layout_change >= 140) {
                        inspected_preview_pixels = pixels;
                        if (g_meter_open && g_meter_preview_valid) {
                                render_ui_preview(g_ui_sel, &g_meter_preview);
                        } else {
                                render_ui(g_ui_sel);
                        }
                }
        }
        if (!settle_pending || now - last_layout_change < 140) return;
        settle_pending = false;
        if (g_active_page == PAGE_ANIM && g_anim_tab == 0) {
                scroll_box_move(&g_anim_list_scroll, false);
        } else if (g_active_page == PAGE_ANIM) {
                scroll_box_move(&g_make_settings_scroll, false);
        } else if (g_active_page == PAGE_UI) {
                scroll_box_move(&g_ui_list_scroll, false);
                if (g_meter_open) g_meter_reveal_pending = true;
        } else if (g_active_page == PAGE_RES) {
                event_list_clamp_scroll();
        } else if (g_active_page == PAGE_MON) {
                mon_inspector_clamp_scroll();
                mon_clamp_graph_pan();
                if (g_mon_log_open) g_mon_log_scroll_pending = true;
        }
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
                fit_initial_window_to_display(&win_w, &win_h);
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
        main_drag_area = title_drag;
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

        ui_widget_append(topbar, make_theme_button(&g_theme_label, &g_theme_icon));
        conn_chip = theme_box("pp-row");
        st(conn_chip, "height", "28px");
        st(conn_chip, "margin-right", "14px");
        st(conn_chip, "padding", "0px 10px");
        st(conn_chip, "flex-shrink", "0");
        set_paint(conn_chip, "fill-raised");
        st(conn_chip, "border-radius", "8px");
        ui_widget_on(conn_chip, "click", on_nav_click, (void *)(intptr_t)PAGE_DEVICE);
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
        g_sidebar = sidebar;
        ui_widget_add_class(sidebar, "pp-sidebar");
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
        build_device_page(g_pages[PAGE_DEVICE]);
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

        build_editor_page();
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
        wchar_t temp[MAX_PATH];
        DWORD temp_length = GetTempPathW(MAX_PATH, temp);
        if (temp_length > 0 && temp_length < MAX_PATH &&
            swprintf(g_preview_dir, MAX_PATH, L"%lsPlugPetEditor-%lu", temp,
                     (unsigned long)GetCurrentProcessId()) >= 0) {
                CreateDirectoryW(g_preview_dir, NULL);
        }
        espcfg_load(g_sdcard, err, sizeof(err));

        init_theme();
        ui_widget_set_title(ui_root(), L"指令编辑器");
        int width = 1100, height = 800;
        fit_initial_window_to_display(&width, &height);
        ui_widget_resize(ui_root(), width, height);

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
        g_ed_open = true;
        g_ed_cmd[0] = '\0';
        g_ed_target = -1;
        ed_defaults();
        ed_build_chrome();
        ed_build_content();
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
        ed_release_sa_frames();
        free(cfg_bytes);
        cfg_bytes = NULL;
        esp_link_observe_lines(NULL);
        main_drag_area = editor_drag_area = NULL;
        if (g_frame_req >= 0) {
                lcui_cancel_frame(g_frame_req);
                g_frame_req = -1;
        }
        save_window_size(true);
        if (g_editor_standalone && g_preview_dir[0]) {
                anim_build_t preview = {0};
                wcscpy(preview.esp_dir, g_preview_dir);
                animtools_discard_build(&preview);
        }
        if (g_build_valid) {
                stop_playback();
                animtools_discard_build(&g_build);
                animtools_discard_build(&g_make_edit);
        }
        mon_uninstall_key_hook();
        monrun_stop();
        moncfg_free(&g_moncfg);
        if (g_workspace_bmp[0]) {
                DeleteFileW(g_workspace_bmp);
        }
        if (g_ui_bitmap[0]) DeleteFileW(g_ui_bitmap);
        for (int i = 0; i < ESPCFG_MAX_ANIMS; i++) {
                if (g_anim_thumbnails[i].bitmap[0]) DeleteFileW(g_anim_thumbnails[i].bitmap);
        }
        esp_link_close();
}
