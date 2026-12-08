/*
 * app/espcfg.c -- ESP32 sdcard 配置模型
 *
 * 负责加载/重置 <exe>\sdcard，解析 config.txt 的 [anim:X] / [ui:X] 段，
 * 以及把播放间隔/删除/新增动画、删除 UI 写回 config.txt。
 */
#include "espcfg.h"

#include <windows.h>

#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CFG_MAX_LINES 2048

typedef struct line_list {
        char **items;
        int count;
        int cap;
} line_list_t;

static wchar_t g_sdcard[MAX_PATH];
static bool g_ready;
static anim_info_t g_anims[ESPCFG_MAX_ANIMS];
static int g_anim_count;
static ui_info_t g_uis[ESPCFG_MAX_UIS];
static int g_ui_count;
static bool g_pinned_anim[ESPCFG_MAX_ANIMS];
static bool g_pinned_img[8];
static bool g_pinned_ui[ESPCFG_MAX_UIS];
static event_info_t g_events[ESPCFG_EVENT_COUNT] = {
    {"touchLU", "左键抬起", ""},
    {"touchLD", "左键按下", ""},
    {"touchLB", "左键返回", ""},
    {"touchLO", "左键结束", ""},
    {"touchMU", "中键抬起", ""},
    {"touchMD", "中键按下", ""},
    {"touchMB", "中键返回", ""},
    {"touchMO", "中键结束", ""},
    {"touchRU", "右键抬起", ""},
    {"touchRD", "右键按下", ""},
    {"touchRB", "右键返回", ""},
    {"touchRO", "右键结束", ""},
    {"upSD", "SD 更新完成", ""},
};

static bool u8_to_w(const char *s, wchar_t *out, int cap)
{
        if (s == NULL) {
                out[0] = L'\0';
                return true;
        }
        return MultiByteToWideChar(CP_UTF8, 0, s, -1, out, cap) > 0;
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

static char *trim(char *s)
{
        char *end;

        while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') {
                s++;
        }
        end = s + strlen(s);
        while (end > s) {
                char c = end[-1];
                if (c != ' ' && c != '\t' && c != '\r' && c != '\n') {
                        break;
                }
                end--;
        }
        *end = '\0';
        return s;
}

static const char *path_basename(const char *path)
{
        const char *a = strrchr(path, '\\');
        const char *b = strrchr(path, '/');

        if (a == NULL || (b != NULL && b > a)) {
                a = b;
        }
        return a ? a + 1 : path;
}

static void join_path(wchar_t *out, size_t cap, const wchar_t *base,
                      const wchar_t *rel)
{
        swprintf(out, cap, L"%ls\\%ls", base, rel);
}

static bool ensure_dir(const wchar_t *path)
{
        if (CreateDirectoryW(path, NULL)) {
                return true;
        }
        return GetLastError() == ERROR_ALREADY_EXISTS;
}

static bool delete_tree(const wchar_t *path)
{
        wchar_t pattern[MAX_PATH];
        WIN32_FIND_DATAW fd;
        HANDLE h;

        swprintf(pattern, MAX_PATH, L"%ls\\*", path);
        h = FindFirstFileW(pattern, &fd);
        if (h == INVALID_HANDLE_VALUE) {
                return GetLastError() == ERROR_FILE_NOT_FOUND ||
                       GetLastError() == ERROR_PATH_NOT_FOUND;
        }
        do {
                wchar_t child[MAX_PATH];
                DWORD attr;

                if (wcscmp(fd.cFileName, L".") == 0 ||
                    wcscmp(fd.cFileName, L"..") == 0) {
                        continue;
                }
                swprintf(child, MAX_PATH, L"%ls\\%ls", path, fd.cFileName);
                attr = fd.dwFileAttributes;
                if (attr & FILE_ATTRIBUTE_DIRECTORY) {
                        delete_tree(child);
                } else {
                        SetFileAttributesW(child, FILE_ATTRIBUTE_NORMAL);
                        DeleteFileW(child);
                }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
        return RemoveDirectoryW(path) != 0;
}

static int count_files(const wchar_t *dir, const wchar_t *ext)
{
        wchar_t pattern[MAX_PATH];
        WIN32_FIND_DATAW fd;
        HANDLE h;
        int n = 0;

        if (ext != NULL && *ext != L'\0') {
                swprintf(pattern, MAX_PATH, L"%ls\\*%ls", dir, ext);
        } else {
                swprintf(pattern, MAX_PATH, L"%ls\\*", dir);
        }
        h = FindFirstFileW(pattern, &fd);
        if (h == INVALID_HANDLE_VALUE) {
                return 0;
        }
        do {
                if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
                        n++;
                }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
        return n;
}

/* ---------------- 行编辑 ---------------- */

static void ll_free(line_list_t *ll)
{
        int i;

        for (i = 0; i < ll->count; i++) {
                free(ll->items[i]);
        }
        free(ll->items);
        memset(ll, 0, sizeof(*ll));
}

static bool ll_add(line_list_t *ll, const char *line)
{
        char *copy;

        if (ll->count >= ll->cap) {
                int cap = ll->cap ? ll->cap * 2 : 64;
                char **items = (char **)realloc(
                    ll->items, sizeof(char *) * (size_t)cap);
                if (items == NULL) {
                        return false;
                }
                ll->items = items;
                ll->cap = cap;
        }
        copy = (char *)malloc(strlen(line) + 1);
        if (copy == NULL) {
                return false;
        }
        strcpy(copy, line);
        ll->items[ll->count++] = copy;
        return true;
}

static bool ll_insert(line_list_t *ll, int pos, const char *line)
{
        char *copy;

        if (pos < 0 || pos > ll->count) {
                return false;
        }
        if (ll->count >= ll->cap) {
                int cap = ll->cap ? ll->cap * 2 : 64;
                char **items = (char **)realloc(
                    ll->items, sizeof(char *) * (size_t)cap);
                if (items == NULL) {
                        return false;
                }
                ll->items = items;
                ll->cap = cap;
        }
        copy = (char *)malloc(strlen(line) + 1);
        if (copy == NULL) {
                return false;
        }
        strcpy(copy, line);
        memmove(&ll->items[pos + 1], &ll->items[pos],
                sizeof(char *) * (size_t)(ll->count - pos));
        ll->items[pos] = copy;
        ll->count++;
        return true;
}

static bool read_lines(const wchar_t *path, line_list_t *ll)
{
        FILE *fp;
        char buf[1024];

        memset(ll, 0, sizeof(*ll));
        fp = _wfopen(path, L"rb");
        if (fp == NULL) {
                return false;
        }
        while (fgets(buf, sizeof(buf), fp) != NULL) {
                size_t n = strlen(buf);
                while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == '\r')) {
                        buf[--n] = '\0';
                }
                if (!ll_add(ll, buf)) {
                        break;
                }
        }
        fclose(fp);
        return true;
}

static bool write_lines(const wchar_t *path, line_list_t *ll)
{
        FILE *fp;
        int i;

        fp = _wfopen(path, L"wb");
        if (fp == NULL) {
                return false;
        }
        for (i = 0; i < ll->count; i++) {
                fputs(ll->items[i], fp);
                fputs("\r\n", fp);
        }
        fclose(fp);
        return true;
}

/* 返回 [tag:N] 段的范围 [start,end)；找不到返回 false。 */
static bool find_tagged_section(line_list_t *ll, const char *tag, int index,
                                int *start, int *end)
{
        char want[32];
        int i;

        snprintf(want, sizeof(want), "[%s:%d]", tag, index);
        for (i = 0; i < ll->count; i++) {
                if (strcmp(trim(ll->items[i]), want) == 0) {
                        int j;
                        *start = i;
                        for (j = i + 1; j < ll->count; j++) {
                                char *t = trim(ll->items[j]);
                                if (t[0] == '[') {
                                        break;
                                }
                        }
                        *end = j;
                        return true;
                }
        }
        return false;
}

static bool find_section(line_list_t *ll, int index, int *start, int *end)
{
        return find_tagged_section(ll, "anim", index, start, end);
}

static bool find_ui_section(line_list_t *ll, int index, int *start, int *end)
{
        return find_tagged_section(ll, "ui", index, start, end);
}

/* 删除段后检查是否还有别的 [ui:X] 引用同一 dir。 */
static bool ui_dir_referenced(line_list_t *ll, const char *dir)
{
        int i;
        bool in_ui = false;

        for (i = 0; i < ll->count; i++) {
                char *t = trim(ll->items[i]);

                if (t[0] == '[') {
                        in_ui = strncmp(t, "[ui:", 4) == 0;
                        continue;
                }
                if (in_ui && strncmp(t, "dir=", 4) == 0 &&
                    strcmp(trim(t + 4), dir) == 0) {
                        return true;
                }
        }
        return false;
}

static int next_free_index(line_list_t *ll)
{
        bool used[16] = {false};
        int i;

        for (i = 0; i < ll->count; i++) {
                int idx;
                if (sscanf(trim(ll->items[i]), "[anim:%d]", &idx) == 1 &&
                    idx >= 0 && idx < 16) {
                        used[idx] = true;
                }
        }
        for (i = 0; i < 16; i++) {
                if (!used[i]) {
                        return i;
                }
        }
        return -1;
}

/* 查找 name= 对应的 anim 索引。 */
static int find_index_by_name(line_list_t *ll, const char *name)
{
        int i;
        int current = -1;

        for (i = 0; i < ll->count; i++) {
                char *t = trim(ll->items[i]);
                int idx;

                if (sscanf(t, "[anim:%d]", &idx) == 1) {
                        current = idx;
                        continue;
                }
                if (t[0] == '[') {
                        current = -1;
                        continue;
                }
                if (current >= 0 && strncmp(t, "name=", 5) == 0) {
                        if (strcmp(trim(t + 5), name) == 0) {
                                return current;
                        }
                }
        }
        return -1;
}

/* ---------------- 加载/重置 ---------------- */

static void events_reset(void)
{
        int i;

        for (i = 0; i < ESPCFG_EVENT_COUNT; i++) {
                g_events[i].value[0] = '\0';
        }
}

static void event_parse_line(char *s)
{
        int i;

        for (i = 0; i < ESPCFG_EVENT_COUNT; i++) {
                size_t n = strlen(g_events[i].key);

                if (strncmp(s, g_events[i].key, n) == 0 && s[n] == '=') {
                        snprintf(g_events[i].value,
                                 sizeof(g_events[i].value), "%s",
                                 trim(s + n + 1));
                        return;
                }
        }
}

static void parse_always_list(const char *v)
{
        const char *p = v;

        while (p && *p) {
                while (*p == ' ' || *p == '	' || *p == ',') {
                        p++;
                }
                if (strncmp(p, "anim:", 5) == 0) {
                        int n = atoi(p + 5);
                        if (n >= 0 && n < ESPCFG_MAX_ANIMS) {
                                g_pinned_anim[n] = true;
                        }
                } else if (strncmp(p, "img:", 4) == 0) {
                        int n = atoi(p + 4);
                        if (n >= 0 && n < 8) {
                                g_pinned_img[n] = true;
                        }
                } else if (strncmp(p, "ui:", 3) == 0) {
                        int n = atoi(p + 3);
                        if (n >= 0 && n < ESPCFG_MAX_UIS) {
                                g_pinned_ui[n] = true;
                        }
                }
                while (*p && *p != ',' && *p != ' ' && *p != '	') {
                        p++;
                }
        }
}

bool espcfg_is_pinned(const char *cls, int num)
{
        if (cls == NULL) {
                return false;
        }
        if (strcmp(cls, "anim") == 0) {
                return num >= 0 && num < ESPCFG_MAX_ANIMS && g_pinned_anim[num];
        }
        if (strcmp(cls, "img") == 0) {
                return num >= 0 && num < 8 && g_pinned_img[num];
        }
        if (strcmp(cls, "ui") == 0) {
                return num >= 0 && num < ESPCFG_MAX_UIS && g_pinned_ui[num];
        }
        return false;
}

static void finalize_anim(anim_info_t *a)
{
        if (a->dir[0] == '\0') {
                return;
        }
        if (a->prefix[0] == '\0') {
                snprintf(a->prefix, sizeof(a->prefix), "%s",
                         path_basename(a->dir));
        }
        if (a->frames < 0) {
                a->frames = 0;
        }
        if (g_anim_count < ESPCFG_MAX_ANIMS) {
                g_anims[g_anim_count++] = *a;
        }
}

static void finalize_ui(ui_info_t *u)
{
        if (g_ui_count < ESPCFG_MAX_UIS) {
                g_uis[g_ui_count++] = *u;
        }
}

bool espcfg_load(const wchar_t *sdcard, char *msg, size_t cap)
{
        wchar_t cfg[MAX_PATH];
        FILE *fp;
        char line[512];
        anim_info_t cur;
        ui_info_t ucur;
        bool in_anim = false;
        bool in_ui = false;
        bool in_event = false;
        bool in_always = false;
        int ui_count = 0;
        int img_count = 0;
        int font_count;

        g_anim_count = 0;
        g_ui_count = 0;
        memset(g_pinned_anim, 0, sizeof(g_pinned_anim));
        memset(g_pinned_img, 0, sizeof(g_pinned_img));
        memset(g_pinned_ui, 0, sizeof(g_pinned_ui));
        events_reset();
        g_ready = false;
        wcsncpy(g_sdcard, sdcard, MAX_PATH - 1);
        g_sdcard[MAX_PATH - 1] = L'\0';

        join_path(cfg, MAX_PATH, sdcard, L"config.txt");
        fp = _wfopen(cfg, L"rb");
        if (fp == NULL) {
                if (msg) {
                        snprintf(msg, cap, "未找到 sdcard\\config.txt。请选择「重置配置」生成基础模板。");
                }
                return false;
        }

        memset(&cur, 0, sizeof(cur));
        memset(&ucur, 0, sizeof(ucur));
        cur.start = 0;
        while (fgets(line, sizeof(line), fp) != NULL) {
                char *s = trim(line);
                int idx;

                if (s[0] == '[') {
                        if (in_anim) {
                                finalize_anim(&cur);
                                memset(&cur, 0, sizeof(cur));
                                cur.start = 0;
                                in_anim = false;
                        }
                        if (in_ui) {
                                finalize_ui(&ucur);
                                memset(&ucur, 0, sizeof(ucur));
                                in_ui = false;
                        }
                        in_event = false;
                        in_always = false;
                        if (sscanf(s, "[anim:%d]", &idx) == 1) {
                                cur.index = idx;
                                in_anim = true;
                        } else if (sscanf(s, "[ui:%d]", &idx) == 1) {
                                ucur.index = idx;
                                in_ui = true;
                        } else if (strcmp(s, "[event]") == 0) {
                                in_event = true;
                        } else if (strcmp(s, "[always]") == 0) {
                                in_always = true;
                        } else if (strncmp(s, "[img:", 5) == 0) {
                                img_count++;
                        }
                        continue;
                }
                if (s[0] == '#' || s[0] == ';') {
                        continue;
                }
                if (in_always) {
                        if (strncmp(s, "lab=", 4) == 0) {
                                parse_always_list(trim(s + 4));
                        }
                } else if (in_event) {
                        event_parse_line(s);
                } else if (in_anim) {
                        if (strncmp(s, "name=", 5) == 0) {
                                snprintf(cur.name, sizeof(cur.name), "%s",
                                         trim(s + 5));
                        } else if (strncmp(s, "dir=", 4) == 0) {
                                snprintf(cur.dir, sizeof(cur.dir), "%s",
                                         trim(s + 4));
                        } else if (strncmp(s, "prefix=", 7) == 0) {
                                snprintf(cur.prefix, sizeof(cur.prefix), "%s",
                                         trim(s + 7));
                        } else if (strncmp(s, "start=", 6) == 0) {
                                cur.start = atoi(trim(s + 6));
                        } else if (strncmp(s, "frames=", 7) == 0) {
                                cur.frames = atoi(trim(s + 7));
                        } else if (strncmp(s, "w=", 2) == 0) {
                                cur.w = atoi(trim(s + 2));
                        } else if (strncmp(s, "h=", 2) == 0) {
                                cur.h = atoi(trim(s + 2));
                        } else if (strncmp(s, "t=", 2) == 0) {
                                cur.t = atoi(trim(s + 2));
                        }
                } else if (in_ui) {
                        if (strncmp(s, "name=", 5) == 0) {
                                snprintf(ucur.name, sizeof(ucur.name), "%s",
                                         trim(s + 5));
                        } else if (strncmp(s, "dir=", 4) == 0) {
                                snprintf(ucur.dir, sizeof(ucur.dir), "%s",
                                         trim(s + 4));
                        } else if (strncmp(s, "lab=", 4) == 0) {
                                snprintf(ucur.lab, sizeof(ucur.lab), "%s",
                                         trim(s + 4));
                        } else if (strncmp(s, "lv=", 3) == 0) {
                                ucur.lv = atoi(trim(s + 3));
                        }
                }
        }
        if (in_anim) {
                finalize_anim(&cur);
        }
        if (in_ui) {
                finalize_ui(&ucur);
        }
        fclose(fp);

        ui_count = g_ui_count;
        {
                wchar_t dir[MAX_PATH];
                join_path(dir, MAX_PATH, sdcard, L"img");
                img_count = count_files(dir, NULL);
                join_path(dir, MAX_PATH, sdcard, L"fonts");
                font_count = count_files(dir, NULL);
        }

        g_ready = true;
        if (msg) {
                char path_u8[MAX_PATH * 3];
                w_to_u8(sdcard, path_u8, sizeof(path_u8));
                snprintf(msg, cap,
                         "已加载 %s\n动画 %d 个，UI %d 个，图片 %d 个，字体 %d 个。",
                         path_u8, g_anim_count, ui_count, img_count,
                         font_count);
        }
        return true;
}

bool espcfg_reset(const wchar_t *sdcard, char *msg, size_t cap)
{
        static const char template_text[] =
            "# PC_Assistant basic template\r\n"
            "# 由「重置配置」生成；[anim:X] 段可由动画助手追加。\r\n"
            "\r\n"
            "[system]\r\n"
            "bg=000000\r\n"
            "mirror=\r\n"
            "\r\n"
            "[always]\r\n"
            "lab=\r\n"
            "\r\n";
        wchar_t path[MAX_PATH];
        FILE *fp;

        g_ready = false;
        g_anim_count = 0;
        g_ui_count = 0;
        wcsncpy(g_sdcard, sdcard, MAX_PATH - 1);
        g_sdcard[MAX_PATH - 1] = L'\0';

        if (!delete_tree(sdcard)) {
                if (msg) {
                        snprintf(msg, cap, "删除 sdcard 失败（可能被其它程序占用）。");
                }
                return false;
        }
        if (!ensure_dir(sdcard)) {
                if (msg) {
                        snprintf(msg, cap, "创建 sdcard 失败。");
                }
                return false;
        }
        join_path(path, MAX_PATH, sdcard, L"anim");
        ensure_dir(path);
        join_path(path, MAX_PATH, sdcard, L"ui");
        ensure_dir(path);
        join_path(path, MAX_PATH, sdcard, L"fonts");
        ensure_dir(path);
        join_path(path, MAX_PATH, sdcard, L"img");
        ensure_dir(path);

        join_path(path, MAX_PATH, sdcard, L"config.txt");
        fp = _wfopen(path, L"wb");
        if (fp == NULL) {
                if (msg) {
                        snprintf(msg, cap, "写入 config.txt 失败。");
                }
                return false;
        }
        fputs(template_text, fp);
        fclose(fp);

        return espcfg_load(sdcard, msg, cap);
}

bool espcfg_ready(void)
{
        return g_ready;
}

const wchar_t *espcfg_sdcard(void)
{
        return g_sdcard;
}

int espcfg_anim_count(void)
{
        return g_anim_count;
}

const anim_info_t *espcfg_anim(int i)
{
        if (i < 0 || i >= g_anim_count) {
                return NULL;
        }
        return &g_anims[i];
}

int espcfg_find_anim(int index)
{
        int i;

        for (i = 0; i < g_anim_count; i++) {
                if (g_anims[i].index == index) {
                        return i;
                }
        }
        return -1;
}

int espcfg_ui_count(void)
{
        return g_ui_count;
}

const ui_info_t *espcfg_ui(int i)
{
        if (i < 0 || i >= g_ui_count) {
                return NULL;
        }
        return &g_uis[i];
}

int espcfg_find_ui(int index)
{
        int i;

        for (i = 0; i < g_ui_count; i++) {
                if (g_uis[i].index == index) {
                        return i;
                }
        }
        return -1;
}

bool espcfg_ui_file_path(const ui_info_t *u, wchar_t *out, size_t cap)
{
        wchar_t wdir[MAX_PATH];

        if (u == NULL || u->dir[0] == '\0' ||
            !u8_to_w(u->dir, wdir, MAX_PATH)) {
                return false;
        }
        swprintf(out, cap, L"%ls\\%ls", g_sdcard, wdir);
        return true;
}

static bool find_named_section(line_list_t *ll, const char *name, int *start,
                               int *end)
{
        int i;

        for (i = 0; i < ll->count; i++) {
                if (strcmp(trim(ll->items[i]), name) == 0) {
                        int j;
                        *start = i;
                        for (j = i + 1; j < ll->count; j++) {
                                if (trim(ll->items[j])[0] == '[') {
                                        break;
                                }
                        }
                        *end = j;
                        return true;
                }
        }
        return false;
}

int espcfg_event_count(void)
{
        return ESPCFG_EVENT_COUNT;
}

const event_info_t *espcfg_event(int i)
{
        if (i < 0 || i >= ESPCFG_EVENT_COUNT) {
                return NULL;
        }
        return &g_events[i];
}

bool espcfg_event_set(int i, const char *value, char *err, size_t cap)
{
        wchar_t cfg[MAX_PATH];
        line_list_t ll;
        char want[640];
        int start, end, k;
        size_t n;
        bool found = false;

        if (i < 0 || i >= ESPCFG_EVENT_COUNT) {
                snprintf(err, cap, "事件索引无效。");
                return false;
        }
        join_path(cfg, MAX_PATH, g_sdcard, L"config.txt");
        if (!read_lines(cfg, &ll)) {
                snprintf(err, cap, "读取 config.txt 失败。");
                return false;
        }
        snprintf(want, sizeof(want), "%s=%s", g_events[i].key,
                 value ? value : "");
        if (!find_named_section(&ll, "[event]", &start, &end)) {
                if (ll.count > 0 && trim(ll.items[ll.count - 1])[0] != '\0') {
                        ll_add(&ll, "");
                }
                ll_add(&ll, "[event]");
                ll_add(&ll, want);
        } else {
                n = strlen(g_events[i].key);
                for (k = start + 1; k < end; k++) {
                        char *t = trim(ll.items[k]);
                        if (strncmp(t, g_events[i].key, n) == 0 &&
                            t[n] == '=') {
                                free(ll.items[k]);
                                ll.items[k] = (char *)malloc(strlen(want) + 1);
                                if (ll.items[k] == NULL) {
                                        ll_free(&ll);
                                        snprintf(err, cap, "内存不足。");
                                        return false;
                                }
                                strcpy(ll.items[k], want);
                                found = true;
                                break;
                        }
                }
                if (!found && !ll_insert(&ll, end, want)) {
                        ll_free(&ll);
                        snprintf(err, cap, "内存不足。");
                        return false;
                }
        }
        if (!write_lines(cfg, &ll)) {
                ll_free(&ll);
                snprintf(err, cap, "写入 config.txt 失败。");
                return false;
        }
        ll_free(&ll);
        espcfg_load(g_sdcard, err, cap);
        snprintf(err, cap, "已更新 %s。", g_events[i].key);
        return true;
}

bool espcfg_event_append(int i, const char *cmd, char *err, size_t cap)
{
        char buf[640];
        const char *p;
        int commands = 0;

        if (i < 0 || i >= ESPCFG_EVENT_COUNT) {
                snprintf(err, cap, "请先在页面选择一个用户事件。");
                return false;
        }
        if (cmd == NULL || cmd[0] == '\0') {
                snprintf(err, cap, "指令为空。");
                return false;
        }
        if (strlen(cmd) > 80) {
                snprintf(err, cap,
                         "指令 %d 字符，超过固件事件动作单条 80 字符上限；"
                         "请缩短后重试，或点“复制指令”手动使用。",
                         (int)strlen(cmd));
                return false;
        }
        for (p = g_events[i].value; p && *p; p++) {
                if (*p == '[') {
                        commands++;
                }
        }
        if (commands >= 4) {
                snprintf(err, cap, "%s 已有 4 条动作，请先清理后再绑定。",
                         g_events[i].key);
                return false;
        }
        if (g_events[i].value[0] != '\0') {
                snprintf(buf, sizeof(buf), "%s,[%s]", g_events[i].value, cmd);
        } else {
                snprintf(buf, sizeof(buf), "[%s]", cmd);
        }
        return espcfg_event_set(i, buf, err, cap);
}

bool espcfg_delete_ui(int ui_index, char *err, size_t cap)
{
        wchar_t cfg[MAX_PATH];
        wchar_t file[MAX_PATH];
        wchar_t wdir[MAX_PATH];
        line_list_t ll;
        int start, end, i;
        int arr = espcfg_find_ui(ui_index);
        const ui_info_t *u;
        char old_name[64];
        char old_dir[128];
        bool can_delete_file = false;

        if (arr < 0) {
                snprintf(err, cap, "UI %d 不存在。", ui_index);
                return false;
        }
        u = &g_uis[arr];
        snprintf(old_name, sizeof(old_name), "%s", u->name);
        snprintf(old_dir, sizeof(old_dir), "%s", u->dir);
        join_path(cfg, MAX_PATH, g_sdcard, L"config.txt");
        if (!read_lines(cfg, &ll)) {
                snprintf(err, cap, "读取 config.txt 失败。");
                return false;
        }
        if (!find_ui_section(&ll, ui_index, &start, &end)) {
                ll_free(&ll);
                snprintf(err, cap, "config.txt 中未找到 [ui:%d]。", ui_index);
                return false;
        }
        for (i = start; i < end; i++) {
                free(ll.items[i]);
        }
        memmove(&ll.items[start], &ll.items[end],
                sizeof(char *) * (size_t)(ll.count - end));
        ll.count -= end - start;

        /* 只删除 sdcard/ui/ 下、没有其它 [ui:X] 引用的 txt */
        if ((strncmp(old_dir, "ui/", 3) == 0 ||
             strncmp(old_dir, "ui\\", 3) == 0) &&
            strstr(old_dir, "..") == NULL &&
            !ui_dir_referenced(&ll, old_dir)) {
                can_delete_file = true;
        }
        if (!write_lines(cfg, &ll)) {
                ll_free(&ll);
                snprintf(err, cap, "写入 config.txt 失败。");
                return false;
        }
        ll_free(&ll);

        if (can_delete_file && u8_to_w(old_dir, wdir, MAX_PATH)) {
                join_path(file, MAX_PATH, g_sdcard, wdir);
                SetFileAttributesW(file, FILE_ATTRIBUTE_NORMAL);
                DeleteFileW(file);
        }
        if (espcfg_load(g_sdcard, err, cap)) {
                snprintf(err, cap, "已删除 [ui:%d] %s%s。", ui_index, old_name,
                         can_delete_file ? " 及描述文件" : "");
        }
        return true;
}

bool espcfg_frame_path(const anim_info_t *a, int frame, wchar_t *out,
                       size_t cap)
{
        wchar_t wdir[128];
        wchar_t wprefix[64];

        if (a == NULL || !u8_to_w(a->dir, wdir, 128) ||
            !u8_to_w(a->prefix, wprefix, 64)) {
                return false;
        }
        swprintf(out, cap, L"%ls\\%ls\\%ls_%d.espimg", g_sdcard, wdir,
                 wprefix, a->start + frame);
        return true;
}

bool espcfg_save_interval(int anim_index, int t, char *err, size_t cap)
{
        wchar_t cfg[MAX_PATH];
        line_list_t ll;
        int start, end, i;
        bool found = false;
        int arr = espcfg_find_anim(anim_index);

        join_path(cfg, MAX_PATH, g_sdcard, L"config.txt");
        if (!read_lines(cfg, &ll)) {
                snprintf(err, cap, "读取 config.txt 失败。");
                return false;
        }
        if (!find_section(&ll, anim_index, &start, &end)) {
                ll_free(&ll);
                snprintf(err, cap, "config.txt 中未找到 [anim:%d]。", anim_index);
                return false;
        }
        for (i = start + 1; i < end; i++) {
                char *s = trim(ll.items[i]);
                if (strncmp(s, "t=", 2) == 0) {
                        char buf[32];
                        snprintf(buf, sizeof(buf), "t=%d", t);
                        free(ll.items[i]);
                        ll.items[i] = (char *)malloc(strlen(buf) + 1);
                        if (ll.items[i] == NULL) {
                                ll_free(&ll);
                                snprintf(err, cap, "内存不足。");
                                return false;
                        }
                        strcpy(ll.items[i], buf);
                        found = true;
                        break;
                }
        }
        if (!found) {
                char buf[32];
                snprintf(buf, sizeof(buf), "t=%d", t);
                /* 插入到当前段末尾（下一个 [section] 之前） */
                if (!ll_insert(&ll, end, buf)) {
                        ll_free(&ll);
                        snprintf(err, cap, "内存不足。");
                        return false;
                }
        }
        if (!write_lines(cfg, &ll)) {
                ll_free(&ll);
                snprintf(err, cap, "写入 config.txt 失败。");
                return false;
        }
        ll_free(&ll);
        if (arr >= 0) {
                g_anims[arr].t = t;
        }
        snprintf(err, cap, "已保存 [anim:%d] 播放间隔 t=%d ms。", anim_index, t);
        return true;
}

bool espcfg_delete_anim(int anim_index, char *err, size_t cap)
{
        wchar_t cfg[MAX_PATH];
        wchar_t folder[MAX_PATH];
        wchar_t wdir[MAX_PATH];
        line_list_t ll;
        int start, end, i;
        int arr = espcfg_find_anim(anim_index);
        const anim_info_t *a;
        char old_name[64];

        if (arr < 0) {
                snprintf(err, cap, "动画 %d 不存在。", anim_index);
                return false;
        }
        a = &g_anims[arr];
        snprintf(old_name, sizeof(old_name), "%s", a->name);
        join_path(cfg, MAX_PATH, g_sdcard, L"config.txt");
        if (!read_lines(cfg, &ll)) {
                snprintf(err, cap, "读取 config.txt 失败。");
                return false;
        }
        if (!find_section(&ll, anim_index, &start, &end)) {
                ll_free(&ll);
                snprintf(err, cap, "config.txt 中未找到 [anim:%d]。", anim_index);
                return false;
        }
        for (i = start; i < end; i++) {
                free(ll.items[i]);
        }
        memmove(&ll.items[start], &ll.items[end],
                sizeof(char *) * (size_t)(ll.count - end));
        ll.count -= end - start;
        if (!write_lines(cfg, &ll)) {
                ll_free(&ll);
                snprintf(err, cap, "写入 config.txt 失败。");
                return false;
        }
        ll_free(&ll);

        /* 只删除 sdcard 下的 anim/ 子目录 */
        if (strncmp(a->dir, "anim/", 5) == 0 ||
            strncmp(a->dir, "anim\\", 5) == 0) {
                if (strstr(a->dir, "..") == NULL &&
                    u8_to_w(a->dir, wdir, MAX_PATH)) {
                        join_path(folder, MAX_PATH, g_sdcard, wdir);
                        delete_tree(folder);
                }
        }
        if (espcfg_load(g_sdcard, err, cap)) {
                snprintf(err, cap, "已删除 [anim:%d] %s 及对应文件夹。",
                         anim_index, old_name);
        }
        return true;
}

int espcfg_add_anim(const char *name, int frames, int w, int h, int t,
                    char *err, size_t cap)
{
        wchar_t cfg[MAX_PATH];
        line_list_t ll;
        int index;
        char section[32];
        char line[256];

        join_path(cfg, MAX_PATH, g_sdcard, L"config.txt");
        if (!read_lines(cfg, &ll)) {
                snprintf(err, cap, "读取 config.txt 失败。");
                return -1;
        }

        index = find_index_by_name(&ll, name);
        if (index >= 0) {
                int start, end, i;
                if (find_section(&ll, index, &start, &end)) {
                        for (i = start; i < end; i++) {
                                free(ll.items[i]);
                        }
                        memmove(&ll.items[start], &ll.items[end],
                                sizeof(char *) * (size_t)(ll.count - end));
                        ll.count -= end - start;
                }
        } else {
                index = next_free_index(&ll);
        }
        if (index < 0) {
                ll_free(&ll);
                snprintf(err, cap, "没有空闲的 [anim:X] 索引（0..15）。");
                return -1;
        }

        if (ll.count > 0 && trim(ll.items[ll.count - 1])[0] != '\0') {
                ll_add(&ll, "");
        }
        snprintf(section, sizeof(section), "[anim:%d]", index);
        ll_add(&ll, section);
        snprintf(line, sizeof(line), "name=%s", name);
        ll_add(&ll, line);
        snprintf(line, sizeof(line), "dir=anim/%s", name);
        ll_add(&ll, line);
        snprintf(line, sizeof(line), "frames=%d", frames);
        ll_add(&ll, line);
        snprintf(line, sizeof(line), "w=%d", w);
        ll_add(&ll, line);
        snprintf(line, sizeof(line), "h=%d", h);
        ll_add(&ll, line);
        snprintf(line, sizeof(line), "t=%d", t);
        ll_add(&ll, line);

        if (!write_lines(cfg, &ll)) {
                ll_free(&ll);
                snprintf(err, cap, "写入 config.txt 失败。");
                return -1;
        }
        ll_free(&ll);
        if (espcfg_load(g_sdcard, err, cap)) {
                snprintf(err, cap, "已写入 [anim:%d] %s（%d 帧 %dx%d t=%d）。",
                         index, name, frames, w, h, t);
        }
        return index;
}
