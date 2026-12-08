/*
 * app/moncfg.c -- PC_Monitor config.json 读取/保存、插件 manifest、仿真
 *
 * 不依赖第三方 JSON 库：config.json 结构固定，用轻量扫描器读取 known 字段。
 * 写回时输出规范 JSON，内联 config 对象原文保留。
 */
#include "moncfg.h"

#include <windows.h>

#include <ctype.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_link.h"
#include "plugin_api.h"

/* ==================== 宽字符/路径小工具 ==================== */

static void wjoin(wchar_t *out, size_t cap, const wchar_t *a, const wchar_t *b)
{
        if (cap == 0) {
                return;
        }
        swprintf(out, cap, L"%ls\\%ls", a, b);
}

static int file_exists_w(const wchar_t *path)
{
        DWORD attr = GetFileAttributesW(path);
        return attr != INVALID_FILE_ATTRIBUTES &&
               !(attr & FILE_ATTRIBUTE_DIRECTORY);
}

static int read_text_w(const wchar_t *path, char *out, size_t cap)
{
        FILE *f;
        size_t n;

        if (cap == 0) {
                return 0;
        }
        out[0] = '\0';
        f = _wfopen(path, L"rb");
        if (f == NULL) {
                return 0;
        }
        n = fread(out, 1, cap - 1, f);
        fclose(f);
        out[n] = '\0';
        if (n >= 3 && (unsigned char)out[0] == 0xEF &&
            (unsigned char)out[1] == 0xBB && (unsigned char)out[2] == 0xBF) {
                memmove(out, out + 3, n - 2);
        }
        return 1;
}

static void u8_to_w(const char *s, wchar_t *out, size_t cap)
{
        if (cap == 0) {
                return;
        }
        if (s == NULL) {
                s = "";
        }
        MultiByteToWideChar(CP_UTF8, 0, s, -1, out, (int)cap);
        out[cap - 1] = L'\0';
}

static void w_to_u8(const wchar_t *s, char *out, size_t cap)
{
        if (cap == 0) {
                return;
        }
        if (s == NULL) {
                s = L"";
        }
        WideCharToMultiByte(CP_UTF8, 0, s, -1, out, (int)cap, NULL, NULL);
        out[cap - 1] = '\0';
}

/* 把 config.json 里的相对 DLL 路径转成绝对宽路径（兼容 / 和 \）。 */
static void make_plugin_path(const moncfg *cfg, const char *rel,
                             wchar_t *out, size_t cap)
{
        wchar_t wrel[512];
        size_t i;

        u8_to_w(rel, wrel, 512);
        for (i = 0; wrel[i] != L'\0'; i++) {
                if (wrel[i] == L'/') {
                        wrel[i] = L'\\';
                }
        }
        if (wrel[0] == L'\\' || (wrel[0] != L'\0' && wrel[1] == L':')) {
                wcsncpy(out, wrel, cap - 1);
                out[cap - 1] = L'\0';
        } else {
                wjoin(out, cap, cfg->dir, wrel);
        }
}

/* ==================== 轻量 JSON 扫描器 ==================== */

static const char *skip_ws(const char *p)
{
        while (p != NULL && (*p == ' ' || *p == '\t' || *p == '\r' ||
                             *p == '\n')) {
                p++;
        }
        return p;
}

static const char *skip_json_string(const char *p)
{
        if (p == NULL || *p != '"') {
                return p;
        }
        p++;
        while (*p != '\0') {
                if (*p == '\\' && p[1] != '\0') {
                        p += 2;
                } else if (*p == '"') {
                        return p + 1;
                } else {
                        p++;
                }
        }
        return p;
}

static const char *skip_json_value(const char *p)
{
        p = skip_ws(p);
        if (p == NULL || *p == '\0') {
                return p;
        }
        if (*p == '"') {
                return skip_json_string(p);
        }
        if (*p == '{' || *p == '[') {
                char open = *p;
                char close = open == '{' ? '}' : ']';
                int depth = 0;
                int in_string = 0;
                for (; *p != '\0'; p++) {
                        if (in_string) {
                                if (*p == '\\' && p[1] != '\0') {
                                        p++;
                                } else if (*p == '"') {
                                        in_string = 0;
                                }
                        } else if (*p == '"') {
                                in_string = 1;
                        } else if (*p == open) {
                                depth++;
                        } else if (*p == close) {
                                depth--;
                                if (depth == 0) {
                                        return p + 1;
                                }
                        }
                }
                return p;
        }
        while (*p != '\0' && *p != ',' && *p != '}' && *p != ']') {
                p++;
        }
        return p;
}

static int json_copy_string(const char *p, char *out, size_t cap)
{
        size_t n = 0;

        if (cap == 0) {
                return 0;
        }
        out[0] = '\0';
        p = skip_ws(p);
        if (p == NULL || *p != '"') {
                return 0;
        }
        p++;
        while (*p != '\0' && *p != '"') {
                char ch = *p;
                if (ch == '\\' && p[1] != '\0') {
                        p++;
                        switch (*p) {
                        case 'n': ch = '\n'; break;
                        case 'r': ch = '\r'; break;
                        case 't': ch = '\t'; break;
                        case 'b': ch = '\b'; break;
                        case 'f': ch = '\f'; break;
                        case 'u':
                                /* 名字/模式都是 ASCII；\u 只做占位。 */
                                ch = '?';
                                if (p[1] && p[2] && p[3] && p[4]) {
                                        p += 4;
                                }
                                break;
                        default: ch = *p; break;
                        }
                }
                if (n + 1 < cap) {
                        out[n++] = ch;
                }
                p++;
        }
        out[n] = '\0';
        return 1;
}

/* obj 指向 '{'，返回 key 对应 value 的起始位置（未跳过空白）。 */
static const char *json_find_key(const char *obj, const char *key)
{
        const char *p = skip_ws(obj);
        char kbuf[128];

        if (p == NULL || *p != '{') {
                return NULL;
        }
        p++;
        while (*p != '\0') {
                p = skip_ws(p);
                if (*p == '}') {
                        return NULL;
                }
                if (*p != '"') {
                        return NULL;
                }
                if (!json_copy_string(p, kbuf, sizeof(kbuf))) {
                        return NULL;
                }
                p = skip_json_string(p);
                p = skip_ws(p);
                if (*p != ':') {
                        return NULL;
                }
                p = skip_ws(p + 1);
                if (strcmp(kbuf, key) == 0) {
                        return p;
                }
                p = skip_json_value(p);
                p = skip_ws(p);
                if (*p == ',') {
                        p++;
                } else {
                        return NULL;
                }
        }
        return NULL;
}

static int json_get_string(const char *obj, const char *key, char *out,
                           size_t cap)
{
        const char *v = json_find_key(obj, key);
        if (v == NULL || *v != '"') {
                if (cap) {
                        out[0] = '\0';
                }
                return 0;
        }
        return json_copy_string(v, out, cap);
}

static int json_get_int(const char *obj, const char *key, int def)
{
        const char *v = json_find_key(obj, key);
        char *end = NULL;
        long n;

        if (v == NULL) {
                return def;
        }
        n = strtol(v, &end, 10);
        if (end == v) {
                return def;
        }
        return (int)n;
}

static int json_get_bool(const char *obj, const char *key, int def)
{
        const char *v = json_find_key(obj, key);

        if (v == NULL) {
                return def;
        }
        if (strncmp(v, "true", 4) == 0) {
                return 1;
        }
        if (strncmp(v, "false", 5) == 0) {
                return 0;
        }
        return def;
}

static int json_copy_raw(const char *v, char *out, size_t cap)
{
        const char *end;

        if (cap == 0) {
                return 0;
        }
        out[0] = '\0';
        v = skip_ws(v);
        if (v == NULL || *v == '\0') {
                return 0;
        }
        end = skip_json_value(v);
        while (end > v && (end[-1] == ' ' || end[-1] == '\t' ||
                           end[-1] == '\r' || end[-1] == '\n')) {
                end--;
        }
        if ((size_t)(end - v) >= cap) {
                end = v + cap - 1;
        }
        memcpy(out, v, (size_t)(end - v));
        out[end - v] = '\0';
        return 1;
}

static const char *json_array_first(const char *arr)
{
        const char *p = skip_ws(arr);
        if (p == NULL || *p != '[') {
                return NULL;
        }
        p = skip_ws(p + 1);
        if (*p == ']' || *p == '\0') {
                return NULL;
        }
        return p;
}

static const char *json_array_next(const char *item)
{
        const char *p = skip_json_value(item);
        p = skip_ws(p);
        if (p != NULL && *p == ',') {
                p = skip_ws(p + 1);
                if (*p == ']' || *p == '\0') {
                        return NULL;
                }
                return p;
        }
        return NULL;
}

/* ==================== 插件加载 / manifest ==================== */

typedef const plugin_api *(*plugin_get_api_fn)(void);

static const plugin_api *plugin_api_of(const moncfg_plugin *p)
{
        plugin_get_api_fn fn;

        if (p->dll_handle == NULL) {
                return NULL;
        }
        fn = (plugin_get_api_fn)GetProcAddress((HMODULE)p->dll_handle,
                                               "plugin_get_api");
        if (fn == NULL) {
                return NULL;
        }
        return fn();
}

static void copy_port(moncfg_port *dst, const plugin_port_desc *src)
{
        memset(dst, 0, sizeof(*dst));
        if (src->id) {
                strncpy(dst->id, src->id, sizeof(dst->id) - 1);
        }
        if (src->label) {
                strncpy(dst->label, src->label, sizeof(dst->label) - 1);
        }
        if (src->description) {
                strncpy(dst->description, src->description,
                        sizeof(dst->description) - 1);
        }
}

static void load_plugin_metadata(moncfg_plugin *p)
{
        HMODULE mod;
        const plugin_api *api;

        p->metadata_ok = 0;
        p->metadata_error[0] = '\0';
        p->display_name[0] = '\0';
        p->description[0] = '\0';
        p->version[0] = '\0';
        p->input_count = 0;
        p->output_count = 0;

        if (p->dll_path_w[0] == L'\0') {
                snprintf(p->metadata_error, sizeof(p->metadata_error),
                         "未配置 dll");
                return;
        }
        mod = LoadLibraryW(p->dll_path_w);
        if (mod == NULL) {
                snprintf(p->metadata_error, sizeof(p->metadata_error),
                         "LoadLibrary 失败 (error %lu)", (unsigned long)GetLastError());
                return;
        }
        p->dll_handle = mod;
        api = plugin_api_of(p);
        if (api == NULL) {
                snprintf(p->metadata_error, sizeof(p->metadata_error),
                         "缺少导出 plugin_get_api");
                return;
        }
        if (api->api_version != PLUGIN_API_VERSION) {
                snprintf(p->metadata_error, sizeof(p->metadata_error),
                         "ABI v%u，助手需要 v%u（请重新编译插件）",
                         (unsigned)api->api_version,
                         (unsigned)PLUGIN_API_VERSION);
                return;
        }
        if (api->version) {
                strncpy(p->version, api->version, sizeof(p->version) - 1);
        }
        if (api->manifest == NULL) {
                snprintf(p->metadata_error, sizeof(p->metadata_error),
                         "插件未提供 manifest");
                return;
        }
        {
                const plugin_manifest *m = api->manifest;
                uint32_t i;

                if (m->display_name) {
                        strncpy(p->display_name, m->display_name,
                                sizeof(p->display_name) - 1);
                }
                if (m->description) {
                        strncpy(p->description, m->description,
                                sizeof(p->description) - 1);
                }
                if (m->kind && (m->kind[0] == 'M' || m->kind[0] == 'R')) {
                        p->kind = m->kind[0];
                }
                for (i = 0; i < m->input_count && p->input_count < MONCFG_MAX_PORTS;
                     i++) {
                        if (m->inputs && m->inputs[i].id) {
                                copy_port(&p->inputs[p->input_count++],
                                          &m->inputs[i]);
                        }
                }
                for (i = 0; i < m->output_count && p->output_count < MONCFG_MAX_PORTS;
                     i++) {
                        if (m->outputs && m->outputs[i].id) {
                                copy_port(&p->outputs[p->output_count++],
                                          &m->outputs[i]);
                        }
                }
        }
        if (p->display_name[0] == '\0') {
                strncpy(p->display_name, p->name,
                        sizeof(p->display_name) - 1);
        }
        p->metadata_ok = 1;
}

static void load_effective_config(moncfg *cfg, moncfg_plugin *p)
{
        wchar_t dir[512];
        wchar_t path[512];
        wchar_t *slash;
        size_t i;

        wcsncpy(dir, p->dll_path_w, 512);
        slash = wcsrchr(dir, L'\\');
        if (slash) {
                *slash = L'\0';
        }
        p->config_path[0] = '\0';
        p->config_path_w[0] = L'\0';

        /* 优先 DLL 同目录，其次 PC_Monitor 根目录。 */
        {
                wchar_t name_w[128];
                wchar_t name_cfg[160];

                u8_to_w(p->name, name_w, 128);
                wcsncpy(name_cfg, name_w, 160 - 16);
                name_cfg[160 - 16] = L'\0';
                wcscat(name_cfg, L"_config.json");
                wjoin(path, 512, dir, name_cfg);
                if (!file_exists_w(path)) {
                        wjoin(path, 512, cfg->dir, name_cfg);
                }
        }
        if (file_exists_w(path)) {
                read_text_w(path, p->config_json, sizeof(p->config_json));
                wcsncpy(p->config_path_w, path, 512);
                w_to_u8(path, p->config_path, sizeof(p->config_path));
                for (i = 0; p->config_path[i] != '\0'; i++) {
                        if (p->config_path[i] == '\\') {
                                p->config_path[i] = '/';
                        }
                }
        } else if (p->inline_config[0] != '\0') {
                strncpy(p->config_json, p->inline_config,
                        sizeof(p->config_json) - 1);
        } else {
                strcpy(p->config_json, "{}");
        }
}

/* ==================== 绑定 ==================== */

int moncfg_has_binding(const moncfg *cfg, const char *mode, const char *exec)
{
        int i;

        for (i = 0; i < cfg->binding_count; i++) {
                if (strcmp(cfg->bindings[i].mode, mode) == 0 &&
                    strcmp(cfg->bindings[i].exec, exec) == 0) {
                        return 1;
                }
        }
        return 0;
}

static int add_binding_internal(moncfg *cfg, const char *mode, const char *exec)
{
        moncfg_binding *b;

        if (cfg->binding_count >= MONCFG_MAX_BINDINGS) {
                return 0;
        }
        b = &cfg->bindings[cfg->binding_count++];
        memset(b, 0, sizeof(*b));
        strncpy(b->mode, mode, sizeof(b->mode) - 1);
        strncpy(b->exec, exec, sizeof(b->exec) - 1);
        return 1;
}

int moncfg_add_binding(moncfg *cfg, const char *mode, const char *exec)
{
        if (mode == NULL || exec == NULL || mode[0] == '\0' ||
            exec[0] == '\0') {
                return 0;
        }
        if (moncfg_has_binding(cfg, mode, exec)) {
                return 1;
        }
        return add_binding_internal(cfg, mode, exec);
}

int moncfg_remove_binding(moncfg *cfg, const char *mode, const char *exec)
{
        int i;
        int found = 0;

        for (i = 0; i < cfg->binding_count; i++) {
                if (strcmp(cfg->bindings[i].mode, mode) == 0 &&
                    strcmp(cfg->bindings[i].exec, exec) == 0) {
                        int j;
                        for (j = i; j + 1 < cfg->binding_count; j++) {
                                cfg->bindings[j] = cfg->bindings[j + 1];
                        }
                        cfg->binding_count--;
                        found = 1;
                        i--;
                }
        }
        return found;
}

int moncfg_toggle_binding(moncfg *cfg, const char *mode, const char *exec)
{
        if (moncfg_has_binding(cfg, mode, exec)) {
                moncfg_remove_binding(cfg, mode, exec);
                return 0;
        }
        return moncfg_add_binding(cfg, mode, exec) ? 1 : -1;
}

moncfg_plugin *moncfg_find_monitor(moncfg *cfg, const char *name)
{
        int i;

        for (i = 0; i < cfg->monitor_count; i++) {
                if (strcmp(cfg->monitors[i].name, name) == 0) {
                        return &cfg->monitors[i];
                }
        }
        return NULL;
}

moncfg_plugin *moncfg_find_executor(moncfg *cfg, const char *name)
{
        int i;

        for (i = 0; i < cfg->executor_count; i++) {
                if (strcmp(cfg->executors[i].name, name) == 0) {
                        return &cfg->executors[i];
                }
        }
        return NULL;
}

const char *moncfg_mode_label(const char *mode)
{
        if (mode == NULL) {
                return "";
        }
        if (strcmp(mode, "typing") == 0) return "打字";
        if (strcmp(mode, "browsing") == 0) return "浏览";
        if (strcmp(mode, "game") == 0) return "游戏";
        if (strcmp(mode, "watching") == 0) return "观影";
        if (strcmp(mode, "always") == 0) return "常驻";
        return mode;
}

/* 确保 config.json 里已有绑定对应的 R 输入口（即使 DLL manifest 没声明）。 */
static void ensure_binding_ports(moncfg *cfg)
{
        int e;
        int b;

        for (e = 0; e < cfg->executor_count; e++) {
                moncfg_plugin *p = &cfg->executors[e];
                for (b = 0; b < cfg->binding_count; b++) {
                        int k;
                        int found = 0;
                        if (strcmp(cfg->bindings[b].exec, p->name) != 0) {
                                continue;
                        }
                        if (strcmp(cfg->bindings[b].mode, "always") == 0) {
                                continue;
                        }
                        for (k = 0; k < p->input_count; k++) {
                                if (strcmp(p->inputs[k].id,
                                           cfg->bindings[b].mode) == 0) {
                                        found = 1;
                                        break;
                                }
                        }
                        if (!found && p->input_count < MONCFG_MAX_PORTS) {
                                moncfg_port *port = &p->inputs[p->input_count++];
                                memset(port, 0, sizeof(*port));
                                strncpy(port->id, cfg->bindings[b].mode,
                                        sizeof(port->id) - 1);
                                strncpy(port->label,
                                        moncfg_mode_label(cfg->bindings[b].mode),
                                        sizeof(port->label) - 1);
                                strncpy(port->description,
                                        "config.json 中已存在的绑定",
                                        sizeof(port->description) - 1);
                        }
                }
        }
}

/* ==================== M→R 图形化连接 ==================== */

static int monitor_reports_mode(const moncfg_plugin *m, const char *mode)
{
        int i;

        for (i = 0; i < m->output_count; i++) {
                if (strcmp(m->outputs[i].id, mode) == 0) {
                        return 1;
                }
        }
        return 0;
}

int moncfg_link_monitor(moncfg *cfg, const char *monitor, const char *mode,
                        const char *exec)
{
        moncfg_plugin *m = moncfg_find_monitor(cfg, monitor);

        if (m == NULL || mode == NULL || exec == NULL || mode[0] == '\0' ||
            exec[0] == '\0') {
                return 0;
        }
        strncpy(m->link_mode, mode, sizeof(m->link_mode) - 1);
        m->link_mode[sizeof(m->link_mode) - 1] = '\0';
        strncpy(m->link_exec, exec, sizeof(m->link_exec) - 1);
        m->link_exec[sizeof(m->link_exec) - 1] = '\0';
        moncfg_rebuild_bindings(cfg);
        ensure_binding_ports(cfg);
        return 1;
}

int moncfg_unlink_monitor(moncfg *cfg, const char *monitor)
{
        moncfg_plugin *m = moncfg_find_monitor(cfg, monitor);

        if (m == NULL || m->link_exec[0] == '\0') {
                return 0;
        }
        m->link_mode[0] = '\0';
        m->link_exec[0] = '\0';
        moncfg_rebuild_bindings(cfg);
        return 1;
}

int moncfg_unlink_input(moncfg *cfg, const char *mode, const char *exec)
{
        int i;
        int found = 0;

        for (i = 0; i < cfg->monitor_count; i++) {
                moncfg_plugin *m = &cfg->monitors[i];
                if (strcmp(m->link_mode, mode) == 0 &&
                    strcmp(m->link_exec, exec) == 0) {
                        m->link_mode[0] = '\0';
                        m->link_exec[0] = '\0';
                        found = 1;
                }
        }
        if (found) {
                moncfg_rebuild_bindings(cfg);
        }
        return found;
}

void moncfg_rebuild_bindings(moncfg *cfg)
{
        char always[MONCFG_MAX_BINDINGS][MONCFG_NAME_MAX];
        int always_count = 0;
        int i;

        for (i = 0; i < cfg->binding_count; i++) {
                if (strcmp(cfg->bindings[i].mode, "always") == 0 &&
                    always_count < MONCFG_MAX_BINDINGS) {
                        strncpy(always[always_count], cfg->bindings[i].exec,
                                MONCFG_NAME_MAX - 1);
                        always[always_count][MONCFG_NAME_MAX - 1] = '\0';
                        always_count++;
                }
        }
        cfg->binding_count = 0;
        for (i = 0; i < always_count; i++) {
                moncfg_add_binding(cfg, "always", always[i]);
        }
        for (i = 0; i < cfg->monitor_count; i++) {
                moncfg_plugin *m = &cfg->monitors[i];
                if (m->link_exec[0] != '\0' && m->link_mode[0] != '\0') {
                        moncfg_add_binding(cfg, m->link_mode, m->link_exec);
                }
        }
}

void moncfg_infer_links(moncfg *cfg)
{
        typedef struct bind_rank {
                int index;
                int claimants;
        } bind_rank;
        bind_rank ranks[MONCFG_MAX_BINDINGS];
        int rank_count = 0;
        int i;
        int j;

        for (i = 0; i < cfg->monitor_count; i++) {
                cfg->monitors[i].link_mode[0] = '\0';
                cfg->monitors[i].link_exec[0] = '\0';
        }
        for (i = 0; i < cfg->binding_count; i++) {
                int claimants = 0;
                if (strcmp(cfg->bindings[i].mode, "always") == 0) {
                        continue;
                }
                for (j = 0; j < cfg->monitor_count; j++) {
                        if (monitor_reports_mode(&cfg->monitors[j],
                                                 cfg->bindings[i].mode)) {
                                claimants++;
                        }
                }
                ranks[rank_count].index = i;
                ranks[rank_count].claimants = claimants;
                rank_count++;
        }
        /* 独占模式（claimants 少）优先，保证一个 M 只拿到一个 R。 */
        for (i = 1; i < rank_count; i++) {
                bind_rank key = ranks[i];
                j = i - 1;
                while (j >= 0 && ranks[j].claimants > key.claimants) {
                        ranks[j + 1] = ranks[j];
                        j--;
                }
                ranks[j + 1] = key;
        }
        for (i = 0; i < rank_count; i++) {
                moncfg_binding *b = &cfg->bindings[ranks[i].index];
                for (j = 0; j < cfg->monitor_count; j++) {
                        moncfg_plugin *m = &cfg->monitors[j];
                        if (m->link_exec[0] != '\0') {
                                continue;
                        }
                        if (!monitor_reports_mode(m, b->mode)) {
                                continue;
                        }
                        strncpy(m->link_mode, b->mode,
                                sizeof(m->link_mode) - 1);
                        m->link_mode[sizeof(m->link_mode) - 1] = '\0';
                        strncpy(m->link_exec, b->exec,
                                sizeof(m->link_exec) - 1);
                        m->link_exec[sizeof(m->link_exec) - 1] = '\0';
                }
        }
}

/* ==================== 箭头行为指令 ==================== */

static void parse_action_object(const char *obj, moncfg_action *a)
{
        char type[32] = "";

        memset(a, 0, sizeof(*a));
        json_get_string(obj, "type", type, sizeof(type));
        if (strcmp(type, "serial") == 0) {
                a->type = MONCFG_ACT_SERIAL;
                json_get_string(obj, "cmd", a->text, sizeof(a->text));
        } else if (strcmp(type, "delay") == 0) {
                a->type = MONCFG_ACT_DELAY;
                a->value = json_get_int(obj, "ms", 100);
                if (a->value < 0) a->value = 0;
        } else if (strcmp(type, "wait_serial") == 0) {
                a->type = MONCFG_ACT_WAIT_SERIAL;
                json_get_string(obj, "match", a->text, sizeof(a->text));
                a->value = json_get_int(obj, "timeout_ms", 2000);
                if (a->value < 0) a->value = 0;
        } else if (strcmp(type, "log") == 0) {
                a->type = MONCFG_ACT_LOG;
                json_get_string(obj, "text", a->text, sizeof(a->text));
        }
}

static void parse_behaviors(moncfg *cfg, const char *beh)
{
        const char *p;

        if (beh == NULL || *beh != '{') {
                return;
        }
        p = skip_ws(beh + 1);
        while (*p != '\0' && *p != '}') {
                char monitor[MONCFG_NAME_MAX];
                const char *list;
                moncfg_plugin *m;

                if (!json_copy_string(p, monitor, sizeof(monitor))) {
                        break;
                }
                p = skip_json_string(p);
                p = skip_ws(p);
                if (*p != ':') {
                        break;
                }
                p = skip_ws(p + 1);
                m = moncfg_find_monitor(cfg, monitor);
                list = json_array_first(p);
                while (list != NULL) {
                        if (*list == '{' && m != NULL &&
                            m->action_count < MONCFG_MAX_ACTIONS) {
                                parse_action_object(
                                    list, &m->actions[m->action_count]);
                                if (m->actions[m->action_count].type ==
                                        MONCFG_ACT_SERIAL &&
                                    m->actions[m->action_count].text[0] !=
                                        '\0') {
                                        m->action_count++;
                                } else if (m->actions[m->action_count].type !=
                                           MONCFG_ACT_SERIAL) {
                                        m->action_count++;
                                }
                        }
                        list = json_array_next(list);
                }
                p = skip_json_value(p);
                p = skip_ws(p);
                if (*p == ',') {
                        p = skip_ws(p + 1);
                } else {
                        break;
                }
        }
}

int moncfg_add_action(moncfg *cfg, const char *monitor,
                      const moncfg_action *action)
{
        moncfg_plugin *m = moncfg_find_monitor(cfg, monitor);

        if (m == NULL || action == NULL ||
            m->action_count >= MONCFG_MAX_ACTIONS) {
                return 0;
        }
        m->actions[m->action_count++] = *action;
        return 1;
}

int moncfg_remove_action(moncfg *cfg, const char *monitor, int index)
{
        moncfg_plugin *m = moncfg_find_monitor(cfg, monitor);
        int i;

        if (m == NULL || index < 0 || index >= m->action_count) {
                return 0;
        }
        for (i = index; i + 1 < m->action_count; i++) {
                m->actions[i] = m->actions[i + 1];
        }
        m->action_count--;
        return 1;
}

/* ==================== 加载 ==================== */

void moncfg_init(moncfg *cfg, const wchar_t *exe_dir)
{
        memset(cfg, 0, sizeof(*cfg));
        if (exe_dir) {
                wcsncpy(cfg->exe_dir, exe_dir, 511);
        }
        wcsncpy(cfg->dir, cfg->exe_dir, 511);
        {
                size_t n = wcslen(cfg->dir);
                if (n + 12 < 512) {
                        wcscat(cfg->dir, L"\\PC_Monitor");
                }
        }
        wcsncpy(cfg->config_path, cfg->dir, 511);
        wcscat(cfg->config_path, L"\\config.json");
        w_to_u8(cfg->config_path, cfg->config_path_u8,
                sizeof(cfg->config_path_u8));
}

static void parse_plugin_object(moncfg *cfg, moncfg_plugin *p, const char *obj,
                                char kind)
{
        memset(p, 0, sizeof(*p));
        p->kind = kind;
        p->cooldown_ms = 10000;
        json_get_string(obj, "name", p->name, sizeof(p->name));
        json_get_string(obj, "dll", p->dll, sizeof(p->dll));
        p->enabled = json_get_bool(obj, "enabled", 1);
        if (kind == 'M') {
                p->persist = json_get_bool(obj, "persist", 0);
                p->cooldown_ms = json_get_int(obj, "cooldown_ms", 10000);
        }
        {
                const char *raw = json_find_key(obj, "config");
                if (raw != NULL) {
                        json_copy_raw(raw, p->inline_config,
                                      sizeof(p->inline_config));
                }
        }
        if (p->name[0] == '\0') {
                return;
        }
        make_plugin_path(cfg, p->dll, p->dll_path_w, 512);
        w_to_u8(p->dll_path_w, p->dll_path, sizeof(p->dll_path));
        load_plugin_metadata(p);
        if (p->display_name[0] == '\0') {
                strncpy(p->display_name, p->name,
                        sizeof(p->display_name) - 1);
        }
        load_effective_config(cfg, p);
}

int moncfg_load(moncfg *cfg)
{
        char *text;
        const char *arr;
        const char *it;
        size_t cap = 512 * 1024;
        size_t n;

        cfg->error[0] = '\0';
        cfg->monitor_count = 0;
        cfg->executor_count = 0;
        cfg->binding_count = 0;
        cfg->version = 3;
        cfg->analysis_interval_ms = 5000;
        cfg->min_probability = 50;

        if (!file_exists_w(cfg->config_path)) {
                snprintf(cfg->error, sizeof(cfg->error),
                         "未找到 %s（请把 PC_Monitor 发布目录放到 test\\E_Ass\\PC_Monitor）",
                         cfg->config_path_u8);
                return 0;
        }
        text = (char *)malloc(cap);
        if (text == NULL) {
                snprintf(cfg->error, sizeof(cfg->error), "内存不足");
                return 0;
        }
        if (!read_text_w(cfg->config_path, text, cap)) {
                free(text);
                snprintf(cfg->error, sizeof(cfg->error), "无法读取 config.json");
                return 0;
        }
        n = strlen(text);
        if (n == 0) {
                free(text);
                snprintf(cfg->error, sizeof(cfg->error), "config.json 为空");
                return 0;
        }

        cfg->version = json_get_int(text, "version", 3);
        cfg->analysis_interval_ms =
            json_get_int(text, "analysis_interval_ms", 5000);
        cfg->min_probability = json_get_int(text, "min_probability", 50);

        arr = json_find_key(text, "monitors");
        it = json_array_first(arr);
        while (it != NULL && cfg->monitor_count < MONCFG_MAX_MONITORS) {
                if (*it == '{') {
                        moncfg_plugin *p = &cfg->monitors[cfg->monitor_count];
                        parse_plugin_object(cfg, p, it, 'M');
                        if (p->name[0] != '\0') {
                                cfg->monitor_count++;
                        }
                }
                it = json_array_next(it);
        }
        arr = json_find_key(text, "executors");
        it = json_array_first(arr);
        while (it != NULL && cfg->executor_count < MONCFG_MAX_EXECUTORS) {
                if (*it == '{') {
                        moncfg_plugin *p = &cfg->executors[cfg->executor_count];
                        parse_plugin_object(cfg, p, it, 'R');
                        if (p->name[0] != '\0') {
                                cfg->executor_count++;
                        }
                }
                it = json_array_next(it);
        }

        /* bindings: { "mode": [ "exec", ... ], ... } */
        arr = json_find_key(text, "bindings");
        if (arr != NULL && *arr == '{') {
                const char *p = skip_ws(arr + 1);
                while (*p != '\0' && *p != '}') {
                        char mode[MONCFG_MODE_MAX];
                        const char *list;
                        if (!json_copy_string(p, mode, sizeof(mode))) {
                                break;
                        }
                        p = skip_json_string(p);
                        p = skip_ws(p);
                        if (*p != ':') {
                                break;
                        }
                        p = skip_ws(p + 1);
                        list = json_array_first(p);
                        while (list != NULL) {
                                char exec[MONCFG_NAME_MAX];
                                if (json_copy_string(list, exec,
                                                     sizeof(exec))) {
                                        add_binding_internal(cfg, mode, exec);
                                }
                                list = json_array_next(list);
                        }
                        p = skip_json_value(p);
                        p = skip_ws(p);
                        if (*p == ',') {
                                p = skip_ws(p + 1);
                        } else {
                                break;
                        }
                }
        }
        parse_behaviors(cfg, json_find_key(text, "behaviors"));
        free(text);
        moncfg_infer_links(cfg);
        moncfg_rebuild_bindings(cfg);
        ensure_binding_ports(cfg);
        return 1;
}

void moncfg_free(moncfg *cfg)
{
        int i;

        for (i = 0; i < cfg->monitor_count; i++) {
                if (cfg->monitors[i].dll_handle) {
                        FreeLibrary((HMODULE)cfg->monitors[i].dll_handle);
                        cfg->monitors[i].dll_handle = NULL;
                }
        }
        for (i = 0; i < cfg->executor_count; i++) {
                if (cfg->executors[i].dll_handle) {
                        FreeLibrary((HMODULE)cfg->executors[i].dll_handle);
                        cfg->executors[i].dll_handle = NULL;
                }
        }
}

/* ==================== 保存 ==================== */

static void write_json_string(FILE *f, const char *s)
{
        const unsigned char *p = (const unsigned char *)s;

        fputc('"', f);
        for (; *p; p++) {
                switch (*p) {
                case '"': fputs("\\\"", f); break;
                case '\\': fputs("\\\\", f); break;
                case '\n': fputs("\\n", f); break;
                case '\r': fputs("\\r", f); break;
                case '\t': fputs("\\t", f); break;
                default:
                        if (*p < 0x20) {
                                fprintf(f, "\\u%04x", *p);
                        } else {
                                fputc(*p, f);
                        }
                }
        }
        fputc('"', f);
}

static void write_plugin_entry(FILE *f, const moncfg_plugin *p, int is_monitor,
                               int last)
{
        fputs("    {\n      \"name\": ", f);
        write_json_string(f, p->name);
        fputs(",\n      \"dll\": ", f);
        write_json_string(f, p->dll);
        fprintf(f, ",\n      \"enabled\": %s,\n",
                p->enabled ? "true" : "false");
        if (is_monitor) {
                fprintf(f, "      \"persist\": %s,\n",
                        p->persist ? "true" : "false");
                fprintf(f, "      \"cooldown_ms\": %d,\n", p->cooldown_ms);
        }
        fputs("      \"config\": ", f);
        if (p->inline_config[0] == '{' || p->inline_config[0] == '[') {
                fputs(p->inline_config, f);
        } else {
                fputs("{}", f);
        }
        fputs("\n    }", f);
        if (!last) {
                fputc(',', f);
        }
        fputc('\n', f);
}

static void write_action(FILE *f, const moncfg_action *a, int last)
{
        fputs("      { \"type\": ", f);
        if (a->type == MONCFG_ACT_SERIAL) {
                fputs("\"serial\", \"cmd\": ", f);
                write_json_string(f, a->text);
        } else if (a->type == MONCFG_ACT_DELAY) {
                fprintf(f, "\"delay\", \"ms\": %d", a->value);
        } else if (a->type == MONCFG_ACT_WAIT_SERIAL) {
                fputs("\"wait_serial\", \"match\": ", f);
                write_json_string(f, a->text);
                fprintf(f, ", \"timeout_ms\": %d", a->value);
        } else {
                fputs("\"log\", \"text\": ", f);
                write_json_string(f, a->text);
        }
        fputs(" }", f);
        if (!last) {
                fputc(',', f);
        }
        fputc('\n', f);
}

int moncfg_save(moncfg *cfg)
{
        FILE *f;
        int i;
        char modes[MONCFG_MAX_BINDINGS][MONCFG_MODE_MAX];
        int mode_count = 0;
        int has_behavior = 0;

        moncfg_rebuild_bindings(cfg);
        ensure_binding_ports(cfg);
        f = _wfopen(cfg->config_path, L"wb");
        if (f == NULL) {
                return 0;
        }
        fprintf(f, "{\n  \"version\": %d,\n", cfg->version ? cfg->version : 3);
        fprintf(f, "  \"analysis_interval_ms\": %d,\n",
                cfg->analysis_interval_ms);
        fprintf(f, "  \"min_probability\": %d,\n", cfg->min_probability);

        fputs("  \"monitors\": [\n", f);
        for (i = 0; i < cfg->monitor_count; i++) {
                write_plugin_entry(f, &cfg->monitors[i], 1,
                                   i + 1 == cfg->monitor_count);
        }
        fputs("  ],\n  \"executors\": [\n", f);
        for (i = 0; i < cfg->executor_count; i++) {
                write_plugin_entry(f, &cfg->executors[i], 0,
                                   i + 1 == cfg->executor_count);
        }
        fputs("  ],\n  \"bindings\": {\n", f);

        /* 先固定输出标准模式（即使为空），再追加配置里出现的自定义模式。 */
        {
                static const char *std_modes[] = {
                    "typing", "browsing", "game", "watching", "always",
                };
                for (i = 0; i < (int)(sizeof(std_modes) / sizeof(std_modes[0]));
                     i++) {
                        if (mode_count < MONCFG_MAX_BINDINGS) {
                                strncpy(modes[mode_count], std_modes[i],
                                        MONCFG_MODE_MAX - 1);
                                modes[mode_count][MONCFG_MODE_MAX - 1] = '\0';
                                mode_count++;
                        }
                }
        }
        for (i = 0; i < cfg->binding_count; i++) {
                int k;
                int seen = 0;
                for (k = 0; k < mode_count; k++) {
                        if (strcmp(modes[k], cfg->bindings[i].mode) == 0) {
                                seen = 1;
                                break;
                        }
                }
                if (!seen && mode_count < MONCFG_MAX_BINDINGS) {
                        strncpy(modes[mode_count], cfg->bindings[i].mode,
                                sizeof(modes[mode_count]) - 1);
                        modes[mode_count][sizeof(modes[mode_count]) - 1] = '\0';
                        mode_count++;
                }
        }
        for (i = 0; i < mode_count; i++) {
                int first = 1;
                int k;
                fputs("    ", f);
                write_json_string(f, modes[i]);
                fputs(": [", f);
                for (k = 0; k < cfg->binding_count; k++) {
                        if (strcmp(cfg->bindings[k].mode, modes[i]) != 0) {
                                continue;
                        }
                        if (!first) {
                                fputs(", ", f);
                        }
                        write_json_string(f, cfg->bindings[k].exec);
                        first = 0;
                }
                fputs("]", f);
                if (i + 1 != mode_count) {
                        fputc(',', f);
                }
                fputc('\n', f);
        }
        fputs("  }", f);

        {
                int has_links = 0;
                int first = 1;
                for (i = 0; i < cfg->monitor_count; i++) {
                        if (cfg->monitors[i].link_exec[0] != '\0') {
                                has_links = 1;
                        }
                }
                if (has_links) {
                        fputs(",\n  \"links\": [\n", f);
                        for (i = 0; i < cfg->monitor_count; i++) {
                                moncfg_plugin *m = &cfg->monitors[i];
                                if (m->link_exec[0] == '\0') {
                                        continue;
                                }
                                if (!first) {
                                        fputs(",\n", f);
                                }
                                fputs("    {\"monitor\": ", f);
                                write_json_string(f, m->name);
                                fputs(", \"mode\": ", f);
                                write_json_string(f, m->link_mode);
                                fputs(", \"exec\": ", f);
                                write_json_string(f, m->link_exec);
                                fputc('}', f);
                                first = 0;
                        }
                        fputs("\n  ]", f);
                }
        }
        for (i = 0; i < cfg->monitor_count; i++) {
                if (cfg->monitors[i].action_count > 0) {
                        has_behavior = 1;
                }
        }
        if (has_behavior) {
                int first_mon = 1;
                fputs(",\n  \"behaviors\": {\n", f);
                for (i = 0; i < cfg->monitor_count; i++) {
                        moncfg_plugin *m = &cfg->monitors[i];
                        int k;
                        if (m->action_count == 0) {
                                continue;
                        }
                        if (!first_mon) {
                                fputs(",\n", f);
                        }
                        fputs("    ", f);
                        write_json_string(f, m->name);
                        fputs(": [\n", f);
                        for (k = 0; k < m->action_count; k++) {
                                write_action(f, &m->actions[k],
                                             k + 1 == m->action_count);
                        }
                        fputs("    ]", f);
                        first_mon = 0;
                }
                fputs("\n  }", f);
        }
        fputs("\n}\n", f);
        fclose(f);
        return 1;
}

/* ==================== 仿真 ==================== */

#define SIM_MAX_PROBS 32
#define SIM_MAX_LINES 512
#define SIM_MAX_LEN 256

typedef struct sim_prob {
        char mode[MONCFG_MODE_MAX];
        int prob;
} sim_prob;

typedef struct sim_ctx {
        uint64_t now;
        int connected;
        int fullscreen;
        plugin_foreground fg;
        sim_prob probs[SIM_MAX_PROBS];
        int prob_count;
        int line_count;
        char *out;
        size_t cap;
        size_t used;
} sim_ctx;

static void sim_append(sim_ctx *s, const char *fmt, ...)
{
        va_list ap;
        int n;

        if (s->used + 1 >= s->cap) {
                return;
        }
        va_start(ap, fmt);
        n = vsnprintf(s->out + s->used, s->cap - s->used, fmt, ap);
        va_end(ap);
        if (n > 0) {
                s->used += (size_t)n;
                if (s->used >= s->cap) {
                        s->used = s->cap - 1;
                        s->out[s->used] = '\0';
                }
        }
}

static int sim_send_line(void *ctx, const char *line)
{
        sim_ctx *s = (sim_ctx *)ctx;
        if (s == NULL) {
                return 0;
        }
        s->line_count++;
        sim_append(s, "  [串口] %s\n", line ? line : "");
        return 1;
}

static int sim_is_connected(void *ctx)
{
        (void)ctx;
        return 1;
}

static uint64_t sim_now_ms(void *ctx)
{
        sim_ctx *s = (sim_ctx *)ctx;
        return s ? s->now : 0;
}

static void sim_log(void *ctx, int level, const char *message)
{
        sim_ctx *s = (sim_ctx *)ctx;
        static const char *levels[] = {"info", "warn", "error"};
        const char *lv = (level >= 0 && level <= 2) ? levels[level] : "info";
        (void)lv;
        sim_append(s, "  [插件] %s\n", message ? message : "");
}

static int sim_set_mode(void *ctx, const char *mode)
{
        sim_ctx *s = (sim_ctx *)ctx;
        int i;

        if (s == NULL || mode == NULL || mode[0] == '\0') {
                return 0;
        }
        for (i = 0; i < s->prob_count; i++) {
                if (strcmp(s->probs[i].mode, mode) == 0) {
                        s->probs[i].prob = 100;
                        return 1;
                }
        }
        if (s->prob_count < SIM_MAX_PROBS) {
                strncpy(s->probs[s->prob_count].mode, mode,
                        sizeof(s->probs[s->prob_count].mode) - 1);
                s->probs[s->prob_count].prob = 100;
                s->prob_count++;
        }
        return 1;
}

static int sim_get_foreground(void *ctx, plugin_foreground *out)
{
        sim_ctx *s = (sim_ctx *)ctx;
        if (s == NULL || out == NULL) {
                return 0;
        }
        *out = s->fg;
        return out->exe[0] ? 1 : 0;
}

static uint32_t sim_get_idle_ms(void *ctx)
{
        (void)ctx;
        return 0;
}

static int sim_report_probability(void *ctx, const char *mode, int prob)
{
        sim_ctx *s = (sim_ctx *)ctx;
        int i;

        if (s == NULL || mode == NULL || mode[0] == '\0') {
                return 0;
        }
        if (prob < 0) prob = 0;
        if (prob > 100) prob = 100;
        for (i = 0; i < s->prob_count; i++) {
                if (strcmp(s->probs[i].mode, mode) == 0) {
                        s->probs[i].prob = prob;
                        return 1;
                }
        }
        if (s->prob_count < SIM_MAX_PROBS) {
                strncpy(s->probs[s->prob_count].mode, mode,
                        sizeof(s->probs[s->prob_count].mode) - 1);
                s->probs[s->prob_count].prob = prob;
                s->prob_count++;
        }
        return 1;
}

static int sim_is_fullscreen(void *ctx)
{
        sim_ctx *s = (sim_ctx *)ctx;
        return s ? s->fullscreen : 0;
}

static void sim_make_host(plugin_host_api *host, sim_ctx *s)
{
        memset(host, 0, sizeof(*host));
        host->api_version = PLUGIN_API_VERSION;
        host->ctx = s;
        host->send_line = sim_send_line;
        host->is_connected = sim_is_connected;
        host->now_ms = sim_now_ms;
        host->log = sim_log;
        host->set_mode = sim_set_mode;
        host->get_foreground = sim_get_foreground;
        host->get_idle_ms = sim_get_idle_ms;
        host->report_probability = sim_report_probability;
        host->is_fullscreen = sim_is_fullscreen;
}

static const plugin_api *sim_init_plugin(moncfg_plugin *p,
                                         const plugin_host_api *host,
                                         sim_ctx *s, const char *role)
{
        const plugin_api *api = plugin_api_of(p);
        int rc;

        if (api == NULL) {
                sim_append(s, "[错误] %s %s 无法读取插件接口\n", role, p->name);
                return NULL;
        }
        if (api->api_version != PLUGIN_API_VERSION) {
                sim_append(s, "[错误] %s %s ABI 版本 %u != %u\n", role, p->name,
                           (unsigned)api->api_version,
                           (unsigned)PLUGIN_API_VERSION);
                return NULL;
        }
        rc = api->init ? api->init(host, p->config_json) : 0;
        if (rc != 0) {
                sim_append(s, "[错误] %s %s init 返回 %d\n", role, p->name, rc);
                if (api->shutdown) {
                        api->shutdown();
                }
                return NULL;
        }
        if (api->enable) {
                rc = api->enable();
                if (rc != 0) {
                        sim_append(s, "[错误] %s %s enable 返回 %d\n", role,
                                   p->name, rc);
                        if (api->disable) {
                                api->disable();
                        }
                        if (api->shutdown) {
                                api->shutdown();
                        }
                        return NULL;
                }
        }
        sim_append(s, "[加载] %s %s v%s\n", role, p->name,
                   p->version[0] ? p->version : "?");
        return api;
}

static void sim_shutdown_plugin(const plugin_api *api, const char *role,
                                moncfg_plugin *p, sim_ctx *s)
{
        if (api == NULL) {
                return;
        }
        if (api->disable) {
                api->disable();
        }
        if (api->shutdown) {
                api->shutdown();
        }
        sim_append(s, "[卸载] %s %s\n", role, p->name);
}

static void sim_key(sim_ctx *s, const plugin_api *api, const char *text)
{
        plugin_key_event ev;

        memset(&ev, 0, sizeof(ev));
        ev.vk = (uint32_t)(unsigned char)text[0];
        ev.text = text;
        ev.text_len = 1;
        if (api->on_key) {
                api->on_key(&ev);
        }
        s->now += 80;
}

static int plugin_accepts_mode(const moncfg_plugin *p, const char *mode)
{
        int i;

        for (i = 0; i < p->input_count; i++) {
                if (strcmp(p->inputs[i].id, mode) == 0) {
                        return 1;
                }
        }
        return 0;
}

static int plugin_outputs_mode(const moncfg_plugin *p, const char *mode)
{
        int i;

        for (i = 0; i < p->output_count; i++) {
                if (strcmp(p->outputs[i].id, mode) == 0) {
                        return 1;
                }
        }
        return 0;
}

static int is_letter_rain(const moncfg_plugin *p)
{
        return strstr(p->name, "letter") != NULL ||
               plugin_accepts_mode(p, "typing");
}

static int is_coin_rain(const moncfg_plugin *p)
{
        return strstr(p->name, "coin") != NULL;
}

static void sim_run_executor(moncfg_plugin *p, const plugin_host_api *host,
                             sim_ctx *s)
{
        const plugin_api *api = sim_init_plugin(p, host, s, "R");
        int i;

        if (api == NULL) {
                return;
        }
        if (is_letter_rain(p)) {
                static const char *keys[] = {"H", "E", "L", "L", "O"};
                sim_append(s, "[模拟] %s：注入 5 次打字\n", p->name);
                for (i = 0; i < 5; i++) {
                        sim_key(s, api, keys[i]);
                        if (api->on_tick) {
                                api->on_tick(s->now);
                        }
                }
                for (i = 0; i < 8; i++) {
                        s->now += 200;
                        if (api->on_tick) {
                                api->on_tick(s->now);
                        }
                }
        } else if (is_coin_rain(p)) {
                sim_append(s, "[模拟] %s：推进 2.5s（100ms tick）\n", p->name);
                for (i = 0; i < 25; i++) {
                        s->now += 100;
                        if (api->on_tick) {
                                api->on_tick(s->now);
                        }
                }
        } else {
                uint32_t step = p->kind == 'R' ? 100 : 500;
                sim_append(s, "[模拟] %s：推进 10 个 tick\n", p->name);
                for (i = 0; i < 10; i++) {
                        s->now += step;
                        if (api->on_tick) {
                                api->on_tick(s->now);
                        }
                }
        }
        sim_shutdown_plugin(api, "R", p, s);
}

static void sim_set_scene(sim_ctx *s, int scenario)
{
        memset(&s->fg, 0, sizeof(s->fg));
        s->fullscreen = 0;
        if (scenario == 1) {
                strncpy(s->fg.exe, "vlc.exe", sizeof(s->fg.exe) - 1);
                strncpy(s->fg.title, "Simulated Player",
                        sizeof(s->fg.title) - 1);
                s->fullscreen = 1;
        } else {
                strncpy(s->fg.exe, "chrome.exe", sizeof(s->fg.exe) - 1);
                strncpy(s->fg.title, "Simulated Browser",
                        sizeof(s->fg.title) - 1);
        }
}

int moncfg_simulate(moncfg *cfg, int scenario, char *out, size_t out_cap)
{
        plugin_host_api host;
        sim_ctx s;
        const plugin_api *m_api[MONCFG_MAX_MONITORS];
        int m_count = 0;
        int i;
        int best = -1;
        const char *best_mode = NULL;
        int best_prob = 0;
        char enabled_names[MONCFG_MAX_EXECUTORS][MONCFG_NAME_MAX];
        int enabled_count = 0;

        if (out == NULL || out_cap == 0) {
                return 0;
        }
        out[0] = '\0';
        memset(&s, 0, sizeof(s));
        memset(m_api, 0, sizeof(m_api));
        s.out = out;
        s.cap = out_cap;
        s.now = 1000;
        s.connected = 1;
        sim_make_host(&host, &s);
        sim_set_scene(&s, scenario);

        sim_append(&s, "[仿真] 场景：%s（内置模拟前台窗口）\n",
                   scenario == 0 ? "打字" :
                   scenario == 1 ? "全屏观影" : "浏览器浏览");

        /* 1) 所有 M 并行分析（这里顺序调用，结果一致）。 */
        for (i = 0; i < cfg->monitor_count; i++) {
                moncfg_plugin *p = &cfg->monitors[i];
                const plugin_api *api;
                if (!p->enabled) {
                        sim_append(&s, "[跳过] M %s（enabled=false）\n", p->name);
                        continue;
                }
                api = sim_init_plugin(p, &host, &s, "M");
                if (api == NULL) {
                        continue;
                }
                m_api[m_count++] = api;
                if (scenario == 0 && api->on_key) {
                        int k;
                        for (k = 0; k < 5; k++) {
                                sim_key(&s, api, "a");
                        }
                }
                if (api->on_analyze) {
                        api->on_analyze(s.now);
                }
        }
        if (s.prob_count == 0) {
                sim_append(&s, "[分析] 没有 M 插件报告概率\n");
        }
        for (i = 0; i < s.prob_count; i++) {
                sim_append(&s, "[概率] %s(%s) = %d\n", s.probs[i].mode,
                           moncfg_mode_label(s.probs[i].mode),
                           s.probs[i].prob);
                if (s.probs[i].prob > best_prob) {
                        best_prob = s.probs[i].prob;
                        best = i;
                }
        }
        if (best >= 0 && best_prob >= cfg->min_probability) {
                best_mode = s.probs[best].mode;
                sim_append(&s, "[决策] 最高模式 %s = %d（阈值 %d）\n",
                           best_mode, best_prob, cfg->min_probability);
        } else {
                sim_append(&s, "[决策] 无模式达到阈值 %d，不启用 R\n",
                           cfg->min_probability);
        }

        /* 2) 按绑定启用 R。always 绑定也会被启用。 */
        if (best_mode != NULL) {
                for (i = 0; i < cfg->binding_count; i++) {
                        if (strcmp(cfg->bindings[i].mode, best_mode) != 0) {
                                continue;
                        }
                        if (enabled_count < MONCFG_MAX_EXECUTORS) {
                                strncpy(enabled_names[enabled_count++],
                                        cfg->bindings[i].exec,
                                        MONCFG_NAME_MAX - 1);
                        }
                }
        }
        for (i = 0; i < cfg->binding_count; i++) {
                if (strcmp(cfg->bindings[i].mode, "always") != 0) {
                        continue;
                }
                if (enabled_count < MONCFG_MAX_EXECUTORS) {
                        strncpy(enabled_names[enabled_count++],
                                cfg->bindings[i].exec, MONCFG_NAME_MAX - 1);
                }
        }

        if (enabled_count == 0) {
                sim_append(&s, "[绑定] 没有需要启用的 R 插件\n");
        }
        for (i = 0; i < enabled_count; i++) {
                int k;
                int dup = 0;
                moncfg_plugin *p;
                for (k = 0; k < i; k++) {
                        if (strcmp(enabled_names[k], enabled_names[i]) == 0) {
                                dup = 1;
                                break;
                        }
                }
                if (dup) {
                        continue;
                }
                p = moncfg_find_executor(cfg, enabled_names[i]);
                if (p == NULL) {
                        sim_append(&s, "[警告] bindings 引用了不存在的 R：%s\n",
                                   enabled_names[i]);
                        continue;
                }
                sim_append(&s, "[绑定] %s -> %s\n",
                           best_mode ? best_mode : "always", p->name);
                sim_run_executor(p, &host, &s);
        }

        /* 3) 关闭 M。 */
        for (i = 0; i < m_count; i++) {
                if (m_api[i]) {
                        if (m_api[i]->disable) {
                                m_api[i]->disable();
                        }
                        if (m_api[i]->shutdown) {
                                m_api[i]->shutdown();
                        }
                }
        }
        sim_append(&s, "[完成] 共捕获 %d 条串口指令\n", s.line_count);
        return 1;
}

int moncfg_simulate_plugin(moncfg *cfg, char kind, const char *name, char *out,
                           size_t out_cap)
{
        plugin_host_api host;
        sim_ctx s;
        moncfg_plugin *p;
        int i;

        if (out == NULL || out_cap == 0) {
                return 0;
        }
        out[0] = '\0';
        p = kind == 'M' ? moncfg_find_monitor(cfg, name)
                        : moncfg_find_executor(cfg, name);
        if (p == NULL) {
                snprintf(out, out_cap, "未找到插件：%c %s", kind, name);
                return 0;
        }
        memset(&s, 0, sizeof(s));
        s.out = out;
        s.cap = out_cap;
        s.now = 1000;
        s.connected = 1;
        sim_make_host(&host, &s);
        memset(&s.fg, 0, sizeof(s.fg));
        sim_append(&s, "[仿真] 单插件 %c %s（%s）\n", kind, p->name,
                   p->display_name);

        if (kind == 'M') {
                const plugin_api *api;
                int typing = plugin_outputs_mode(p, "typing");
                int watching = plugin_outputs_mode(p, "watching");

                if (typing) {
                        strncpy(s.fg.exe, "chrome.exe", sizeof(s.fg.exe) - 1);
                        strncpy(s.fg.title, "Simulated Browser",
                                sizeof(s.fg.title) - 1);
                        s.fullscreen = 0;
                } else if (watching) {
                        strncpy(s.fg.exe, "vlc.exe", sizeof(s.fg.exe) - 1);
                        strncpy(s.fg.title, "Simulated Player",
                                sizeof(s.fg.title) - 1);
                        s.fullscreen = 1;
                } else {
                        strncpy(s.fg.exe, "chrome.exe", sizeof(s.fg.exe) - 1);
                        strncpy(s.fg.title, "Simulated Browser",
                                sizeof(s.fg.title) - 1);
                }
                api = sim_init_plugin(p, &host, &s, "M");
                if (api == NULL) {
                        return 0;
                }
                if (typing && api->on_key) {
                        int k;
                        sim_append(&s, "[模拟] 注入 5 次打字\n");
                        for (k = 0; k < 5; k++) {
                                sim_key(&s, api, "a");
                        }
                }
                if (api->on_analyze) {
                        api->on_analyze(s.now);
                }
                if (s.prob_count == 0) {
                        sim_append(&s, "[分析] 该插件没有报告概率\n");
                }
                for (i = 0; i < s.prob_count; i++) {
                        sim_append(&s, "[概率] %s(%s) = %d\n",
                                   s.probs[i].mode,
                                   moncfg_mode_label(s.probs[i].mode),
                                   s.probs[i].prob);
                }
                for (i = 0; i < s.prob_count; i++) {
                        int b;
                        int any = 0;
                        if (s.probs[i].prob < cfg->min_probability) {
                                continue;
                        }
                        for (b = 0; b < cfg->binding_count; b++) {
                                if (strcmp(cfg->bindings[b].mode,
                                           s.probs[i].mode) != 0) {
                                        continue;
                                }
                                if (!any) {
                                        sim_append(&s, "[绑定] %s -> ",
                                                   s.probs[i].mode);
                                        any = 1;
                                } else {
                                        sim_append(&s, ", ");
                                }
                                sim_append(&s, "%s", cfg->bindings[b].exec);
                        }
                        if (any) {
                                sim_append(&s, "\n");
                        }
                }
                sim_shutdown_plugin(api, "M", p, &s);
        } else {
                sim_run_executor(p, &host, &s);
        }
        sim_append(&s, "[完成] 共捕获 %d 条串口指令\n", s.line_count);
        return 1;
}

/* ==================== 实时运行（节点“>”按钮，不是仿真） ==================== */

#define RT_LOG_MAX 8192
#define RT_MAX_PROBS 16

typedef struct rt_prob {
        char mode[MONCFG_MODE_MAX];
        int prob;
} rt_prob;

static moncfg *s_rt_cfg;
static moncfg_plugin *s_rt_plugin;
static const plugin_api *s_rt_api;
static char s_rt_kind;
static plugin_host_api s_rt_host;
static uint64_t s_rt_start;
static uint64_t s_rt_next_analyze;
static rt_prob s_rt_probs[RT_MAX_PROBS];
static int s_rt_prob_count;
static int s_rt_triggered;
static moncfg_plugin *s_rt_r_plugin;
static const plugin_api *s_rt_r_api;
static int s_rt_r_enabled;
static uint64_t s_rt_r_next_tick;
static int s_rt_action_running;
static int s_rt_action_index;
static int s_rt_action_waiting; /* 0 none / 1 delay / 2 wait_serial */
static uint64_t s_rt_action_due;
static char s_rt_wait_match[128];
static int s_rt_wait_matched;
static char s_rt_log[RT_LOG_MAX];
static size_t s_rt_log_len;
static int s_rt_dummy_ctx;

static void rt_emit(const char *s)
{
        size_t n;

        if (s == NULL) {
                return;
        }
        n = strlen(s);
        if (n == 0) {
                return;
        }
        if (s_rt_log_len + n + 1 >= sizeof(s_rt_log)) {
                size_t keep = sizeof(s_rt_log) / 2;
                if (s_rt_log_len > keep) {
                        memmove(s_rt_log, s_rt_log + s_rt_log_len - keep,
                                keep);
                        s_rt_log_len = keep;
                } else {
                        s_rt_log_len = 0;
                }
        }
        if (s_rt_log_len + n >= sizeof(s_rt_log)) {
                n = sizeof(s_rt_log) - s_rt_log_len - 1;
        }
        memcpy(s_rt_log + s_rt_log_len, s, n);
        s_rt_log_len += n;
        s_rt_log[s_rt_log_len] = '\0';
}

static void rt_logf(const char *fmt, ...)
{
        char buf[512];
        va_list ap;

        va_start(ap, fmt);
        vsnprintf(buf, sizeof(buf), fmt, ap);
        va_end(ap);
        rt_emit(buf);
        rt_emit("\n");
}

static int rt_send_line(void *ctx, const char *line)
{
        (void)ctx;
        if (line == NULL) {
                return 0;
        }
        rt_logf("[串口] %s", line);
        if (esp_link_is_open()) {
                if (!esp_link_send_line(line)) {
                        rt_logf("[错误] 串口发送失败");
                }
        }
        return 1;
}

static int rt_is_connected(void *ctx)
{
        (void)ctx;
        /* 让插件认为已连接，disable 时也会生成清理指令；
         * 未连接时 send_line 只写日志。 */
        return 1;
}

static uint64_t rt_now_ms(void *ctx)
{
        (void)ctx;
        return GetTickCount64();
}

static void rt_host_log(void *ctx, int level, const char *message)
{
        (void)ctx;
        (void)level;
        rt_logf("[插件] %s", message ? message : "");
}

static int rt_report_probability(void *ctx, const char *mode, int prob)
{
        int i;

        (void)ctx;
        if (mode == NULL || mode[0] == '\0') {
                return 0;
        }
        if (prob < 0) prob = 0;
        if (prob > 100) prob = 100;
        for (i = 0; i < s_rt_prob_count; i++) {
                if (strcmp(s_rt_probs[i].mode, mode) == 0) {
                        s_rt_probs[i].prob = prob;
                        return 1;
                }
        }
        if (s_rt_prob_count < RT_MAX_PROBS) {
                strncpy(s_rt_probs[s_rt_prob_count].mode, mode,
                        sizeof(s_rt_probs[s_rt_prob_count].mode) - 1);
                s_rt_probs[s_rt_prob_count].prob = prob;
                s_rt_prob_count++;
        }
        return 1;
}

static int rt_set_mode(void *ctx, const char *mode)
{
        return rt_report_probability(ctx, mode, 100);
}

static int rt_get_foreground(void *ctx, plugin_foreground *out)
{
        HWND hwnd;
        DWORD pid = 0;
        HANDLE proc;
        wchar_t path[512];
        wchar_t title[256];
        DWORD size;
        wchar_t *base;
        char *p;

        (void)ctx;
        if (out == NULL) {
                return 0;
        }
        memset(out, 0, sizeof(*out));
        hwnd = GetForegroundWindow();
        if (hwnd == NULL) {
                return 0;
        }
        GetWindowThreadProcessId(hwnd, &pid);
        proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (proc != NULL) {
                size = 512;
                if (QueryFullProcessImageNameW(proc, 0, path, &size)) {
                        base = wcsrchr(path, L'\\');
                        base = base ? base + 1 : path;
                        WideCharToMultiByte(CP_UTF8, 0, base, -1, out->exe,
                                            sizeof(out->exe), NULL, NULL);
                        for (p = out->exe; *p; p++) {
                                if (*p >= 'A' && *p <= 'Z') {
                                        *p = (char)(*p - 'A' + 'a');
                                }
                        }
                }
                CloseHandle(proc);
        }
        title[0] = L'\0';
        GetWindowTextW(hwnd, title, 256);
        WideCharToMultiByte(CP_UTF8, 0, title, -1, out->title,
                            sizeof(out->title), NULL, NULL);
        return 1;
}

static int rt_is_fullscreen(void *ctx)
{
        HWND hwnd;
        RECT wr;
        MONITORINFO mi;

        (void)ctx;
        hwnd = GetForegroundWindow();
        if (hwnd == NULL) {
                return 0;
        }
        if (!GetWindowRect(hwnd, &wr)) {
                return 0;
        }
        memset(&mi, 0, sizeof(mi));
        mi.cbSize = sizeof(mi);
        if (!GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST),
                             &mi)) {
                return 0;
        }
        return abs(wr.left - mi.rcMonitor.left) <= 2 &&
               abs(wr.top - mi.rcMonitor.top) <= 2 &&
               abs(wr.right - mi.rcMonitor.right) <= 2 &&
               abs(wr.bottom - mi.rcMonitor.bottom) <= 2;
}

static uint32_t rt_get_idle_ms(void *ctx)
{
        LASTINPUTINFO li;

        (void)ctx;
        memset(&li, 0, sizeof(li));
        li.cbSize = sizeof(li);
        if (!GetLastInputInfo(&li)) {
                return 0;
        }
        return GetTickCount() - li.dwTime;
}

static void rt_make_host(void)
{
        memset(&s_rt_host, 0, sizeof(s_rt_host));
        s_rt_host.api_version = PLUGIN_API_VERSION;
        s_rt_host.ctx = &s_rt_dummy_ctx;
        s_rt_host.send_line = rt_send_line;
        s_rt_host.is_connected = rt_is_connected;
        s_rt_host.now_ms = rt_now_ms;
        s_rt_host.log = rt_host_log;
        s_rt_host.set_mode = rt_set_mode;
        s_rt_host.get_foreground = rt_get_foreground;
        s_rt_host.get_idle_ms = rt_get_idle_ms;
        s_rt_host.report_probability = rt_report_probability;
        s_rt_host.is_fullscreen = rt_is_fullscreen;
}

static void rt_enable_r(void)
{
        moncfg_plugin *p;
        const plugin_api *api;

        if (s_rt_r_enabled) {
                return;
        }
        if (s_rt_cfg == NULL || s_rt_plugin == NULL ||
            s_rt_plugin->link_exec[0] == '\0') {
                rt_logf("[警告] 没有箭头目标 R，跳过启用");
                return;
        }
        p = moncfg_find_executor(s_rt_cfg, s_rt_plugin->link_exec);
        if (p == NULL) {
                rt_logf("[错误] 找不到 R：%s", s_rt_plugin->link_exec);
                return;
        }
        api = plugin_api_of(p);
        if (api == NULL) {
                rt_logf("[错误] 无法读取 R %s 的接口", p->name);
                return;
        }
        if (api->init && api->init(&s_rt_host, p->config_json) != 0) {
                rt_logf("[错误] R %s init 失败", p->name);
                if (api->shutdown) api->shutdown();
                return;
        }
        if (api->enable && api->enable() != 0) {
                rt_logf("[错误] R %s enable 失败", p->name);
                if (api->disable) api->disable();
                if (api->shutdown) api->shutdown();
                return;
        }
        s_rt_r_plugin = p;
        s_rt_r_api = api;
        s_rt_r_enabled = 1;
        s_rt_r_next_tick = GetTickCount64();
        rt_logf("[启用] R %s（由箭头链接触发）", p->name);
}

static void rt_poll_serial(void)
{
        char line[256];

        if (!esp_link_is_open()) {
                return;
        }
        while (esp_link_read_line(line, sizeof(line), 1)) {
                rt_logf("[ESP] %s", line);
                if (s_rt_action_waiting == 2 && s_rt_wait_match[0] &&
                    strstr(line, s_rt_wait_match) != NULL) {
                        s_rt_wait_matched = 1;
                }
        }
}

static void rt_process_actions(uint64_t now)
{
        moncfg_plugin *m = s_rt_plugin;

        while (s_rt_action_running) {
                moncfg_action *a;
                if (s_rt_action_waiting == 1) {
                        if (now < s_rt_action_due) {
                                return;
                        }
                        s_rt_action_waiting = 0;
                        s_rt_action_index++;
                        continue;
                }
                if (s_rt_action_waiting == 2) {
                        if (s_rt_wait_matched) {
                                rt_logf("[行为] 收到匹配数据：%s",
                                        s_rt_wait_match);
                                s_rt_action_waiting = 0;
                                s_rt_action_index++;
                                continue;
                        }
                        if (now >= s_rt_action_due) {
                                rt_logf("[行为] 等待串口超时：%s",
                                        s_rt_wait_match);
                                s_rt_action_waiting = 0;
                                s_rt_action_index++;
                                continue;
                        }
                        return;
                }
                if (s_rt_action_index >= m->action_count) {
                        s_rt_action_running = 0;
                        rt_logf("[行为] 箭头指令执行完毕，启用 R");
                        rt_enable_r();
                        return;
                }
                a = &m->actions[s_rt_action_index];
                if (a->type == MONCFG_ACT_SERIAL) {
                        rt_send_line(NULL, a->text);
                        s_rt_action_index++;
                } else if (a->type == MONCFG_ACT_LOG) {
                        rt_logf("[行为] %s", a->text);
                        s_rt_action_index++;
                } else if (a->type == MONCFG_ACT_DELAY) {
                        s_rt_action_waiting = 1;
                        s_rt_action_due = now + (uint64_t)a->value;
                        rt_logf("[行为] 等待 %d ms", a->value);
                } else if (a->type == MONCFG_ACT_WAIT_SERIAL) {
                        s_rt_action_waiting = 2;
                        s_rt_action_due = now + (uint64_t)a->value;
                        s_rt_wait_matched = 0;
                        strncpy(s_rt_wait_match, a->text,
                                sizeof(s_rt_wait_match) - 1);
                        rt_logf("[行为] 等待串口返回 %s（超时 %d ms）",
                                a->text, a->value);
                } else {
                        s_rt_action_index++;
                }
        }
}

static void rt_analyze(uint64_t now)
{
        int i;

        s_rt_prob_count = 0;
        if (s_rt_api && s_rt_api->on_analyze) {
                s_rt_api->on_analyze(now);
        }
        if (s_rt_prob_count == 0) {
                rt_logf("[分析] 没有概率报告");
        }
        for (i = 0; i < s_rt_prob_count; i++) {
                rt_logf("[分析] %s(%s) = %d", s_rt_probs[i].mode,
                        moncfg_mode_label(s_rt_probs[i].mode),
                        s_rt_probs[i].prob);
        }
        if (s_rt_triggered || s_rt_plugin == NULL ||
            s_rt_plugin->link_mode[0] == '\0') {
                return;
        }
        for (i = 0; i < s_rt_prob_count; i++) {
                if (strcmp(s_rt_probs[i].mode, s_rt_plugin->link_mode) == 0 &&
                    s_rt_probs[i].prob >= s_rt_cfg->min_probability) {
                        rt_logf("[触发] %s=%d >= %d -> %s",
                                s_rt_probs[i].mode, s_rt_probs[i].prob,
                                s_rt_cfg->min_probability,
                                s_rt_plugin->link_exec);
                        s_rt_triggered = 1;
                        if (s_rt_plugin->action_count > 0) {
                                s_rt_action_index = 0;
                                s_rt_action_running = 1;
                                s_rt_action_waiting = 0;
                                rt_logf("[行为] 执行 %d 条箭头指令",
                                        s_rt_plugin->action_count);
                        } else {
                                rt_enable_r();
                        }
                        return;
                }
        }
}

int monrun_active(void)
{
        return s_rt_api != NULL;
}

const char *monrun_log(void)
{
        return s_rt_log;
}

void monrun_stop(void)
{
        if (s_rt_r_enabled && s_rt_r_api) {
                if (s_rt_r_api->disable) s_rt_r_api->disable();
                if (s_rt_r_api->shutdown) s_rt_r_api->shutdown();
        }
        if (s_rt_api && s_rt_api != s_rt_r_api) {
                if (s_rt_api->disable) s_rt_api->disable();
                if (s_rt_api->shutdown) s_rt_api->shutdown();
        }
        s_rt_cfg = NULL;
        s_rt_plugin = NULL;
        s_rt_api = NULL;
        s_rt_r_plugin = NULL;
        s_rt_r_api = NULL;
        s_rt_r_enabled = 0;
        s_rt_action_running = 0;
        s_rt_action_waiting = 0;
        s_rt_action_index = 0;
        s_rt_triggered = 0;
        s_rt_prob_count = 0;
        s_rt_wait_matched = 0;
        s_rt_wait_match[0] = '\0';
}

int monrun_start(moncfg *cfg, char kind, const char *name, char *msg,
                 size_t msg_cap)
{
        moncfg_plugin *p;
        const plugin_api *api;

        if (msg && msg_cap) msg[0] = '\0';
        monrun_stop();
        s_rt_log_len = 0;
        s_rt_log[0] = '\0';
        if (cfg == NULL || name == NULL) {
                if (msg) snprintf(msg, msg_cap, "参数错误");
                return 0;
        }
        p = kind == 'M' ? moncfg_find_monitor(cfg, name)
                        : moncfg_find_executor(cfg, name);
        if (p == NULL) {
                rt_logf("[错误] 找不到插件 %c %s", kind, name);
                if (msg) snprintf(msg, msg_cap, "找不到插件");
                return 0;
        }
        api = plugin_api_of(p);
        if (api == NULL || api->api_version != PLUGIN_API_VERSION) {
                rt_logf("[错误] %s 的插件接口不可用（需要 ABI v%u）", p->name,
                        (unsigned)PLUGIN_API_VERSION);
                if (msg) snprintf(msg, msg_cap, "插件接口不可用");
                return 0;
        }
        s_rt_cfg = cfg;
        s_rt_kind = kind;
        s_rt_plugin = p;
        s_rt_api = api;
        s_rt_start = GetTickCount64();
        s_rt_next_analyze = s_rt_start;
        s_rt_triggered = 0;
        s_rt_prob_count = 0;
        s_rt_action_running = 0;
        s_rt_action_waiting = 0;
        s_rt_action_index = 0;
        s_rt_r_enabled = 0;
        s_rt_r_api = NULL;
        s_rt_r_plugin = NULL;
        rt_make_host();
        if (api->init && api->init(&s_rt_host, p->config_json) != 0) {
                rt_logf("[错误] %s init 失败", p->name);
                if (api->shutdown) api->shutdown();
                s_rt_api = NULL;
                if (msg) snprintf(msg, msg_cap, "init 失败");
                return 0;
        }
        if (api->enable && api->enable() != 0) {
                rt_logf("[错误] %s enable 失败", p->name);
                if (api->disable) api->disable();
                if (api->shutdown) api->shutdown();
                s_rt_api = NULL;
                if (msg) snprintf(msg, msg_cap, "enable 失败");
                return 0;
        }
        if (kind == 'R') {
                s_rt_r_plugin = p;
                s_rt_r_api = api;
                s_rt_r_enabled = 1;
                s_rt_r_next_tick = GetTickCount64();
                rt_logf("[运行] 已直接启用 R %s；关闭运行日志即停止。", p->name);
                if (msg) snprintf(msg, msg_cap, "已启用 R %s", p->name);
        } else {
                rt_logf("[运行] 已直接启用 M %s；按分析周期执行箭头配置。",
                        p->name);
                rt_logf("[运行] 关闭运行日志即停止。");
                if (msg) snprintf(msg, msg_cap, "已启用 M %s", p->name);
        }
        return 1;
}

void monrun_on_key(uint32_t vk, const char *text, int text_len)
{
        plugin_key_event ev;

        if (s_rt_api == NULL) {
                return;
        }
        memset(&ev, 0, sizeof(ev));
        ev.vk = vk;
        ev.text = text;
        ev.text_len = text_len;
        if (s_rt_api->on_key) {
                s_rt_api->on_key(&ev);
        }
        if (s_rt_r_enabled && s_rt_r_api && s_rt_r_api != s_rt_api &&
            s_rt_r_api->on_key) {
                s_rt_r_api->on_key(&ev);
        }
        if (text_len > 0 && text != NULL) {
                if (text[0] == '\n') {
                        rt_logf("[按键] Enter");
                } else if (text[0] == '\b') {
                        rt_logf("[按键] Backspace");
                } else {
                        rt_logf("[按键] %c", text[0]);
                }
        }
}

void monrun_poll(void)
{
        uint64_t now;
        uint32_t step;

        if (s_rt_api == NULL) {
                return;
        }
        now = GetTickCount64();
        rt_poll_serial();
        if (s_rt_kind == 'M' && now >= s_rt_next_analyze) {
                int interval = s_rt_cfg ? s_rt_cfg->analysis_interval_ms : 5000;
                if (interval < 1000) interval = 1000;
                rt_analyze(now);
                s_rt_next_analyze = now + (uint64_t)interval;
        }
        if (s_rt_action_running) {
                rt_process_actions(now);
        }
        if (s_rt_r_enabled && s_rt_r_api && now >= s_rt_r_next_tick) {
                if (s_rt_r_api->on_tick) {
                        s_rt_r_api->on_tick(now);
                }
                step = s_rt_r_api->tick_interval_ms;
                if (step < 20) step = 20;
                s_rt_r_next_tick = now + step;
        }
}
