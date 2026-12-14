/*
 * app/espcfg.c -- ESP32 sdcard 配置模型
 *
 * 负责加载/重置 <exe>\sdcard，解析 config.txt 的 [anim:X] / [ui:X] 段，
 * 以及把播放间隔/删除/新增动画、删除 UI 写回 config.txt。
 */
#include "espcfg.h"
#include "config_io.h"

#include <windows.h>
#include <limits.h>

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
    {"touchLB", "左键接续", ""},
    {"touchLO", "左键收尾", ""},
    {"touchMU", "中键抬起", ""},
    {"touchMD", "中键按下", ""},
    {"touchMB", "中键接续", ""},
    {"touchMO", "中键收尾", ""},
    {"touchRU", "右键抬起", ""},
    {"touchRD", "右键按下", ""},
    {"touchRB", "右键接续", ""},
    {"touchRO", "右键收尾", ""},
    {"upSD", "开机动作", ""},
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
        memset(ll, 0, sizeof(*ll));
        FILE *fp = _wfopen(path, L"rb");
        if (fp == NULL) {
                return false;
        }
        char *line = NULL;
        size_t cap = 0, len = 0;
        bool ok = true;
        int c;
        while ((c = fgetc(fp)) != EOF) {
                if (c == '\0') {
                        ok = false;
                        break;
                }
                if (len + 1 >= cap) {
                        size_t next = cap ? cap * 2 : 256;
                        char *grown = realloc(line, next);
                        if (!grown) {
                                ok = false;
                                break;
                        }
                        line = grown;
                        cap = next;
                }
                if (c != '\n') {
                        line[len++] = (char)c;
                        continue;
                }
                if (len && line[len - 1] == '\r') {
                        len--;
                }
                line[len] = '\0';
                if (!ll_add(ll, line)) {
                        ok = false;
                        break;
                }
                len = 0;
        }
        if (ok && !ferror(fp) && len) {
                line[len] = '\0';
                ok = ll_add(ll, line);
        }
        ok = ok && !ferror(fp);
        free(line);
        fclose(fp);
        if (!ok) {
                ll_free(ll);
        }
        return ok;
}

static bool write_lines(const wchar_t *path, line_list_t *ll)
{
        wchar_t temp[MAX_PATH];
        FILE *fp = config_open_temp(path, temp);
        if (!fp) {
                return false;
        }
        for (int i = 0; i < ll->count; i++) {
                if (fputs(ll->items[i], fp) < 0 || fputs("\r\n", fp) < 0) {
                        break;
                }
        }
        return config_replace(fp, temp, path);
}

static const char *skip_space(const char *line)
{
        if (strncmp(line, "\xef\xbb\xbf", 3) == 0) {
                line += 3;
        }
        return line + strspn(line, " \t");
}

static bool section_name(const char *line, char name[64])
{
        const char *start = skip_space(line);
        if (*start++ != '[') {
                return false;
        }
        const char *end = strchr(start, ']');
        if (!end || end - start >= 64) {
                return false;
        }
        size_t len = end - start;
        memcpy(name, start, len);
        name[len] = '\0';
        char *trimmed = trim(name);
        memmove(name, trimmed, strlen(trimmed) + 1);
        return true;
}

static int tagged_index(const char *name, const char *tag, int limit)
{
        size_t len = strlen(tag);
        if (_strnicmp(name, tag, len) || name[len] != ':') {
                return -1;
        }
        char *end;
        long idx = strtol(name + len + 1, &end, 10);
        return end != name + len + 1 && *skip_space(end) == '\0' &&
               idx >= 0 && idx < limit ? (int)idx : -1;
}

/* Use the last section, just as the firmware overwrites earlier definitions. */
static bool find_tagged_section(line_list_t *ll, const char *tag, int index,
                                int *start, int *end)
{
        *start = -1;
        *end = ll->count;
        for (int i = ll->count - 1; i >= 0; i--) {
                char name[64];
                if (!section_name(ll->items[i], name)) {
                        continue;
                }
                if (tagged_index(name, tag, INT_MAX) == index) {
                        *start = i;
                        return true;
                }
                *end = i;
        }
        return false;
}

static const char *setting_value(const char *line, const char *key)
{
        const char *start = skip_space(line);
        size_t n = strlen(key);
        if (_strnicmp(start, key, n)) {
                return NULL;
        }
        const char *eq = skip_space(start + n);
        return *eq == '=' ? skip_space(eq + 1) : NULL;
}

static const char *inline_comment(const char *value)
{
        const char *p;
        for (p = value; *p; p++) {
                if ((*p == '#' || *p == ';') &&
                    (p == value || p[-1] == ' ' || p[-1] == '\t')) {
                        break;
                }
        }
        return p;
}

static void clean_value(char *value)
{
        value[(size_t)(inline_comment(value) - value)] = '\0';
        trim(value);
        size_t n = strlen(value);
        if (n >= 2 && (*value == '"' || *value == '\'') && value[n - 1] == *value) {
                value[n - 1] = '\0';
                memmove(value, value + 1, n - 1);
        }
}

static bool set_section_text(line_list_t *ll, int start, int end,
                             const char *key, const char *text, bool move_comment)
{
        for (int i = end - 1; i > start; i--) {
                const char *line = ll->items[i];
                const char *value = setting_value(line, key);
                if (!value) {
                        continue;
                }
                const char *suffix = inline_comment(value);
                while (suffix > value && (suffix[-1] == ' ' || suffix[-1] == '\t')) {
                        suffix--;
                }
                const char *comment = skip_space(suffix);
                const char *separator = move_comment && *comment ? "\r\n" :
                                        (suffix == value && *suffix ? " " : "");
                size_t size = strlen(line) + strlen(text) + 4;
                char *updated = malloc(size);
                if (!updated) {
                        return false;
                }
                snprintf(updated, size, "%.*s%s%s%s", (int)(value - line), line,
                         text, separator, suffix);
                free(ll->items[i]);
                ll->items[i] = updated;
                return true;
        }
        char line[128];
        snprintf(line, sizeof(line), "%s=%s", key, text);
        return ll_insert(ll, end, line);
}

/* config is the verified 65537-byte cfg:read buffer, never the PC workspace. */
unsigned espcfg_patch_touch(char *config, const int values[6])
{
        const char *keys[] = {"left", "middle", "right"};
        const char *nl = strstr(config, "\r\n") ? "\r\n" : "\n";
        line_list_t ll = {0};
        int start = -1, end = -1;
        unsigned used = 0;
        for (char *line = config; *line;) {
                char *next = strchr(line, '\n');
                if (next) {
                        *next++ = 0;
                        if (next-line >= 2 && next[-2]=='\r') next[-2]=0;
                }
                char section[64];
                const char *head = line==config && !strncmp(line,"\xef\xbb\xbf",3) ? line+3 : line;
                if (section_name(head, section)) {
                        if (start >= 0 && end < 0) end = ll.count;
                        if (!_stricmp(section,"touch")) {
                                if (start >= 0) goto done;
                                start = ll.count;
                        }
                }
                if (!ll_add(&ll,line)) goto done;
                if (!next) break;
                line = next;
        }
        if (start < 0) {
                start = ll.count;
                if (!ll_add(&ll,"[touch]")) goto done;
        }
        if (end < 0) end = ll.count;
        for (int i=0; i<3; ++i) {
                int press=values[i*2], release=values[i*2+1], matches=0;
                if (release<1 || release>=press || press>100) goto done;
                for (int j=start+1; j<end; ++j)
                        if (setting_value(ll.items[j],keys[i])) ++matches;
                char pair[16];
                snprintf(pair,sizeof(pair),"%d,%d",press,release);
                if (matches>1 || !set_section_text(&ll,start,end,keys[i],pair,false)) goto done;
                if (!matches) ++end;
        }
        for (int i=0; i<ll.count; ++i) {
                int n = snprintf(config+used,65537-used,"%s%s",ll.items[i],nl);
                if (n<0 || (unsigned)n>65536-used) { used=0; break; }
                used += n;
        }
done:
        ll_free(&ll);
        return used;
}

static bool set_section_number(line_list_t *ll, int start, int end,
                               const char *key, int number, bool move_comment)
{
        char text[32];
        snprintf(text, sizeof(text), "%d", number);
        return set_section_text(ll, start, end, key, text, move_comment);
}

static int next_free_index(line_list_t *ll)
{
        bool used[ESPCFG_MAX_ANIMS] = {false};
        int i;

        for (i = 0; i < ll->count; i++) {
                char name[64];
                int idx = section_name(ll->items[i], name) ?
                          tagged_index(name, "anim", ESPCFG_MAX_ANIMS) : -1;
                if (idx >= 0) {
                        used[idx] = true;
                }
        }
        for (i = 0; i < ESPCFG_MAX_ANIMS; i++) {
                if (!used[i]) {
                        return i;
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
        if (!a->prefix[0]) {
                snprintf(a->prefix, sizeof(a->prefix), "%s", path_basename(a->dir));
        }
        int existing = espcfg_find_anim(a->index);
        if (existing >= 0) {
                g_anims[existing] = *a;
        } else if (g_anim_count < ESPCFG_MAX_ANIMS) {
                g_anims[g_anim_count++] = *a;
        }
}

static void finalize_ui(ui_info_t *u)
{
        int existing = espcfg_find_ui(u->index);
        if (existing >= 0) {
                g_uis[existing] = *u;
        } else if (g_ui_count < ESPCFG_MAX_UIS) {
                g_uis[g_ui_count++] = *u;
        }
}

static int parse_value_int(const char *s, int fallback)
{
        char *end;
        long v = strtol(s, &end, 0);
        return end != s && !*end && v > INT_MIN && v < INT_MAX ? (int)v : fallback;
}

bool espcfg_load(const wchar_t *sdcard, char *msg, size_t cap)
{
        wchar_t cfg[MAX_PATH];
        line_list_t lines;
        anim_info_t cur;
        ui_info_t ucur;
        bool in_anim = false;
        bool in_ui = false;
        bool in_event = false;
        bool in_always = false;
        int ui_count = 0;
        int img_count = 0;
        int font_count;

        join_path(cfg, MAX_PATH, sdcard, L"config.txt");
        if (!read_lines(cfg, &lines)) {
                if (msg) {
                        snprintf(msg, cap, "无法读取 sdcard/config.txt。请检查文件和目录权限。");
                }
                return false;
        }
        if (sdcard != g_sdcard) {
                wcsncpy(g_sdcard, sdcard, MAX_PATH - 1);
                g_sdcard[MAX_PATH - 1] = L'\0';
        }
        g_anim_count = 0;
        g_ui_count = 0;
        memset(g_pinned_anim, 0, sizeof(g_pinned_anim));
        memset(g_pinned_img, 0, sizeof(g_pinned_img));
        memset(g_pinned_ui, 0, sizeof(g_pinned_ui));
        events_reset();

        memset(&cur, 0, sizeof(cur));
        memset(&ucur, 0, sizeof(ucur));
        for (int i = 0; i < lines.count; i++) {
                char *s = (char *)skip_space(lines.items[i]);
                char name[64];
                if (section_name(s, name)) {
                        if (in_anim) finalize_anim(&cur);
                        if (in_ui) finalize_ui(&ucur);
                        cur = (anim_info_t){0};
                        cur.index = tagged_index(name, "anim", ESPCFG_MAX_ANIMS);
                        cur.t = 100;
                        cur.x = cur.y = INT_MIN;
                        in_anim = cur.index >= 0;
                        ucur = (ui_info_t){0};
                        ucur.index = tagged_index(name, "ui", ESPCFG_MAX_UIS);
                        in_ui = ucur.index >= 0;
                        in_event = _stricmp(name, "event") == 0;
                        in_always = _stricmp(name, "always") == 0;
                        continue;
                }
                if (*s == '#' || *s == ';' || *s == '[') continue;
                char *val = strchr(s, '=');
                if (!val) continue;
                *val++ = '\0';
                char *key = trim(s);
                val = trim(val);
                clean_value(val);
                if (in_always) {
                        if (_stricmp(key, "lab") == 0) parse_always_list(val);
                } else if (in_event) {
                        for (int j = 0; j < ESPCFG_EVENT_COUNT; j++) {
                                if (_stricmp(key, g_events[j].key) == 0) {
                                        snprintf(g_events[j].value, sizeof(g_events[j].value),
                                                 "%s", val);
                                        break;
                                }
                        }
                } else if (in_anim) {
                        if (_stricmp(key, "name") == 0) {
                                snprintf(cur.name, sizeof(cur.name), "%s", val);
                        } else if (_stricmp(key, "dir") == 0) {
                                snprintf(cur.dir, sizeof(cur.dir), "%s", val);
                        } else if (_stricmp(key, "prefix") == 0) {
                                snprintf(cur.prefix, sizeof(cur.prefix), "%s", val);
                        } else if (_stricmp(key, "start") == 0) {
                                cur.start = parse_value_int(val, 0);
                        } else if (_stricmp(key, "x") == 0) {
                                cur.x = parse_value_int(val, INT_MIN);
                        } else if (_stricmp(key, "y") == 0) {
                                cur.y = parse_value_int(val, INT_MIN);
                        } else if (_stricmp(key, "frames") == 0) {
                                cur.frames = parse_value_int(val, 0);
                        } else if (_stricmp(key, "w") == 0) {
                                cur.w = parse_value_int(val, 0);
                        } else if (_stricmp(key, "h") == 0) {
                                cur.h = parse_value_int(val, 0);
                        } else if (_stricmp(key, "t") == 0) {
                                int t = parse_value_int(val, 100);
                                cur.t = t < 5 ? 5 : (t > 60000 ? 60000 : t);
                        }
                } else if (in_ui) {
                        if (_stricmp(key, "name") == 0) {
                                snprintf(ucur.name, sizeof(ucur.name), "%s", val);
                        } else if (_stricmp(key, "dir") == 0 || _stricmp(key, "path") == 0) {
                                snprintf(ucur.dir, sizeof(ucur.dir), "%s", val);
                        } else if (_stricmp(key, "lab") == 0 || _stricmp(key, "text") == 0) {
                                snprintf(ucur.lab, sizeof(ucur.lab), "%s", val);
                        } else if (_stricmp(key, "lv") == 0) {
                                ucur.lv = parse_value_int(val, ucur.lv) == 1;
                        }
                }
        }
        if (in_anim) finalize_anim(&cur);
        if (in_ui) finalize_ui(&ucur);
        ll_free(&lines);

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
        wchar_t relative[MAX_PATH];
        if (!u || !u->dir[0] || !u8_to_w(u->dir, relative, MAX_PATH)) {
                return false;
        }
        wchar_t *part = relative;
        while (*part == L'/' || *part == L'\\') part++;
        if (!*part || wcschr(part, L':')) return false;
        for (const wchar_t *component = part; *component;) {
                size_t len = wcscspn(component, L"/\\");
                if (len == 2 && component[0] == L'.' && component[1] == L'.') return false;
                component += len;
                component += wcsspn(component, L"/\\");
        }
        int length = swprintf(out, cap, L"%ls\\%ls", g_sdcard, part);
        return length > 0 && (size_t)length < cap;
}

static bool find_named_section(line_list_t *ll, const char *wanted, int *start,
                               int *end)
{
        *end = ll->count;
        for (int i = ll->count - 1; i >= 0; i--) {
                char name[64];
                if (!section_name(ll->items[i], name)) continue;
                if (_stricmp(name, wanted) == 0) {
                        *start = i;
                        return true;
                }
                *end = i;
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

static bool update_event_lines(line_list_t *ll, int i, const char *value)
{
        char want[640];
        int start, end, k;
        bool found = false;
        snprintf(want, sizeof(want), "%s=%s", g_events[i].key,
                 value ? value : "");
        if (!find_named_section(ll, "event", &start, &end)) {
                found = ll_add(ll, "") && ll_add(ll, "[event]") && ll_add(ll, want);
        } else {
                for (k = end - 1; k > start; k--) {
                        if (setting_value(ll->items[k], g_events[i].key)) {
                                char *replacement = _strdup(want);
                                if (replacement) {
                                        free(ll->items[k]);
                                        ll->items[k] = replacement;
                                        found = true;
                                }
                                break;
                        }
                }
                if (k == start) found = ll_insert(ll, end, want);
        }
        return found;
}

bool espcfg_events_save(const char *const values[], char *err, size_t cap)
{
        wchar_t cfg[MAX_PATH];
        line_list_t ll;
        join_path(cfg, MAX_PATH, g_sdcard, L"config.txt");
        if (!read_lines(cfg, &ll)) {
                snprintf(err, cap, "读取 config.txt 失败。");
                return false;
        }
        for (int i = 0; i < ESPCFG_EVENT_COUNT; ++i) {
                if (values[i] && !update_event_lines(&ll, i, values[i])) {
                        ll_free(&ll);
                        snprintf(err, cap, "无法更新%s，配置未写入。", g_events[i].label);
                        return false;
                }
        }
        bool saved = write_lines(cfg, &ll);
        ll_free(&ll);
        if (!saved) {
                snprintf(err, cap, "写入 config.txt 失败。");
                return false;
        }
        return espcfg_load(g_sdcard, err, cap);
}

bool espcfg_event_set(int i, const char *value, char *err, size_t cap)
{
        if (i < 0 || i >= ESPCFG_EVENT_COUNT) {
                snprintf(err, cap, "事件索引无效。");
                return false;
        }
        const char *values[ESPCFG_EVENT_COUNT] = {0};
        values[i] = value ? value : "";
        if (!espcfg_events_save(values, err, cap)) return false;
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

bool espcfg_frame_path(const anim_info_t *a, int frame, wchar_t *out,
                       size_t cap)
{
        wchar_t wdir[128];
        wchar_t wprefix[64];

        if (a == NULL || frame < 0 || frame >= a->frames || a->start > INT_MAX - frame ||
            !a->dir[0] || !u8_to_w(a->dir, wdir, 128) ||
            !u8_to_w(a->prefix, wprefix, 64)) {
                return false;
        }
        return swprintf(out, cap, L"%ls\\%ls\\%ls_%d.espimg", g_sdcard, wdir,
                        wprefix, a->start + frame) >= 0;
}

static bool edit_tagged_section(const char *tag, int index, const char *key,
                                int value, const char *name, char *err, size_t cap)
{
        wchar_t cfg[MAX_PATH];
        line_list_t ll;
        int start, end;

        join_path(cfg, MAX_PATH, g_sdcard, L"config.txt");
        if (!read_lines(cfg, &ll)) {
                snprintf(err, cap, "读取 config.txt 失败。");
                return false;
        }
        if (!find_tagged_section(&ll, tag, index, &start, &end)) {
                ll_free(&ll);
                snprintf(err, cap, "config.txt 中未找到 [%s:%d]。", tag, index);
                return false;
        }
        if (key) {
                if ((name && !set_section_text(&ll, start, end, "name", name, false)) ||
                    !set_section_number(&ll, start, end, key, value, false)) {
                        ll_free(&ll);
                        snprintf(err, cap, "内存不足。");
                        return false;
                }
        } else {
                do {
                        for (int i = start; i < end; i++) {
                                free(ll.items[i]);
                        }
                        memmove(&ll.items[start], &ll.items[end],
                                sizeof(char *) * (size_t)(ll.count - end));
                        ll.count -= end - start;
                } while (find_tagged_section(&ll, tag, index, &start, &end));
        }
        bool saved = write_lines(cfg, &ll);
        ll_free(&ll);
        if (!saved) {
                snprintf(err, cap, "无法写回 config.txt，请检查文件是否正在使用。");
                return false;
        }
        return espcfg_load(g_sdcard, err, cap);
}

bool espcfg_save_animation(int index, int interval, const char *name, char *err, size_t cap)
{
        if (interval < 5 || interval > 60000) {
                snprintf(err, cap, "播放间隔须为 5–60000 ms。");
                return false;
        }
        if (name && (strlen(name) > 63 || strpbrk(name, "\r\n#;") || strstr(name, "//"))) {
                snprintf(err, cap, "名称最多 63 字节，请移除换行和注释符。");
                return false;
        }
        if (!edit_tagged_section("anim", index, "t", interval, name, err, cap)) {
                return false;
        }
        snprintf(err, cap, "已保存动画，间隔 %d ms。", interval);
        return true;
}

bool espcfg_save_ui_layer(int index, int layer, char *err, size_t cap)
{
        if (layer < 0 || layer > 1) {
                snprintf(err, cap, "图层必须为 0 或 1。");
                return false;
        }
        return edit_tagged_section("ui", index, "lv", layer, NULL, err, cap);
}

bool espcfg_delete_anim(int index, char *err, size_t cap)
{
        return edit_tagged_section("anim", index, NULL, 0, NULL, err, cap);
}

bool espcfg_delete_ui(int index, char *err, size_t cap)
{
        return edit_tagged_section("ui", index, NULL, 0, NULL, err, cap);
}

static int find_meters(line_list_t *ll, ui_meter_t meters[ESPCFG_MAX_METERS])
{
        int count = 0;
        for (int i = 0; i < ll->count && count < ESPCFG_MAX_METERS; i++) {
                char name[64];
                if (!section_name(ll->items[i], name)) continue;
                bool arc = _stricmp(name, "arc") == 0;
                if (!arc && _stricmp(name, "bar") != 0) continue;
                ui_meter_t *meter = &meters[count++];
                *meter = (ui_meter_t){.first_line = i, .arc = arc, .max = 100};
                int j = i + 1;
                for (; j < ll->count && !section_name(ll->items[j], name); j++) {
                        const char *keys[] = {"min", "max", "value"};
                        int *values[] = {&meter->min, &meter->max, &meter->value};
                        for (int k = 0; k < 3; k++) {
                                const char *value = setting_value(ll->items[j], keys[k]);
                                if (value) {
                                        char text[64];
                                        snprintf(text, sizeof(text), "%s", value);
                                        clean_value(text);
                                        *values[k] = parse_value_int(text, *values[k]);
                                        break;
                                }
                        }
                }
                meter->next_line = j;
                i = j - 1;
        }
        return count;
}

int espcfg_read_meters(const ui_info_t *ui, ui_meter_t meters[ESPCFG_MAX_METERS])
{
        wchar_t path[MAX_PATH];
        line_list_t ll;
        if (!espcfg_ui_file_path(ui, path, MAX_PATH) || !read_lines(path, &ll)) {
                return -1;
        }
        int count = find_meters(&ll, meters);
        ll_free(&ll);
        return count;
}

bool espcfg_save_meter(const ui_info_t *ui, int index, const ui_meter_t *previous,
                       int min, int max, int value, char *err, size_t cap)
{
        wchar_t path[MAX_PATH];
        line_list_t ll;
        ui_meter_t meters[ESPCFG_MAX_METERS];
        if (min >= max || value < min || value > max) {
                snprintf(err, cap, "仪表需要最小值 < 最大值，当前值须在范围内。");
                return false;
        }
        if (!espcfg_ui_file_path(ui, path, MAX_PATH) || !read_lines(path, &ll)) {
                snprintf(err, cap, "无法读取 UI 描述文件。");
                return false;
        }
        int count = find_meters(&ll, meters);
        if (index < 0 || index >= count ||
            meters[index].first_line != previous->first_line ||
            meters[index].next_line != previous->next_line ||
            meters[index].arc != previous->arc ||
            meters[index].min != previous->min || meters[index].max != previous->max ||
            meters[index].value != previous->value) {
                ll_free(&ll);
                snprintf(err, cap, "仪表在外部发生了变更，请重新打开设置。");
                return false;
        }
        int first = meters[index].first_line, end = meters[index].next_line;
        const char *keys[] = {"min", "max", "value"};
        int values[] = {min, max, value};
        bool ok = true;
        for (int i = 0; i < 3; i++) {
                int old_count = ll.count;
                if (!set_section_number(&ll, first, end, keys[i], values[i], true)) {
                        ok = false;
                        break;
                }
                end += ll.count - old_count;
        }
        ok = ok && write_lines(path, &ll);
        ll_free(&ll);
        if (!ok) {
                snprintf(err, cap, "写入仪表设置失败，请检查文件权限。");
        }
        return ok;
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

        index = next_free_index(&ll);
        if (index < 0) {
                ll_free(&ll);
                snprintf(err, cap, "没有空闲的动画编号（0–15）。");
                return -1;
        }
        snprintf(section, sizeof(section), "[anim:%d]", index);
        snprintf(line, sizeof(line),
                 "name=%s\r\ndir=anim/%s\r\nframes=%d\r\nw=%d\r\nh=%d\r\nt=%d",
                 name, name, frames, w, h, t);
        if (!ll_add(&ll, "") || !ll_add(&ll, section) || !ll_add(&ll, line)) {
                ll_free(&ll);
                snprintf(err, cap, "内存不足。");
                return -1;
        }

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
