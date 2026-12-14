/*
 * app/espcfg.h -- ESP32 sdcard 配置加载/解析/写回
 */
#ifndef PCASSIST_ESPCFG_H
#define PCASSIST_ESPCFG_H

#include <stdbool.h>
#include <stddef.h>
#include <wchar.h>

#define ESPCFG_MAX_ANIMS 16
#define ESPCFG_MAX_UIS 16
#define ESPCFG_EVENT_COUNT 13

typedef struct event_info {
        const char *key;
        const char *label;
        char value[512];        /* 原始 [cmd],[cmd] 文本 */
} event_info_t;

typedef struct anim_info {
        int index;              /* [anim:X] 的 X */
        char name[64];
        char dir[128];          /* 相对 sdcard，例如 anim/neco_fly */
        char prefix[64];        /* 帧文件名前缀，默认 dir 最后一级 */
        int start;              /* 起始帧号，默认 0 */
        int frames;
        int w, h, t;
        int x, y;              /* INT_MIN selects device centering. */
} anim_info_t;

typedef struct ui_info {
        int index;              /* [ui:X] 的 X */
        char name[64];
        char dir[128];          /* 描述文件相对路径，例如 ui/clock.txt */
        char lab[128];          /* 旧写法 lab= 文本 */
        int lv;
} ui_info_t;

#define ESPCFG_MAX_METERS 24
typedef struct ui_meter {
        int first_line, next_line;
        bool arc;
        int min, max, value;
} ui_meter_t;

int espcfg_read_meters(const ui_info_t *ui, ui_meter_t meters[ESPCFG_MAX_METERS]);
bool espcfg_save_meter(const ui_info_t *ui, int index, const ui_meter_t *previous,
                       int min, int max, int value, char *err, size_t cap);

/* 加载/重置 sdcard；msg 返回简短结果/错误。 */
bool espcfg_load(const wchar_t *sdcard, char *msg, size_t cap);
bool espcfg_reset(const wchar_t *sdcard, char *msg, size_t cap);

bool espcfg_ready(void);
unsigned espcfg_patch_touch(char *config, const int values[6]);
const wchar_t *espcfg_sdcard(void);
int espcfg_anim_count(void);
const anim_info_t *espcfg_anim(int i);
int espcfg_find_anim(int index);

int espcfg_ui_count(void);
const ui_info_t *espcfg_ui(int i);
int espcfg_find_ui(int index);

/* 从配置移除 UI，保留资源文件。 */
bool espcfg_delete_ui(int ui_index, char *err, size_t cap);

/* 描述文件绝对路径（dir 为空返回 false）。 */
bool espcfg_ui_file_path(const ui_info_t *u, wchar_t *out, size_t cap);

/* [always] 常加载项（ul:all 不会清除）。 */
bool espcfg_is_pinned(const char *cls, int num);

/* [event] 13 个用户事件的绑定值。 */
int espcfg_event_count(void);
const event_info_t *espcfg_event(int i);
/* 追加一条动作（固件单条上限 80 字符，每个事件最多 4 条）。 */
bool espcfg_event_append(int i, const char *cmd, char *err, size_t cap);
/* 直接覆盖某个事件的绑定值（不含外层 [event]）。 */
/* NULL entries leave the corresponding event untouched. */
bool espcfg_events_save(const char *const values[], char *err, size_t cap);
bool espcfg_event_set(int i, const char *value, char *err, size_t cap);

/* 把播放间隔或 UI 图层写回 config.txt。 */
bool espcfg_save_animation(int anim_index, int t, const char *name, char *err, size_t cap);

bool espcfg_save_ui_layer(int index, int layer, char *err, size_t cap);

/* 从配置移除动画，保留资源文件。 */
bool espcfg_delete_anim(int anim_index, char *err, size_t cap);

/* 新增一个 [anim:N] 段，返回索引，失败返回 -1。 */
int espcfg_add_anim(const char *name, int frames, int w, int h, int t,
                    char *err, size_t cap);

/* 构造第 frame 帧的 .espimg 绝对路径。 */
bool espcfg_frame_path(const anim_info_t *a, int frame, wchar_t *out,
                       size_t cap);

#endif /* PCASSIST_ESPCFG_H */
