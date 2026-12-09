/*
 * app/moncfg.c -- PC_Monitor config.json 读取/保存、插件 manifest、仿真
 *
 * 不依赖第三方 JSON 库：config.json 结构固定，用轻量扫描器读取 known 字段。
 * 写回时输出规范 JSON，内联 config 对象原文保留。
 */
#include "moncfg.h"
#include "config_io.h"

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
        if ((n == cap - 1 && fgetc(f) != EOF) || ferror(f) ||
            memchr(out, '\0', n)) {
                fclose(f);
                out[0] = '\0';
                return 0;
        }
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
        if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, out, (int)cap)) {
                out[0] = L'\0';
        }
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
        wchar_t joined[1024];
        const wchar_t *path = wrel;
        DWORD len;
        size_t i;

        out[0] = L'\0';
        u8_to_w(rel, wrel, 512);
        if (!wrel[0]) return;
        for (i = 0; wrel[i] != L'\0'; i++) {
                if (wrel[i] == L'/') wrel[i] = L'\\';
        }
        if (wrel[0] != L'\\' && wrel[1] != L':') {
                wjoin(joined, 1024, cfg->dir, wrel);
                path = joined;
        }
        len = GetFullPathNameW(path, (DWORD)cap, out, NULL);
        if (len == 0 || len >= cap) out[0] = L'\0';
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

static void plugin_close(moncfg_plugin *p)
{
        if (p && p->dll_handle) {
                FreeLibrary((HMODULE)p->dll_handle);
                p->dll_handle = NULL;
        }
}

static const plugin_api *plugin_open(moncfg_plugin *p, char *error, size_t cap)
{
        HMODULE mod;
        plugin_get_api_fn get_api;
        const plugin_api *api;
        const char *role;

        if (!p->dll_path_w[0]) {
                snprintf(error, cap, "%s", p->dll[0] ? "DLL 路径无效或过长" : "未配置 DLL");
                return NULL;
        }
        mod = LoadLibraryExW(p->dll_path_w, NULL,
                            LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR |
                            LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
        if (!mod) {
                DWORD code = GetLastError();
                if (!file_exists_w(p->dll_path_w) &&
                    (code == ERROR_MOD_NOT_FOUND || code == ERROR_FILE_NOT_FOUND ||
                     code == ERROR_PATH_NOT_FOUND)) {
                        snprintf(error, cap, "找不到插件 DLL（Win32 %lu）", (unsigned long)code);
                } else if (code == ERROR_MOD_NOT_FOUND) {
                        snprintf(error, cap, "缺少 DLL 依赖（Win32 126）。检查插件目录中的 libgcc_s_seh-1.dll 等运行库。");
                } else if (code == ERROR_BAD_EXE_FORMAT) {
                        snprintf(error, cap, "DLL 或依赖的架构/格式不兼容（Win32 193）。请与助手架构一致。");
                } else {
                        snprintf(error, cap, "DLL 加载失败（Win32 %lu）", (unsigned long)code);
                }
                return NULL;
        }
        p->dll_handle = mod;
        get_api = (plugin_get_api_fn)GetProcAddress(mod, "plugin_get_api");
        api = get_api ? get_api() : NULL;
        if (!api) {
                snprintf(error, cap, "%s", get_api ? "plugin_get_api 返回空接口" :
                         "DLL 未导出 plugin_get_api");
        } else if (api->api_version != PLUGIN_API_VERSION) {
                snprintf(error, cap, "插件 ABI v%u，助手需要 v%u",
                         (unsigned)api->api_version, (unsigned)PLUGIN_API_VERSION);
        } else {
                role = api->manifest ? api->manifest->kind : NULL;
                if (!role || !role[0] ||
                    (role[0] == p->kind && (role[1] == '\0' || role[1] == ' '))) {
                        return api;
                }
                snprintf(error, cap, "插件 manifest 类型 %.24s 与配置类型 %c 不一致",
                         role, p->kind);
        }
        plugin_close(p);
        return NULL;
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
        const plugin_api *api = plugin_open(p, p->metadata_error,
                                            sizeof(p->metadata_error));

        if (!api) return;
        p->api_ready = 1;
        p->tick_interval_ms = api->on_tick ? api->tick_interval_ms : 0;
        p->can_reconfigure = api->reconfigure != NULL;
        if (api->version) {
                strncpy(p->version, api->version, sizeof(p->version) - 1);
        }
        if (api->manifest == NULL) {
                snprintf(p->metadata_error, sizeof(p->metadata_error),
                         "插件未提供 manifest，端口信息不可用");
                plugin_close(p);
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
                for (i = 0; m->inputs && i < m->input_count && i < MONCFG_MAX_PORTS;
                     i++) {
                        if (m->inputs[i].id) {
                                copy_port(&p->inputs[p->input_count++],
                                          &m->inputs[i]);
                        }
                }
                for (i = 0; m->outputs && i < m->output_count && i < MONCFG_MAX_PORTS;
                     i++) {
                        if (m->outputs[i].id) {
                                copy_port(&p->outputs[p->output_count++],
                                          &m->outputs[i]);
                        }
                }
        }
        if (p->display_name[0] == '\0') {
                strncpy(p->display_name, p->name,
                        sizeof(p->display_name) - 1);
        }
        plugin_close(p);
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
        p->config_error[0] = '\0';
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
                if (!dir[0] || !file_exists_w(path)) {
                        wjoin(path, 512, cfg->dir, name_cfg);
                }
        }
        if (file_exists_w(path)) {
                if (!read_text_w(path, p->config_json, sizeof(p->config_json)) ||
                    !*skip_ws(p->config_json)) {
                        snprintf(p->config_error, sizeof(p->config_error),
                                 "独立配置读取失败、为空或超过 %u 字节",
                                 (unsigned)sizeof(p->config_json) - 1);
                }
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

static void plugin_deactivate(moncfg_plugin *p, const plugin_api *api)
{
        if (api->disable) api->disable();
        if (api->shutdown) api->shutdown();
        plugin_close(p);
}

static const plugin_api *plugin_activate(moncfg *cfg, moncfg_plugin *p,
                                        const plugin_host_api *host,
                                        char *error, size_t cap)
{
        const plugin_api *api;
        int rc;

        load_effective_config(cfg, p);
        if (p->config_error[0]) {
                snprintf(error, cap, "%s", p->config_error);
                return NULL;
        }
        api = plugin_open(p, error, cap);
        if (!api) return NULL;
        rc = api->init ? api->init(host, p->config_json) : 0;
        if (rc != 0) {
                snprintf(error, cap, "init 返回 %d", rc);
                if (api->shutdown) api->shutdown();
                plugin_close(p);
                return NULL;
        }
        rc = api->enable ? api->enable() : 0;
        if (rc != 0) {
                snprintf(error, cap, "enable 返回 %d", rc);
                plugin_deactivate(p, api);
                return NULL;
        }
        return api;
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
                plugin_close(&cfg->monitors[i]);
        }
        for (i = 0; i < cfg->executor_count; i++) {
                plugin_close(&cfg->executors[i]);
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
        wchar_t temp[MAX_PATH];
        int i;
        char modes[MONCFG_MAX_BINDINGS][MONCFG_MODE_MAX];
        int mode_count = 0;
        int has_behavior = 0;

        moncfg_rebuild_bindings(cfg);
        ensure_binding_ports(cfg);
        f = config_open_temp(cfg->config_path, temp);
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
        return config_replace(f, temp, cfg->config_path);
}

/* ==================== 仿真 ==================== */

#define SIM_MAX_PROBS 32

typedef struct sim_prob {
        char mode[MONCFG_MODE_MAX];
        int prob;
} sim_prob;

typedef struct sim_ctx {
        uint64_t now;
        uint32_t idle_ms;
        int fullscreen;
        char kind;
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
        static const char truncated[] = "[警告] 仿真日志已达到容量上限\n";
        size_t space = s->cap - s->used;
        va_list ap;
        int n;

        if (space <= sizeof(truncated)) return;
        space -= sizeof(truncated) - 1;
        va_start(ap, fmt);
        n = vsnprintf(s->out + s->used, space, fmt, ap);
        va_end(ap);
        if (n < 0 || (size_t)n >= space) {
                memcpy(s->out + s->used, truncated, sizeof(truncated));
                s->used = s->cap - 1;
        } else {
                s->used += (size_t)n;
        }
}

static int sim_send_line(void *ctx, const char *line)
{
        sim_ctx *s = (sim_ctx *)ctx;

        if (!line || !*line) return 0;
        s->line_count++;
        sim_append(s, "[串口] %s\n", line);
        return 1;
}

static const char *plugin_log_tag(int level)
{
        return level == 2 ? "[错误]" : level == 1 ? "[警告]" : "[插件]";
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
        sim_append(s, "%s %s\n", plugin_log_tag(level), message ? message : "");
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
        sim_ctx *s = (sim_ctx *)ctx;
        return s->idle_ms;
}

static int sim_report_probability(void *ctx, const char *mode, int prob)
{
        sim_ctx *s = (sim_ctx *)ctx;
        int i;

        if (s->kind != 'M' || !mode || !*mode) {
                return 0;
        }
        if (prob < 0) prob = 0;
        if (prob > 100) prob = 100;
        for (i = 0; i < s->prob_count; i++) {
                if (_stricmp(s->probs[i].mode, mode) == 0) {
                        if (prob > s->probs[i].prob) s->probs[i].prob = prob;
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

static int sim_set_mode(void *ctx, const char *mode)
{
        return sim_report_probability(ctx, mode, 100);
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

const char *moncfg_scene_name(moncfg_scene scene)
{
        static const char *names[] = {"打字", "全屏观影", "浏览网页", "空闲 30 秒"};
        return scene >= 0 && scene < MONCFG_SCENE_COUNT ? names[scene] : "未知";
}

static void sim_set_scene(sim_ctx *s, moncfg_scene scene)
{
        const int watching = scene == MONCFG_SCENE_WATCHING;
        const int idle = scene == MONCFG_SCENE_IDLE;
        const char *exe = watching ? "vlc.exe" : idle ? "explorer.exe" : "chrome.exe";
        const char *title = watching ? "Simulated Player" : idle ? "Desktop" : "Simulated Browser";

        s->now = 60000;
        s->fullscreen = watching;
        s->idle_ms = idle ? 30000 : 0;
        snprintf(s->fg.exe, sizeof(s->fg.exe), "%s", exe);
        snprintf(s->fg.title, sizeof(s->fg.title), "%s", title);
}

static void sim_drive_callbacks(sim_ctx *s, const plugin_api *api,
                                 moncfg_scene scene)
{
        static const char *keys[] = {"h", "e", "l", "l", "o"};
        uint32_t step = api->on_tick ? api->tick_interval_ms : 0;
        uint32_t last_key = 0;
        int key_count = scene == MONCFG_SCENE_TYPING && api->on_key ? 5 : 0;
        int key_index = 0;
        unsigned ticks = 0;
        uint64_t elapsed = 0;
        uint64_t next_tick = step ? step : UINT64_MAX;
        const uint64_t start = s->now;
        const uint32_t initial_idle = s->idle_ms;
        const uint64_t duration = 2500;

        while (elapsed <= duration) {
                uint64_t next_key = key_index < key_count ?
                        (uint64_t)key_index * 80 : UINT64_MAX;
                elapsed = next_tick < next_key ? next_tick : next_key;
                if (elapsed > duration) break;
                s->now = start + elapsed;
                s->idle_ms = initial_idle + (uint32_t)elapsed - last_key;
                if (elapsed == next_key) {
                        plugin_key_event ev = {0};
                        ev.text = keys[key_index++];
                        ev.text_len = 1;
                        ev.vk = (uint32_t)toupper((unsigned char)ev.text[0]);
                        last_key = (uint32_t)elapsed;
                        s->idle_ms = 0;
                        api->on_key(&ev);
                }
                if (elapsed == next_tick) {
                        next_tick += step;
                        api->on_tick(s->now);
                        ticks++;
                }
        }
        s->now = start + duration;
        s->idle_ms = initial_idle + (uint32_t)duration - last_key;
        sim_append(s, "[模拟] %d 次按键 · %u 次 tick（周期 %u ms）\n",
                   key_count, ticks, (unsigned)step);
        if (s->kind == 'M' && api->on_analyze) api->on_analyze(s->now);
}

static int sim_run_plugin(moncfg *cfg, moncfg_plugin *p, sim_ctx *s,
                           moncfg_scene scene)
{
        plugin_host_api host;
        const plugin_api *api;
        char error[MONCFG_DESC_MAX];

        sim_set_scene(s, scene);
        s->kind = p->kind;
        s->prob_count = 0;
        sim_make_host(&host, s);
        sim_append(s, "[加载] %c %s\n", p->kind, p->name);
        api = plugin_activate(cfg, p, &host, error, sizeof(error));
        if (!api) {
                sim_append(s, "[错误] %s：%s\n", p->name, error);
                return 0;
        }
        sim_append(s, "[插件] ABI v%u · 配置 %s\n", (unsigned)api->api_version,
                   p->config_path[0] ? p->config_path : "config.json 内联");
        sim_drive_callbacks(s, api, scene);
        if (p->kind == 'M') {
                if (!s->prob_count) sim_append(s, "[分析] 没有概率报告\n");
                for (int i = 0; i < s->prob_count; i++) {
                        sim_prob *prob = &s->probs[i];
                        sim_append(s, "[分析] %s = %d%%（门槛 %d%%，%s）\n",
                                   prob->mode, prob->prob, cfg->min_probability,
                                   prob->prob >= cfg->min_probability ? "达到" : "未达到");
                }
        }
        plugin_deactivate(p, api);
        sim_append(s, "[卸载] %c %s\n", p->kind, p->name);
        return 1;
}

int moncfg_simulate(moncfg *cfg, char kind, const char *name,
                    moncfg_scene scene, char *out, size_t out_cap)
{
        sim_ctx s = {0};
        sim_prob best = {0};
        int ok = 1;

        if (!out || !out_cap) return 0;
        out[0] = '\0';
        s.out = out;
        s.cap = out_cap;
        if (!cfg || scene < 0 || scene >= MONCFG_SCENE_COUNT) {
                sim_append(&s, "[错误] 场景或配置无效\n");
                return 0;
        }
        sim_append(&s, "[仿真] %s · 2500 ms 虚拟时间，串口输出仅记录\n",
                   moncfg_scene_name(scene));

        if (monrun_active()) {
                sim_append(&s, "[错误] 请先停止实时插件运行\n");
                return 0;
        }
        if (kind) {
                moncfg_plugin *p = name && kind == 'M' ? moncfg_find_monitor(cfg, name)
                                   : name && kind == 'R' ? moncfg_find_executor(cfg, name)
                                   : NULL;
                if (!p) {
                        sim_append(&s, "[错误] 未找到插件 %c %s\n", kind, name ? name : "");
                        return 0;
                }
                ok = sim_run_plugin(cfg, p, &s, scene);
                for (int i = 0; i < s.prob_count; i++) {
                        if (s.probs[i].prob > best.prob) best = s.probs[i];
                }
        } else {
                for (int i = 0; i < cfg->monitor_count; i++) {
                        moncfg_plugin *p = &cfg->monitors[i];
                        if (!p->enabled) continue;
                        if (!sim_run_plugin(cfg, p, &s, scene)) {
                                ok = 0;
                                continue;
                        }
                        for (int j = 0; j < s.prob_count; j++) {
                                if (s.probs[j].prob > best.prob) best = s.probs[j];
                        }
                }
        }
        if (kind == 0 || (kind == 'M' && ok)) {
                const int matched = best.mode[0] && best.prob >= cfg->min_probability;

                if (matched) {
                        sim_append(&s, "[决策] 最高命中 %s (%d%%)\n", best.mode, best.prob);
                } else {
                        sim_append(&s, "[决策] 没有模式达到门槛\n");
                }
                if (kind == 0 || matched) {
                        for (int i = 0; i < cfg->executor_count; i++) {
                                moncfg_plugin *p = &cfg->executors[i];
                                int bound = matched && moncfg_has_binding(cfg, best.mode, p->name);
                                if (!bound && (kind != 0 ||
                                    !moncfg_has_binding(cfg, "always", p->name))) continue;
                                sim_append(&s, "[绑定] %s → %s%s\n",
                                           bound ? best.mode : "always", p->name,
                                           p->enabled ? "" : "（停用）");
                                if (kind == 0 && p->enabled &&
                                    !sim_run_plugin(cfg, p, &s, scene)) ok = 0;
                        }
                }
        }
        sim_append(&s, "[%s] 共捕获 %d 条串口输出\n", ok ? "完成" : "错误",
                   s.line_count);
        return ok;
}

/* ==================== 实时运行（节点“>”按钮，不是仿真） ==================== */

#define RT_LOG_MAX (32 * 1024)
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
static uint64_t s_rt_m_next_tick;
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

static void rt_logf(const char *fmt, ...)
{
        char message[1408], line[1450];
        SYSTEMTIME time;
        va_list args;

        va_start(args, fmt);
        int length = vsnprintf(message, sizeof(message), fmt, args);
        va_end(args);
        if (length < 0) return;

        /* Keep complete UTF-8 characters when the formatted message is too long. */
        if ((size_t)length >= sizeof(message)) {
                size_t end = sizeof(message) - 5;
                while (end && ((unsigned char)message[end] & 0xc0) == 0x80) end--;
                memcpy(message + end, "...", 4);
        }

        /* Terminal escape sequences and embedded line breaks must not leak into
         * the log view. Each call contributes exactly one record. */
        char *out = message;
        for (const unsigned char *in = (const unsigned char *)message; *in; in++) {
                if (*in == 0x1b && in[1] == '[') {
                        in += 2;
                        while (*in && !(*in >= 0x40 && *in <= 0x7e)) in++;
                        if (!*in) break;
                } else if (*in == '\t' || *in == '\n' || *in == '\r') {
                        *out++ = ' ';
                } else if (*in >= 0x20 && *in != 0x7f) {
                        *out++ = (char)*in;
                }
        }
        *out = '\0';
        GetLocalTime(&time);
        int count = snprintf(line, sizeof(line), "%02u:%02u:%02u.%03u %s\n",
                             time.wHour, time.wMinute, time.wSecond,
                             time.wMilliseconds, message);
        if (count <= 0 || count >= (int)sizeof(line)) return;

        size_t bytes = (size_t)count;
        if (s_rt_log_len + bytes >= sizeof(s_rt_log)) {
                char *next = strchr(s_rt_log + sizeof(s_rt_log) / 4, '\n');
                size_t drop = next ? (size_t)(next + 1 - s_rt_log) : s_rt_log_len;
                s_rt_log_len -= drop;
                memmove(s_rt_log, s_rt_log + drop, s_rt_log_len);
        }
        memcpy(s_rt_log + s_rt_log_len, line, bytes + 1);
        s_rt_log_len += bytes;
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
        rt_logf("%s %s", plugin_log_tag(level), message ? message : "");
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
        char error[MONCFG_DESC_MAX];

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
        if (CompareStringOrdinal(p->dll_path_w, -1, s_rt_plugin->dll_path_w, -1, TRUE) ==
            CSTR_EQUAL && p->dll_path_w[0]) {
                rt_logf("[错误] M 与 R 使用同一个 DLL，无法同时启用");
                return;
        }
        api = plugin_activate(s_rt_cfg, p, &s_rt_host, error, sizeof(error));
        if (!api) {
                rt_logf("[错误] R %s：%s", p->name, error);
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
        char line[1024];

        if (!esp_link_is_open()) {
                return;
        }
        for (int i = 0; i < 32 && esp_link_read_line(line, sizeof(line), 0); i++) {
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
                plugin_deactivate(s_rt_r_plugin, s_rt_r_api);
        }
        if (s_rt_api && s_rt_plugin != s_rt_r_plugin) {
                plugin_deactivate(s_rt_plugin, s_rt_api);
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
        char error[MONCFG_DESC_MAX];

        if (msg && msg_cap) msg[0] = '\0';
        monrun_stop();
        s_rt_log_len = 0;
        s_rt_log[0] = '\0';
        if (cfg == NULL || name == NULL || (kind != 'M' && kind != 'R')) {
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
        s_rt_kind = kind;
        rt_make_host();
        api = plugin_activate(cfg, p, &s_rt_host, error, sizeof(error));
        if (!api) {
                rt_logf("[错误] %s：%s", p->name, error);
                if (msg) snprintf(msg, msg_cap, "%s", error);
                return 0;
        }
        s_rt_cfg = cfg;
        s_rt_plugin = p;
        s_rt_api = api;
        s_rt_start = GetTickCount64();
        s_rt_next_analyze = s_rt_start;
        s_rt_m_next_tick = s_rt_start;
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

}

static void rt_tick(const plugin_api *api, uint64_t now, uint64_t *next)
{
        if (api->on_tick && api->tick_interval_ms && now >= *next) {
                api->on_tick(now);
                *next = now + api->tick_interval_ms;
        }
}

void monrun_poll(void)
{
        uint64_t now;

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
        if (s_rt_kind == 'M') rt_tick(s_rt_api, now, &s_rt_m_next_tick);
        if (s_rt_r_enabled && s_rt_r_api) rt_tick(s_rt_r_api, now, &s_rt_r_next_tick);
}
