/*
 * plugin_host.cpp — PP_Monitor 的插件宿主（M/R 双类 + 并行分析 + 冷却切换）
 *
 * 配置：PP_Monitor.exe 同目录 config.json
 *   analysis_interval_ms : M 分析周期（默认 5000）
 *   min_probability      : 低于该概率不切换（默认 50）
 *   monitors[]           : M 插件；entry.cooldown_ms 为赢家冷却（默认 10000）
 *   executors[]          : R 插件；加载后停用，由 bindings 触发
 *   bindings{}           : 模式 -> [R name...]；always 常开
 *
 * 每个分析周期：
 *   1) 所有 M 插件在独立线程中并行执行 on_analyze()，各自 report_probability()
 *   2) 宿主取概率最高者（>= min_probability）作为 active mode
 *   3) 若模式变化：停掉旧 R、启用新绑定的 R；然后进入该 M 的 cooldown_ms 冷却
 *   4) 冷却期间不分析、不切换，已启用的 R 继续 tick/on_key
 *   5) 冷却后重新分析；若没有任何行为 >= min_probability，停掉当前 R
 *
 * 动态插件配置：<name>_config.json 优先于 config.json 的内联 config；
 * 文件变化时调用插件的 reconfigure()。
 */
#include "plugin_host.h"

#include "plugin_api.h"
#include "serial.h"

#include <windows.h>

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <string>

namespace {

constexpr int kMaxPlugins = 16;
constexpr int kMaxModes = 16;
constexpr int kMaxBindExecs = 8;
constexpr int kMaxProbs = 8;
constexpr int kNameMax = 64;
constexpr int kDllMax = 260;
constexpr int kCfgMax = 768;
constexpr int kModeLen = 32;
constexpr int kCaptureMax = 64;
constexpr int kCaptureLen = 192;
constexpr int kMaxLinks = 32;
constexpr int kMaxActions = 16;
constexpr int kActionText = 256;

enum PluginCategory {
    CAT_M = 0,
    CAT_R = 1,
};

struct ProbEntry {
    char mode[kModeLen];
    int prob;
};

struct PluginEntry {
    char name[kNameMax];
    char dll[kDllMax];
    char config[kCfgMax];
    bool enabled;
    bool persist;
    int category;
    int cooldown_ms;
};

struct ModeBinding {
    char mode[kModeLen];
    char execs[kMaxBindExecs][kNameMax];
    int count;
};

struct LinkEntry {
    char monitor[kNameMax];
    char mode[kModeLen];
    char exec[kNameMax];
};

enum BehaviorActionType {
    ACT_SERIAL = 0,
    ACT_DELAY = 1,
    ACT_WAIT_SERIAL = 2,
    ACT_LOG = 3,
};

struct BehaviorAction {
    int type;
    int value;
    char text[kActionText];
};

struct MonitorBehavior {
    char monitor[kNameMax];
    BehaviorAction actions[kMaxActions];
    int count;
};

struct LoadedPlugin {
    HMODULE dll;
    const plugin_api *api;
    plugin_host_api host_api;
    int category;
    bool enabled;
    uint32_t tick_ms;
    uint64_t last_tick;
    char name[kNameMax];
    char api_name[kNameMax];
    char path[kDllMax];
    wchar_t wpath[MAX_PATH];
    bool persist;
    int cooldown_ms;

    CRITICAL_SECTION call_lock;     /* on_key/on_tick/on_analyze/reconfigure 串行 */
    bool call_lock_ready;

    ProbEntry analysis[kMaxProbs];
    int analysis_count;

    wchar_t cfg_path[MAX_PATH];
    char inline_cfg[kCfgMax];
    bool has_cfg_file;
    uint64_t cfg_stamp;
    uint64_t cfg_size;
    bool cfg_warned;
};

LoadedPlugin s_loaded[kMaxPlugins];
int s_loaded_count = 0;

ModeBinding s_bindings[kMaxModes];
int s_binding_count = 0;

LinkEntry s_links[kMaxLinks];
int s_link_count = 0;
bool s_use_links = false;

struct BehaviorTable {
    MonitorBehavior entries[kMaxPlugins];
    int count;
};
BehaviorTable s_enter{}, s_exit{};

int s_analysis_interval_ms = 5000;
int s_min_probability = 50;

char s_active_mode[kModeLen] = "";
int s_active_monitor = -1;
uint64_t s_cooldown_until = 0;
uint64_t s_next_analysis = 0;

bool s_behavior_active = false;
const MonitorBehavior *s_sequence = nullptr;
const MonitorBehavior *s_pending_enter = nullptr;
int s_behavior_action = 0;
int s_behavior_wait = 0; /* 0 none / 1 delay / 2 wait_serial */
uint64_t s_behavior_due = 0;
char s_behavior_match[128] = "";
char s_behavior_target_mode[kModeLen] = "";
int s_behavior_target_monitor = -1;

wchar_t s_config_w[MAX_PATH];
uint64_t s_config_stamp = 0;
uint64_t s_config_size = 0;

CRITICAL_SECTION s_plugin_lock;
bool s_plugin_lock_ready = false;

HANDLE s_service = nullptr;
HANDLE s_service_wake = nullptr;
volatile bool s_service_running = false;

bool s_test_mode = false;
uint64_t s_test_now = 1000;
bool s_test_fullscreen = false;
bool s_demo_fullscreen = false;
char s_capture[kCaptureMax][kCaptureLen];
int s_capture_count = 0;

/* ==================== 小工具 ==================== */

const char *skip_ws(const char *p)
{
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') {
        p++;
    }
    return p;
}

const char *skip_json_string(const char *p)
{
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

const char *skip_json_value(const char *p)
{
    p = skip_ws(p);
    if (*p == '"') {
        return skip_json_string(p);
    }
    if (*p == '{' || *p == '[') {
        const char open = *p;
        const char close = (open == '{') ? '}' : ']';
        int depth = 0;
        bool in_string = false;
        for (; *p != '\0'; p++) {
            if (in_string) {
                if (*p == '\\' && p[1] != '\0') {
                    p++;
                } else if (*p == '"') {
                    in_string = false;
                }
            } else if (*p == '"') {
                in_string = true;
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

bool parse_json_string(const char **pp, char *out, size_t cap)
{
    const char *p = skip_ws(*pp);
    if (*p != '"') {
        return false;
    }
    p++;
    size_t n = 0;
    while (*p != '\0' && *p != '"') {
        char c = *p++;
        if (c == '\\') {
            char e = *p++;
            switch (e) {
            case 'n': c = '\n'; break;
            case 't': c = '\t'; break;
            case 'r': c = '\r'; break;
            case 'b': c = '\b'; break;
            case 'f': c = '\f'; break;
            case 'u':
                for (int i = 0; i < 4 && *p != '\0'; i++) {
                    p++;
                }
                c = '?';
                break;
            default: c = e; break;
            }
        }
        if (n + 1 < cap) {
            out[n++] = c;
        }
    }
    if (*p == '"') {
        p++;
    }
    out[n] = '\0';
    *pp = p;
    return true;
}

bool object_field(const char *obj, const char *key,
                  const char **vs, const char **ve)
{
    if (obj == nullptr || *obj != '{') {
        return false;
    }
    const char *p = skip_ws(obj + 1);
    while (*p != '\0' && *p != '}') {
        char kbuf[64];
        if (*p != '"' || !parse_json_string(&p, kbuf, sizeof(kbuf))) {
            return false;
        }
        p = skip_ws(p);
        if (*p != ':') {
            return false;
        }
        p = skip_ws(p + 1);
        const char *vstart = p;
        const char *vend = skip_json_value(p);
        if (strcmp(kbuf, key) == 0) {
            *vs = vstart;
            *ve = vend;
            return true;
        }
        p = skip_ws(vend);
        if (*p == ',') {
            p = skip_ws(p + 1);
        } else {
            break;
        }
    }
    return false;
}

int object_int(const char *obj, const char *key, int def)
{
    const char *vs = nullptr;
    const char *ve = nullptr;
    if (!object_field(obj, key, &vs, &ve)) {
        return def;
    }
    char buf[32];
    size_t n = static_cast<size_t>(ve - vs);
    if (n >= sizeof(buf)) {
        n = sizeof(buf) - 1;
    }
    memcpy(buf, vs, n);
    buf[n] = '\0';
    char *end = nullptr;
    long v = strtol(buf, &end, 10);
    return end == buf ? def : static_cast<int>(v);
}

/* 顶层布尔字段：接受 true/false，也接受 1/0。 */
bool object_bool(const char *obj, const char *key, bool def)
{
    const char *vs = nullptr;
    const char *ve = nullptr;
    if (!object_field(obj, key, &vs, &ve)) {
        return def;
    }
    const size_t n = static_cast<size_t>(ve - vs);
    if (n == 4 && _strnicmp(vs, "true", 4) == 0) {
        return true;
    }
    if (n == 5 && _strnicmp(vs, "false", 5) == 0) {
        return false;
    }
    return object_int(obj, key, def ? 1 : 0) != 0;
}

bool read_text_file(const wchar_t *path, std::string &out)
{
    HANDLE h = CreateFileW(path, GENERIC_READ,
                           FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        return false;
    }
    LARGE_INTEGER size;
    if (!GetFileSizeEx(h, &size) || size.QuadPart < 0 ||
        size.QuadPart > 256 * 1024) {
        CloseHandle(h);
        return false;
    }
    out.resize(static_cast<size_t>(size.QuadPart));
    DWORD got = 0;
    if (out.empty()) {
        CloseHandle(h);
        return true;
    }
    BOOL ok = ReadFile(h, &out[0], static_cast<DWORD>(out.size()), &got, nullptr);
    CloseHandle(h);
    if (!ok) {
        out.clear();
        return false;
    }
    out.resize(got);
    return true;
}

bool file_stamp(const wchar_t *path, uint64_t *stamp, uint64_t *size)
{
    WIN32_FILE_ATTRIBUTE_DATA data;
    if (!GetFileAttributesExW(path, GetFileExInfoStandard, &data)) {
        return false;
    }
    *stamp = (static_cast<uint64_t>(data.ftLastWriteTime.dwHighDateTime) << 32) |
             data.ftLastWriteTime.dwLowDateTime;
    *size = (static_cast<uint64_t>(data.nFileSizeHigh) << 32) |
            data.nFileSizeLow;
    return true;
}

bool get_exe_dir(wchar_t *out, DWORD cap)
{
    DWORD n = GetModuleFileNameW(nullptr, out, cap);
    if (n == 0 || n >= cap) {
        return false;
    }
    wchar_t *slash = wcsrchr(out, L'\\');
    if (slash == nullptr) {
        return false;
    }
    *slash = L'\0';
    return true;
}

bool utf8_to_wide(const char *s, wchar_t *out, int cap)
{
    if (s == nullptr) {
        return false;
    }
    return MultiByteToWideChar(CP_UTF8, 0, s, -1, out, cap) > 0;
}

void wide_to_utf8(const wchar_t *s, int len, char *out, int cap)
{
    if (cap <= 0) {
        return;
    }
    int n = WideCharToMultiByte(CP_UTF8, 0, s, len, out, cap - 1, nullptr, nullptr);
    if (n < 0) {
        n = 0;
    }
    out[n] = '\0';
}

bool is_absolute_path(const wchar_t *p)
{
    if (p[0] == L'\\' || p[0] == L'/') {
        return true;
    }
    return iswalpha(p[0]) && p[1] == L':';
}

bool resolve_config_path(const char *arg_utf8, wchar_t *out)
{
    wchar_t dir[MAX_PATH];
    if (!get_exe_dir(dir, MAX_PATH)) {
        return false;
    }
    if (arg_utf8 != nullptr && *arg_utf8 != '\0') {
        wchar_t in[MAX_PATH];
        if (!utf8_to_wide(arg_utf8, in, MAX_PATH)) {
            return false;
        }
        if (is_absolute_path(in)) {
            wcscpy(out, in);
        } else {
            swprintf(out, MAX_PATH, L"%ls\\%ls", dir, in);
        }
        wchar_t full[MAX_PATH];
        if (GetFullPathNameW(out, MAX_PATH, full, nullptr) > 0) {
            wcscpy(out, full);
        }
        return true;
    }
    swprintf(out, MAX_PATH, L"%ls\\config.json", dir);
    if (GetFileAttributesW(out) != INVALID_FILE_ATTRIBUTES) {
        return true;
    }
    swprintf(out, MAX_PATH, L"%ls\\config\\animations.json", dir);
    if (GetFileAttributesW(out) != INVALID_FILE_ATTRIBUTES) {
        return true;
    }
    wchar_t cwd[MAX_PATH];
    if (GetCurrentDirectoryW(MAX_PATH, cwd) > 0) {
        wchar_t alt[MAX_PATH];
        swprintf(alt, MAX_PATH, L"%ls\\config.json", cwd);
        if (GetFileAttributesW(alt) != INVALID_FILE_ATTRIBUTES) {
            wcscpy(out, alt);
            return true;
        }
    }
    return true;
}

bool resolve_dll_path(const char *dll_utf8, wchar_t *out)
{
    wchar_t in[MAX_PATH];
    wchar_t dir[MAX_PATH];
    if (!utf8_to_wide(dll_utf8, in, MAX_PATH) || !get_exe_dir(dir, MAX_PATH)) {
        return false;
    }
    if (is_absolute_path(in)) {
        wcscpy(out, in);
    } else {
        swprintf(out, MAX_PATH, L"%ls\\%ls", dir, in);
    }
    wchar_t full[MAX_PATH];
    if (GetFullPathNameW(out, MAX_PATH, full, nullptr) > 0) {
        wcscpy(out, full);
    }
    return true;
}

bool resolve_plugin_cfg_path(const wchar_t *dll_path, const char *name,
                             wchar_t *out)
{
    wchar_t wname[kNameMax];
    out[0] = L'\0';
    if (dll_path == nullptr || name == nullptr || *name == '\0' ||
        !utf8_to_wide(name, wname, kNameMax)) {
        return false;
    }

    /* 新结构：配置放在插件 DLL 同目录 <name>_config.json */
    wchar_t dir[MAX_PATH];
    wcsncpy(dir, dll_path, MAX_PATH - 1);
    dir[MAX_PATH - 1] = L'\0';
    wchar_t *slash = wcsrchr(dir, L'\\');
    if (slash != nullptr) {
        *slash = L'\0';
    }
    if (dir[0] != L'\0') {
        swprintf(out, MAX_PATH, L"%ls\\%ls_config.json", dir, wname);
        if (GetFileAttributesW(out) != INVALID_FILE_ATTRIBUTES) {
            return true;
        }
    }

    /* 兼容旧结构：PP_Monitor.exe 同目录 <name>_config.json */
    wchar_t exe[MAX_PATH];
    if (get_exe_dir(exe, MAX_PATH)) {
        wchar_t alt[MAX_PATH];
        swprintf(alt, MAX_PATH, L"%ls\\%ls_config.json", exe, wname);
        if (GetFileAttributesW(alt) != INVALID_FILE_ATTRIBUTES) {
            wcscpy(out, alt);
            return true;
        }
    }
    return out[0] != L'\0';         /* 保留 DLL 目录路径，等待文件创建 */
}

void log_msg(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    char buf[512];
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    printf("%s\n", buf);
    fflush(stdout);
}

bool ieq(const char *a, const char *b)
{
    if (a == nullptr || b == nullptr) {
        return false;
    }
    return _stricmp(a, b) == 0;
}

int clamp_int(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

/* ==================== 宿主服务 ==================== */

int host_send_line(void *ctx, const char *line)
{
    (void)ctx;
    if (line == nullptr) {
        return 0;
    }
    if (s_test_mode) {
        if (s_capture_count < kCaptureMax) {
            snprintf(s_capture[s_capture_count], kCaptureLen, "%s", line);
            s_capture_count++;
        }
        return 1;
    }
    return esp32_serial_send_line(line) ? 1 : 0;
}

int host_is_connected(void *ctx)
{
    (void)ctx;
    if (s_test_mode) {
        return 1;
    }
    return esp32_serial_is_connected() ? 1 : 0;
}

uint64_t host_now_ms(void *ctx)
{
    (void)ctx;
    if (s_test_mode) {
        return s_test_now;
    }
    return GetTickCount64();
}

void host_log(void *ctx, int level, const char *message)
{
    (void)ctx;
    const char *tag = level >= 2 ? "E" : (level == 1 ? "W" : "I");
    printf("[plugin %s] %s\n", tag, message != nullptr ? message : "");
    fflush(stdout);
}

bool valid_ctx(LoadedPlugin *lp)
{
    for (int i = 0; i < s_loaded_count; i++) {
        if (lp == &s_loaded[i]) {
            return true;
        }
    }
    return false;
}

int host_report_probability(void *ctx, const char *mode, int probability)
{
    LoadedPlugin *lp = static_cast<LoadedPlugin *>(ctx);
    if (lp == nullptr || !valid_ctx(lp) || lp->category != CAT_M ||
        mode == nullptr || *mode == '\0') {
        return 0;
    }
    probability = clamp_int(probability, 0, 100);
    if (probability <= 0) {
        return 1;
    }
    char m[kModeLen];
    snprintf(m, sizeof(m), "%s", mode);

    for (int i = 0; i < lp->analysis_count; i++) {
        if (ieq(lp->analysis[i].mode, m)) {
            if (probability > lp->analysis[i].prob) {
                lp->analysis[i].prob = probability;
            }
            return 1;
        }
    }
    if (lp->analysis_count < kMaxProbs) {
        snprintf(lp->analysis[lp->analysis_count].mode,
                 sizeof(lp->analysis[lp->analysis_count].mode), "%s", m);
        lp->analysis[lp->analysis_count].prob = probability;
        lp->analysis_count++;
    }
    return 1;
}

int host_set_mode(void *ctx, const char *mode)
{
    if (mode == nullptr || *mode == '\0') {
        return 1;
    }
    return host_report_probability(ctx, mode, 100);
}

int host_get_foreground(void *ctx, plugin_foreground *out)
{
    (void)ctx;
    if (out == nullptr) {
        return 0;
    }
    memset(out, 0, sizeof(*out));

    /* 自检不依赖当前桌面窗口，避免用户前台是浏览器时误报 browsing */
    if (s_test_mode) {
        return 0;
    }

    HWND hwnd = GetForegroundWindow();
    if (hwnd == nullptr) {
        return 0;
    }

    wchar_t wtitle[256];
    int n = GetWindowTextW(hwnd, wtitle,
                           static_cast<int>(sizeof(wtitle) / sizeof(wtitle[0])));
    if (n > 0) {
        wide_to_utf8(wtitle, n, out->title, sizeof(out->title));
    }

    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid != 0) {
        HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (proc != nullptr) {
            wchar_t path[MAX_PATH];
            DWORD len = MAX_PATH;
            if (QueryFullProcessImageNameW(proc, 0, path, &len) && len > 0) {
                wchar_t *base = wcsrchr(path, L'\\');
                base = base != nullptr ? base + 1 : path;
                char narrow[MAX_PATH];
                wide_to_utf8(base, -1, narrow, sizeof(narrow));
                for (int i = 0; narrow[i] != '\0' && i < 127; i++) {
                    out->exe[i] = static_cast<char>(
                        tolower(static_cast<unsigned char>(narrow[i])));
                }
                out->exe[127] = '\0';
            }
            CloseHandle(proc);
        }
    }
    return 1;
}

uint32_t host_get_idle_ms(void *ctx)
{
    (void)ctx;
    LASTINPUTINFO li;
    li.cbSize = sizeof(li);
    if (!GetLastInputInfo(&li)) {
        return 0;
    }
    return static_cast<uint32_t>(GetTickCount64() - li.dwTime);
}

int host_is_fullscreen(void *ctx)
{
    (void)ctx;
    if (s_test_mode) {
        return s_test_fullscreen ? 1 : 0;
    }
    if (s_demo_fullscreen) {
        return 1;
    }
    HWND hwnd = GetForegroundWindow();
    if (hwnd == nullptr || IsIconic(hwnd) || !IsWindowVisible(hwnd)) {
        return 0;
    }
    RECT wr;
    if (!GetWindowRect(hwnd, &wr)) {
        return 0;
    }
    HMONITOR mon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi;
    mi.cbSize = sizeof(mi);
    if (mon == nullptr || !GetMonitorInfoW(mon, &mi)) {
        return 0;
    }
    const int tol = 2;
    return wr.left <= mi.rcMonitor.left + tol &&
           wr.top <= mi.rcMonitor.top + tol &&
           wr.right >= mi.rcMonitor.right - tol &&
           wr.bottom >= mi.rcMonitor.bottom - tol;
}

const plugin_host_api s_host_api_template = {
    PLUGIN_API_VERSION,
    nullptr,
    host_send_line,
    host_is_connected,
    host_now_ms,
    host_log,
    host_set_mode,
    host_get_foreground,
    host_get_idle_ms,
    host_report_probability,
    host_is_fullscreen,
};

/* ==================== config.json 解析 ==================== */

bool parse_plugin_object(const char *obj, int category, PluginEntry *e)
{
    memset(e, 0, sizeof(*e));
    e->enabled = true;
    e->category = category;
    e->cooldown_ms = 10000;
    snprintf(e->config, sizeof(e->config), "{}");

    const char *fv = nullptr;
    const char *fe = nullptr;
    if (object_field(obj, "name", &fv, &fe)) {
        parse_json_string(&fv, e->name, sizeof(e->name));
    }
    if (object_field(obj, "dll", &fv, &fe)) {
        parse_json_string(&fv, e->dll, sizeof(e->dll));
    }
    if (object_field(obj, "enabled", &fv, &fe)) {
        e->enabled = (strncmp(skip_ws(fv), "true", 4) == 0);
    }
    if (object_field(obj, "persist", &fv, &fe)) {
        e->persist = (strncmp(skip_ws(fv), "true", 4) == 0);
    }
    if (object_field(obj, "config", &fv, &fe)) {
        const char *cv = skip_ws(fv);
        if (*cv == '"') {
            parse_json_string(&cv, e->config, sizeof(e->config));
        } else {
            size_t len = static_cast<size_t>(fe - fv);
            if (len >= sizeof(e->config)) {
                len = sizeof(e->config) - 1;
            }
            memcpy(e->config, fv, len);
            e->config[len] = '\0';
        }
    }
    e->cooldown_ms = clamp_int(object_int(obj, "cooldown_ms", 10000),
                               1000, 600000);

    if (e->dll[0] == '\0') {
        return false;
    }
    if (e->name[0] == '\0') {
        const char *base = strrchr(e->dll, '\\');
        base = base != nullptr ? base + 1 : e->dll;
        snprintf(e->name, sizeof(e->name), "%s", base);
    }
    return true;
}

bool parse_plugin_array(const char *top, const char *key, int category,
                        PluginEntry *entries, int *count)
{
    const char *vs = nullptr;
    const char *ve = nullptr;
    if (!object_field(top, key, &vs, &ve)) {
        return false;
    }
    const char *arr = skip_ws(vs);
    if (*arr != '[') {
        log_msg("[config] \"%s\" must be an array", key);
        return false;
    }

    const char *q = arr + 1;
    while (*q != '\0') {
        q = skip_ws(q);
        if (*q == ']' || *q == '\0') {
            break;
        }
        if (*q != '{') {
            q = skip_ws(skip_json_value(q));
            if (*q == ',') {
                q++;
            }
            continue;
        }
        if (*count >= kMaxPlugins) {
            log_msg("[config] too many plugins (max %d)", kMaxPlugins);
            break;
        }
        PluginEntry &e = entries[*count];
        if (parse_plugin_object(q, category, &e)) {
            (*count)++;
        } else {
            log_msg("[config] %s entry has no \"dll\", skipped", key);
        }
        q = skip_ws(skip_json_value(q));
        if (*q == ',') {
            q++;
        }
    }
    return true;
}

bool parse_bindings(const char *top)
{
    const char *vs = nullptr;
    const char *ve = nullptr;
    if (!object_field(top, "bindings", &vs, &ve)) {
        return false;
    }
    const char *p = skip_ws(vs);
    if (*p != '{') {
        log_msg("[config] \"bindings\" must be an object");
        return false;
    }

    s_binding_count = 0;
    p = skip_ws(p + 1);
    while (*p != '\0' && *p != '}') {
        char mode[kModeLen];
        if (*p != '"' || !parse_json_string(&p, mode, sizeof(mode))) {
            break;
        }
        p = skip_ws(p);
        if (*p != ':') {
            break;
        }
        p = skip_ws(p + 1);

        if (*p == '[') {
            if (s_binding_count >= kMaxModes) {
                log_msg("[config] too many bindings (max %d)", kMaxModes);
                break;
            }
            ModeBinding &b = s_bindings[s_binding_count];
            memset(&b, 0, sizeof(b));
            snprintf(b.mode, sizeof(b.mode), "%s", mode);

            const char *a = skip_ws(p + 1);
            while (*a != '\0' && *a != ']') {
                char exec[kNameMax];
                if (*a == '"' && parse_json_string(&a, exec, sizeof(exec))) {
                    if (b.count < kMaxBindExecs) {
                        snprintf(b.execs[b.count], sizeof(b.execs[b.count]),
                                 "%s", exec);
                        b.count++;
                    }
                } else {
                    a = skip_ws(skip_json_value(a));
                }
                a = skip_ws(a);
                if (*a == ',') {
                    a++;
                }
            }
            p = skip_json_value(p);
            if (b.count > 0) {
                s_binding_count++;
            }
        } else {
            p = skip_json_value(p);
        }

        p = skip_ws(p);
        if (*p == ',') {
            p = skip_ws(p + 1);
        } else {
            break;
        }
    }
    return true;
}

bool parse_links(const char *top)
{
    s_link_count = 0;
    s_use_links = false;
    const char *vs = nullptr;
    const char *ve = nullptr;
    if (!object_field(top, "links", &vs, &ve)) {
        return false;
    }
    const char *p = skip_ws(vs);
    if (*p != '[') {
        log_msg("[config] \"links\" must be an array");
        return false;
    }
    s_use_links = true;
    p = skip_ws(p + 1);
    while (*p != '\0' && *p != ']') {
        if (*p == '{') {
            if (s_link_count >= kMaxLinks) {
                log_msg("[config] too many links (max %d)", kMaxLinks);
                break;
            }
            LinkEntry &l = s_links[s_link_count];
            memset(&l, 0, sizeof(l));
            const char *fv = nullptr;
            const char *fe = nullptr;
            const char *v;
            if (object_field(p, "monitor", &fv, &fe)) {
                v = fv;
                parse_json_string(&v, l.monitor, sizeof(l.monitor));
            }
            if (object_field(p, "mode", &fv, &fe)) {
                v = fv;
                parse_json_string(&v, l.mode, sizeof(l.mode));
            }
            if (object_field(p, "exec", &fv, &fe)) {
                v = fv;
                parse_json_string(&v, l.exec, sizeof(l.exec));
            }
            if (l.monitor[0] && l.mode[0] && l.exec[0]) {
                s_link_count++;
            }
            p = skip_json_value(p);
        } else {
            p = skip_ws(skip_json_value(p));
        }
        p = skip_ws(p);
        if (*p == ',') {
            p = skip_ws(p + 1);
        } else {
            break;
        }
    }
    log_msg("[config] links=%d (per-M enablement)", s_link_count);
    return true;
}

bool parse_behavior_action(const char *obj, BehaviorAction *a)
{
    memset(a, 0, sizeof(*a));
    char type[32] = "";
    const char *fv = nullptr;
    const char *fe = nullptr;
    if (!object_field(obj, "type", &fv, &fe)) {
        return false;
    }
    const char *v = fv;
    parse_json_string(&v, type, sizeof(type));
    if (strcmp(type, "serial") == 0) {
        a->type = ACT_SERIAL;
        if (object_field(obj, "cmd", &fv, &fe)) {
            v = fv;
            parse_json_string(&v, a->text, sizeof(a->text));
        }
        return a->text[0] != '\0';
    }
    if (strcmp(type, "delay") == 0) {
        a->type = ACT_DELAY;
        a->value = clamp_int(object_int(obj, "ms", 100), 0, 600000);
        return true;
    }
    if (strcmp(type, "wait_serial") == 0) {
        a->type = ACT_WAIT_SERIAL;
        if (object_field(obj, "match", &fv, &fe)) {
            v = fv;
            parse_json_string(&v, a->text, sizeof(a->text));
        }
        a->value = clamp_int(object_int(obj, "timeout_ms", 2000), 0, 600000);
        return a->text[0] != '\0';
    }
    if (strcmp(type, "log") == 0) {
        a->type = ACT_LOG;
        if (object_field(obj, "text", &fv, &fe)) {
            v = fv;
            parse_json_string(&v, a->text, sizeof(a->text));
        }
        return true;
    }
    return false;
}

bool parse_behaviors(const char *top, const char *key, BehaviorTable &table)
{
    table.count = 0;
    const char *vs = nullptr;
    const char *ve = nullptr;
    if (!object_field(top, key, &vs, &ve)) {
        return false;
    }
    const char *p = skip_ws(vs);
    if (*p != '{') {
        log_msg("[config] %s must be an object", key);
        return false;
    }
    p = skip_ws(p + 1);
    while (*p != '\0' && *p != '}') {
        char monitor[kNameMax];
        if (*p != '"' || !parse_json_string(&p, monitor, sizeof(monitor))) {
            break;
        }
        p = skip_ws(p);
        if (*p != ':') {
            break;
        }
        p = skip_ws(p + 1);
        if (*p == '[' && table.count < kMaxPlugins) {
            MonitorBehavior &b = table.entries[table.count];
            memset(&b, 0, sizeof(b));
            snprintf(b.monitor, sizeof(b.monitor), "%s", monitor);
            const char *a = skip_ws(p + 1);
            while (*a != '\0' && *a != ']') {
                a = skip_ws(a);
                if (*a == '{' && b.count < kMaxActions) {
                    BehaviorAction act;
                    if (parse_behavior_action(a, &act)) {
                        b.actions[b.count++] = act;
                    }
                    a = skip_json_value(a);
                } else {
                    a = skip_ws(skip_json_value(a));
                }
                a = skip_ws(a);
                if (*a == ',') {
                    a++;
                }
            }
            if (b.count > 0) {
                table.count++;
            }
        }
        p = skip_ws(skip_json_value(p));
        if (*p == ',') {
            p = skip_ws(p + 1);
        } else {
            break;
        }
    }
    log_msg("[config] %s=%d", key, table.count);
    return true;
}

bool parse_legacy_plugins(const char *top, PluginEntry *entries, int *count)
{
    int before = *count;
    if (!parse_plugin_array(top, "plugins", CAT_R, entries, count)) {
        return false;
    }
    for (int i = before; i < *count; i++) {
        if (s_binding_count >= kMaxModes) {
            break;
        }
        ModeBinding &b = s_bindings[s_binding_count];
        memset(&b, 0, sizeof(b));
        snprintf(b.mode, sizeof(b.mode), "always");
        snprintf(b.execs[0], sizeof(b.execs[0]), "%s", entries[i].name);
        b.count = 1;
        s_binding_count++;
    }
    return true;
}

bool parse_config_text(const std::string &text, PluginEntry *entries, int *count)
{
    *count = 0;
    s_binding_count = 0;
    s_link_count = 0;
    s_use_links = false;
    s_enter.count = s_exit.count = 0;

    const char *p = text.c_str();
    if (static_cast<unsigned char>(p[0]) == 0xEF &&
        static_cast<unsigned char>(p[1]) == 0xBB &&
        static_cast<unsigned char>(p[2]) == 0xBF) {
        p += 3;
    }
    p = skip_ws(p);
    if (*p != '{') {
        log_msg("[config] top-level object expected");
        return false;
    }

    s_analysis_interval_ms = clamp_int(
        object_int(p, "analysis_interval_ms", 5000), 1000, 600000);
    s_min_probability = clamp_int(
        object_int(p, "min_probability", 50), 0, 100);

    bool has_m = parse_plugin_array(p, "monitors", CAT_M, entries, count);
    bool has_r = parse_plugin_array(p, "executors", CAT_R, entries, count);
    if (!has_m && !has_r) {
        if (!parse_legacy_plugins(p, entries, count)) {
            log_msg("[config] \"monitors\"/\"executors\" (or legacy \"plugins\") not found");
            return false;
        }
    }
    parse_bindings(p);
    parse_links(p);
    parse_behaviors(p, "behaviors", s_enter);
    parse_behaviors(p, "exitBehaviors", s_exit);
    return true;
}

/* ==================== 模式绑定 ==================== */

bool binding_contains(const char *mode, const char *exec_name)
{
    for (int bi = 0; bi < s_binding_count; bi++) {
        const ModeBinding &b = s_bindings[bi];
        if (!ieq(b.mode, mode)) {
            continue;
        }
        for (int ei = 0; ei < b.count; ei++) {
            if (ieq(b.execs[ei], exec_name)) {
                return true;
            }
        }
    }
    return false;
}

bool link_contains(const char *monitor, const char *mode, const char *exec_name)
{
    for (int i = 0; i < s_link_count; i++) {
        const LinkEntry &l = s_links[i];
        if (ieq(l.monitor, monitor) && ieq(l.mode, mode) &&
            ieq(l.exec, exec_name)) {
            return true;
        }
    }
    return false;
}

bool link_has_monitor_mode(const char *monitor, const char *mode)
{
    for (int i = 0; i < s_link_count; i++) {
        const LinkEntry &l = s_links[i];
        if (ieq(l.monitor, monitor) && ieq(l.mode, mode)) {
            return true;
        }
    }
    return false;
}

void apply_selected_mode_locked()
{
    for (int i = 0; i < s_loaded_count; i++) {
        LoadedPlugin &lp = s_loaded[i];
        if (lp.category != CAT_R) {
            continue;
        }

        bool desired = binding_contains("always", lp.name);
        if (!desired && s_active_mode[0] != '\0') {
            if (s_use_links && s_active_monitor >= 0 &&
                s_active_monitor < s_loaded_count) {
                desired = link_contains(s_loaded[s_active_monitor].name,
                                        s_active_mode, lp.name);
            } else {
                desired = binding_contains(s_active_mode, lp.name);
            }
        }

        if (desired && !lp.enabled) {
            int rc = (lp.api != nullptr && lp.api->enable != nullptr)
                         ? lp.api->enable() : 1;
            if (rc == 0) {
                lp.enabled = true;
                lp.last_tick = host_now_ms(nullptr);
                log_msg("[modes] active=%s -> enable R:%s",
                        s_active_mode[0] ? s_active_mode : "always", lp.name);
            } else {
                log_msg("[modes] active=%s -> enable R:%s failed (%d)",
                        s_active_mode[0] ? s_active_mode : "always",
                        lp.name, rc);
            }
        } else if (!desired && lp.enabled) {
            if (lp.api != nullptr && lp.api->disable != nullptr) {
                lp.api->disable();
            }
            lp.enabled = false;
            log_msg("[modes] active=%s -> disable R:%s",
                    s_active_mode[0] ? s_active_mode : "-", lp.name);
        }
    }
}

const MonitorBehavior *find_behavior(const BehaviorTable &table, const char *monitor)
{
    for (int i = 0; i < table.count; i++) {
        if (ieq(table.entries[i].monitor, monitor)) {
            return &table.entries[i];
        }
    }
    return nullptr;
}

void disable_transient_r_locked()
{
    for (int i = 0; i < s_loaded_count; i++) {
        LoadedPlugin &lp = s_loaded[i];
        if (lp.category != CAT_R || !lp.enabled || binding_contains("always", lp.name)) {
            continue;
        }
        if (lp.api != nullptr && lp.api->disable != nullptr) {
            lp.api->disable();
        }
        lp.enabled = false;
        log_msg("[behavior] disable R:%s while running actions", lp.name);
    }
}

// Stop the previous R first. The worker then drains exit and entry in order,
// without allocating a combined action buffer or blocking the keyboard hook.
void transition_locked(int target, const char *mode)
{
    bool changed = target != s_active_monitor || !ieq(mode, s_active_mode);
    const auto *leave = changed && s_active_monitor >= 0
        ? find_behavior(s_exit, s_loaded[s_active_monitor].name) : nullptr;
    const auto *enter = changed && target >= 0
        ? find_behavior(s_enter, s_loaded[target].name) : nullptr;
    if (!leave && !enter) {
        snprintf(s_active_mode, sizeof(s_active_mode), "%s", mode);
        s_active_monitor = target;
        apply_selected_mode_locked();
        return;
    }
    s_behavior_active = true;
    s_sequence = leave ? leave : enter;
    s_pending_enter = leave ? enter : nullptr;
    s_behavior_action = 0;
    s_behavior_wait = 0;
    s_behavior_due = 0;
    s_behavior_match[0] = '\0';
    snprintf(s_behavior_target_mode, sizeof(s_behavior_target_mode), "%s",
             mode);
    s_behavior_target_monitor = target;
    s_active_mode[0] = '\0';
    s_active_monitor = -1;
    disable_transient_r_locked();
    log_msg("[behavior] exit=%d enter=%d target=%s", leave ? leave->count : 0,
            enter ? enter->count : 0, mode);
}

void finish_behavior_locked()
{
    s_behavior_active = false;
    s_sequence = s_pending_enter = nullptr;
    s_behavior_wait = 0;
    snprintf(s_active_mode, sizeof(s_active_mode), "%s",
             s_behavior_target_mode);
    s_active_monitor = s_behavior_target_monitor;
    apply_selected_mode_locked();
    log_msg("[behavior] done -> active=%s R enabled", s_active_mode);
}

void run_behaviors(uint64_t now)
{
    if (!s_behavior_active || !s_sequence) return;
    for (;;) {
        if (s_behavior_wait == 1) {
            if (now < s_behavior_due) {
                return;
            }
            s_behavior_wait = 0;
            s_behavior_action++;
            continue;
        }
        if (s_behavior_wait == 2) {
            char line[256];
            bool matched = false;
            while (!s_test_mode && esp32_serial_read_line(line, sizeof(line), 0)) {
                log_msg("[esp] %s", line);
                if (s_behavior_match[0] &&
                    strstr(line, s_behavior_match) != nullptr) {
                    matched = true;
                }
            }
            if (matched) {
                log_msg("[behavior] matched serial: %s", s_behavior_match);
                s_behavior_wait = 0;
                s_behavior_action++;
                continue;
            }
            if (now >= s_behavior_due) {
                log_msg("[behavior] wait serial timeout: %s",
                        s_behavior_match);
                s_behavior_wait = 0;
                s_behavior_action++;
                continue;
            }
            return;
        }
        if (s_behavior_action >= s_sequence->count) {
            if (s_pending_enter) {
                s_sequence = s_pending_enter;
                s_pending_enter = nullptr;
                s_behavior_action = 0;
                continue;
            }
            EnterCriticalSection(&s_plugin_lock);
            finish_behavior_locked();
            LeaveCriticalSection(&s_plugin_lock);
            return;
        }
        const BehaviorAction &a = s_sequence->actions[s_behavior_action];
        if (a.type == ACT_SERIAL) {
            if (host_send_line(nullptr, a.text)) {
                log_msg("[behavior] serial: %s", a.text);
            } else {
                log_msg("[behavior] serial send failed: %s", a.text);
            }
            s_behavior_action++;
        } else if (a.type == ACT_LOG) {
            log_msg("[behavior] %s", a.text);
            s_behavior_action++;
        } else if (a.type == ACT_DELAY) {
            s_behavior_wait = 1;
            s_behavior_due = now + static_cast<uint64_t>(a.value);
            log_msg("[behavior] delay %d ms", a.value);
        } else if (a.type == ACT_WAIT_SERIAL) {
            s_behavior_wait = 2;
            s_behavior_due = now + static_cast<uint64_t>(a.value);
            snprintf(s_behavior_match, sizeof(s_behavior_match), "%s",
                     a.text);
            log_msg("[behavior] wait serial %s (timeout %d ms)", a.text,
                    a.value);
        } else {
            s_behavior_action++;
        }
    }
}

void validate_bindings_locked()
{
    for (int bi = 0; bi < s_binding_count; bi++) {
        const ModeBinding &b = s_bindings[bi];
        for (int ei = 0; ei < b.count; ei++) {
            bool found = false;
            for (int i = 0; i < s_loaded_count; i++) {
                if (s_loaded[i].category == CAT_R &&
                    ieq(s_loaded[i].name, b.execs[ei])) {
                    found = true;
                    break;
                }
            }
            if (!found) {
                log_msg("[config] binding %s -> %s: no such executor",
                        b.mode, b.execs[ei]);
            }
        }
    }
    for (int li = 0; li < s_link_count; li++) {
        const LinkEntry &l = s_links[li];
        bool m_found = false;
        bool r_found = false;
        for (int i = 0; i < s_loaded_count; i++) {
            if (s_loaded[i].category == CAT_M &&
                ieq(s_loaded[i].name, l.monitor)) {
                m_found = true;
            }
            if (s_loaded[i].category == CAT_R && ieq(s_loaded[i].name, l.exec)) {
                r_found = true;
            }
        }
        if (!m_found || !r_found) {
            log_msg("[config] link %s/%s -> %s: missing plugin",
                    l.monitor, l.mode, l.exec);
        }
    }
}

/* ==================== 插件加载/卸载（调用方需持有锁） ==================== */

void unload_plugins_locked()
{
    for (int i = 0; i < s_loaded_count; i++) {
        LoadedPlugin &lp = s_loaded[i];
        if (lp.enabled && lp.api != nullptr && lp.api->disable != nullptr) {
            lp.api->disable();
        }
        if (lp.api != nullptr && lp.api->shutdown != nullptr) {
            lp.api->shutdown();
        }
        if (lp.call_lock_ready) {
            DeleteCriticalSection(&lp.call_lock);
            lp.call_lock_ready = false;
        }
        if (lp.dll != nullptr) {
            FreeLibrary(lp.dll);
        }
        memset(&lp, 0, sizeof(lp));
    }
    s_loaded_count = 0;
    s_binding_count = 0;
    s_link_count = 0;
    s_use_links = false;
    s_enter.count = s_exit.count = 0;
    s_behavior_active = false;
    s_sequence = s_pending_enter = nullptr;
    s_behavior_action = 0;
    s_behavior_wait = 0;
    s_behavior_match[0] = '\0';
    s_active_mode[0] = '\0';
    s_active_monitor = -1;
    s_cooldown_until = 0;
    s_next_analysis = 0;
}

uint32_t min_tick_locked()
{
    uint32_t m = 0;
    for (int i = 0; i < s_loaded_count; i++) {
        const LoadedPlugin &lp = s_loaded[i];
        bool active = (lp.category == CAT_M) || lp.enabled;
        if (active && lp.tick_ms > 0 && lp.api && lp.api->on_tick) {
            if (m == 0 || lp.tick_ms < m) {
                m = lp.tick_ms;
            }
        }
    }
    return m;
}

void load_plugins_exclusive()
{
    std::string text;
    uint64_t stamp = 0;
    uint64_t size = 0;
    const bool has_file = file_stamp(s_config_w, &stamp, &size);
    const bool ok = has_file && read_text_file(s_config_w, text);

    EnterCriticalSection(&s_plugin_lock);
    unload_plugins_locked();

    if (!ok) {
        s_config_stamp = 0;
        s_config_size = 0;
        LeaveCriticalSection(&s_plugin_lock);
        log_msg("[plugins] config not found: %ls", s_config_w);
        return;
    }

    s_config_stamp = stamp;
    s_config_size = size;

    PluginEntry entries[kMaxPlugins];
    int entry_count = 0;
    if (!parse_config_text(text, entries, &entry_count)) {
        LeaveCriticalSection(&s_plugin_lock);
        return;
    }
    log_msg("[plugins] analysis_interval=%dms min_probability=%d",
            s_analysis_interval_ms, s_min_probability);

    const uint64_t now = host_now_ms(nullptr);
    for (int i = 0; i < entry_count; i++) {
        const PluginEntry &e = entries[i];
        if (!e.enabled) {
            log_msg("[plugins] %s %s: disabled in json, not loaded",
                    e.category == CAT_M ? "M" : "R", e.name);
            continue;
        }
        if (s_loaded_count >= kMaxPlugins) {
            break;
        }

        wchar_t wpath[MAX_PATH];
        if (!resolve_dll_path(e.dll, wpath)) {
            log_msg("[plugins] %s: bad dll path \"%s\"", e.name, e.dll);
            continue;
        }
        bool duplicate = false;
        for (int j = 0; j < s_loaded_count; j++) {
            if (_wcsicmp(s_loaded[j].wpath, wpath) == 0) {
                duplicate = true;
                break;
            }
        }
        if (duplicate) {
            log_msg("[plugins] %s: duplicate dll, skipped", e.name);
            continue;
        }

        HMODULE h = LoadLibraryW(wpath);
        if (h == nullptr) {
            log_msg("[plugins] %s: LoadLibrary failed (%lu) %ls",
                    e.name, static_cast<unsigned long>(GetLastError()), wpath);
            continue;
        }

        typedef const plugin_api *(*get_api_fn)(void);
        get_api_fn get_api =
            reinterpret_cast<get_api_fn>(
                reinterpret_cast<void *>(GetProcAddress(h, "plugin_get_api")));
        if (get_api == nullptr) {
            log_msg("[plugins] %s: plugin_get_api not found (%lu)", e.name,
                    static_cast<unsigned long>(GetLastError()));
            FreeLibrary(h);
            continue;
        }

        const plugin_api *api = get_api();
        if (api == nullptr || api->api_version != PLUGIN_API_VERSION) {
            log_msg("[plugins] %s: ABI version mismatch (need %u)", e.name,
                    static_cast<unsigned>(PLUGIN_API_VERSION));
            FreeLibrary(h);
            continue;
        }

        LoadedPlugin &lp = s_loaded[s_loaded_count];
        memset(&lp, 0, sizeof(lp));
        lp.dll = h;
        lp.api = api;
        lp.category = e.category;
        lp.enabled = false;
        lp.tick_ms = api->tick_interval_ms;
        lp.last_tick = now;
        lp.persist = e.persist;
        lp.cooldown_ms = e.cooldown_ms;
        snprintf(lp.name, sizeof(lp.name), "%s", e.name);
        snprintf(lp.api_name, sizeof(lp.api_name), "%s",
                 api->name != nullptr ? api->name : e.name);
        snprintf(lp.inline_cfg, sizeof(lp.inline_cfg), "%s", e.config);
        wcsncpy(lp.wpath, wpath, MAX_PATH - 1);
        wcstombs(lp.path, wpath, sizeof(lp.path) - 1);
        resolve_plugin_cfg_path(wpath, e.name, lp.cfg_path);
        lp.host_api = s_host_api_template;
        lp.host_api.ctx = &lp;

        InitializeCriticalSection(&lp.call_lock);
        lp.call_lock_ready = true;
        s_loaded_count++;           /* 让 init/enable 里的回调能找到本记录 */

        /* 独立配置：<name>_config.json 优先于 config.json 内联 config */
        char cfg_text[kCfgMax];
        snprintf(cfg_text, sizeof(cfg_text), "%s", e.config);
        uint64_t cfg_stamp = 0;
        uint64_t cfg_size = 0;
        if (lp.cfg_path[0] != L'\0' &&
            file_stamp(lp.cfg_path, &cfg_stamp, &cfg_size)) {
            std::string file_text;
            if (read_text_file(lp.cfg_path, file_text)) {
                size_t n = file_text.size();
                if (n >= sizeof(cfg_text)) {
                    n = sizeof(cfg_text) - 1;
                }
                memcpy(cfg_text, file_text.data(), n);
                cfg_text[n] = '\0';
                lp.has_cfg_file = true;
                lp.cfg_stamp = cfg_stamp;
                lp.cfg_size = cfg_size;
                log_msg("[plugins] %s: using %ls", e.name, lp.cfg_path);
            }
        }

        int rc = api->init != nullptr
                     ? api->init(&lp.host_api, cfg_text) : 1;
        if (rc != 0) {
            log_msg("[plugins] %s: init failed (%d)", e.name, rc);
            if (api->shutdown != nullptr) {
                api->shutdown();
            }
            DeleteCriticalSection(&lp.call_lock);
            s_loaded_count--;
            memset(&lp, 0, sizeof(lp));
            FreeLibrary(h);
            continue;
        }

        if (e.category == CAT_M) {
            int erc = api->enable != nullptr ? api->enable() : 1;
            if (erc != 0) {
                log_msg("[plugins] M:%s enable failed (%d)", e.name, erc);
                if (api->shutdown != nullptr) {
                    api->shutdown();
                }
                DeleteCriticalSection(&lp.call_lock);
                s_loaded_count--;
                memset(&lp, 0, sizeof(lp));
                FreeLibrary(h);
                continue;
            }
            lp.enabled = true;
        }

        log_msg("[plugins] %s:%s %s loaded%s", e.category == CAT_M ? "M" : "R",
                lp.name, api->version != nullptr ? api->version : "",
                lp.tick_ms > 0 ? "" : " (no tick)");
    }

    validate_bindings_locked();
    s_active_mode[0] = '\0';
    s_active_monitor = -1;
    s_cooldown_until = 0;
    apply_selected_mode_locked();
    s_next_analysis = host_now_ms(nullptr);

    if (s_loaded_count == 0) {
        log_msg("[plugins] no plugin loaded from %ls", s_config_w);
    }
    LeaveCriticalSection(&s_plugin_lock);
}

/* ==================== 并行分析 ==================== */

struct AnalysisJob {
    LoadedPlugin *lp;
    uint64_t now;
};

DWORD WINAPI analysis_proc(LPVOID param)
{
    AnalysisJob *job = static_cast<AnalysisJob *>(param);
    LoadedPlugin *lp = job->lp;
    if (lp->call_lock_ready) {
        EnterCriticalSection(&lp->call_lock);
    }
    if (lp->api != nullptr && lp->api->on_analyze != nullptr) {
        lp->api->on_analyze(job->now);
    }
    if (lp->call_lock_ready) {
        LeaveCriticalSection(&lp->call_lock);
    }
    return 0;
}

void run_analysis_cycle(uint64_t now)
{
    if (s_behavior_active) {
        s_next_analysis = now + 1000;
        return;
    }
    if (now < s_cooldown_until) {
        s_next_analysis = s_cooldown_until;
        return;
    }

    int idxs[kMaxPlugins];
    int n = 0;

    EnterCriticalSection(&s_plugin_lock);
    for (int i = 0; i < s_loaded_count; i++) {
        LoadedPlugin &lp = s_loaded[i];
        if (lp.category == CAT_M && lp.enabled && lp.api != nullptr &&
            lp.api->on_analyze != nullptr) {
            lp.analysis_count = 0;
            idxs[n++] = i;
        }
    }
    LeaveCriticalSection(&s_plugin_lock);

    if (n == 0) {
        EnterCriticalSection(&s_plugin_lock);
        if (s_active_mode[0] != '\0') {
            transition_locked(-1, "");
        }
        s_cooldown_until = 0;
        s_next_analysis = now + static_cast<uint64_t>(s_analysis_interval_ms);
        LeaveCriticalSection(&s_plugin_lock);
        return;
    }

    AnalysisJob jobs[kMaxPlugins];
    HANDLE threads[kMaxPlugins];
    int tcount = 0;
    for (int j = 0; j < n; j++) {
        jobs[j].lp = &s_loaded[idxs[j]];
        jobs[j].now = now;
        threads[j] = CreateThread(nullptr, 0, analysis_proc, &jobs[j], 0, nullptr);
        if (threads[j] != nullptr) {
            tcount++;
        } else {
            analysis_proc(&jobs[j]);   /* 线程创建失败则同步执行 */
            threads[j] = nullptr;
        }
    }
    if (tcount > 0) {
        HANDLE waits[kMaxPlugins];
        int wc = 0;
        for (int j = 0; j < n; j++) {
            if (threads[j] != nullptr) {
                waits[wc++] = threads[j];
            }
        }
        WaitForMultipleObjects(static_cast<DWORD>(wc), waits, TRUE, 3000);
        for (int j = 0; j < n; j++) {
            if (threads[j] != nullptr) {
                CloseHandle(threads[j]);
            }
        }
    }

    int best_prob = -1;
    int best_idx = -1;
    char best_mode[kModeLen] = "";
    for (int j = 0; j < n; j++) {
        const LoadedPlugin &lp = s_loaded[idxs[j]];
        for (int k = 0; k < lp.analysis_count; k++) {
            /* 有 links 时只用该 M 箭头连接的模式参与竞争，避免未连接
             * 的行为（例如浏览）抢占并进入冷却。 */
            if (s_use_links &&
                !link_has_monitor_mode(lp.name, lp.analysis[k].mode)) {
                continue;
            }
            if (lp.analysis[k].prob > best_prob) {
                best_prob = lp.analysis[k].prob;
                snprintf(best_mode, sizeof(best_mode), "%s",
                         lp.analysis[k].mode);
                best_idx = idxs[j];
            }
        }
    }

    EnterCriticalSection(&s_plugin_lock);

    if (best_prob >= s_min_probability && best_idx >= 0) {
        bool changed = !ieq(best_mode, s_active_mode) ||
                       best_idx != s_active_monitor;
        uint64_t cooldown =
            static_cast<uint64_t>(s_loaded[best_idx].cooldown_ms);
        transition_locked(best_idx, best_mode);
        s_cooldown_until = now + cooldown;
        s_next_analysis = s_cooldown_until;
        log_msg("[analysis] winner M:%s mode=%s prob=%d %s cooldown=%llums",
                s_loaded[best_idx].name, best_mode, best_prob, changed ? "switch" : "keep",
                static_cast<unsigned long long>(cooldown));
    } else {
        bool persist_keep = s_active_monitor >= 0 &&
                            s_active_monitor < s_loaded_count &&
                            s_loaded[s_active_monitor].persist;
        if (persist_keep) {
            /* 该 M 上次激活、现在识别失败，且没有其他 M 成功：
             * 沿用它的 R，直到其他 M 激活。 */
            apply_selected_mode_locked();
            s_cooldown_until = 0;
            s_next_analysis =
                now + static_cast<uint64_t>(s_analysis_interval_ms);
            log_msg("[analysis] no mode >= %d (best %d), persist M:%s keep "
                    "R (active=%s)",
                    s_min_probability, best_prob,
                    s_loaded[s_active_monitor].name, s_active_mode);
        } else {
            if (s_active_monitor >= 0) transition_locked(-1, "");
            s_cooldown_until = 0;
            s_next_analysis =
                now + static_cast<uint64_t>(s_analysis_interval_ms);
            log_msg("[analysis] no mode >= %d (best %d), stop current R",
                    s_min_probability, best_prob);
        }
    }

    LeaveCriticalSection(&s_plugin_lock);
}

/* ==================== 插件配置热更新 ==================== */

void check_plugin_configs()
{
    for (int i = 0; i < s_loaded_count; i++) {
        LoadedPlugin &lp = s_loaded[i];
        if (lp.cfg_path[0] == L'\0') {
            continue;
        }
        uint64_t stamp = 0;
        uint64_t size = 0;
        bool exists = file_stamp(lp.cfg_path, &stamp, &size);
        if (!exists) {
            if (lp.has_cfg_file) {
                lp.has_cfg_file = false;
                log_msg("[config] %s: %ls removed, keep last config",
                        lp.name, lp.cfg_path);
            }
            continue;
        }
        if (lp.has_cfg_file && stamp == lp.cfg_stamp && size == lp.cfg_size) {
            continue;
        }

        std::string text;
        if (!read_text_file(lp.cfg_path, text)) {
            continue;
        }
        lp.cfg_stamp = stamp;
        lp.cfg_size = size;
        lp.has_cfg_file = true;

        if (lp.api == nullptr || lp.api->reconfigure == nullptr) {
            if (!lp.cfg_warned) {
                lp.cfg_warned = true;
                log_msg("[config] %s: plugin has no reconfigure(), ignored",
                        lp.name);
            }
            continue;
        }

        EnterCriticalSection(&s_plugin_lock);
        if (lp.call_lock_ready) {
            EnterCriticalSection(&lp.call_lock);
        }
        int rc = lp.api->reconfigure(text.c_str());
        if (lp.call_lock_ready) {
            LeaveCriticalSection(&lp.call_lock);
        }
        LeaveCriticalSection(&s_plugin_lock);
        log_msg("[config] %s: reconfigure %ls (%s)", lp.name, lp.cfg_path,
                rc == 0 ? "ok" : "failed");
    }
}

void tick_plugins(uint64_t now)
{
    if (!s_plugin_lock_ready) {
        return;
    }
    EnterCriticalSection(&s_plugin_lock);
    for (int i = 0; i < s_loaded_count; i++) {
        LoadedPlugin &lp = s_loaded[i];
        bool active = (lp.category == CAT_M) || lp.enabled;
        if (!active || lp.tick_ms == 0 || lp.api == nullptr ||
            lp.api->on_tick == nullptr) {
            continue;
        }
        if (now - lp.last_tick >= lp.tick_ms) {
            lp.last_tick = now;
            if (lp.call_lock_ready) {
                EnterCriticalSection(&lp.call_lock);
            }
            lp.api->on_tick(now);
            if (lp.call_lock_ready) {
                LeaveCriticalSection(&lp.call_lock);
            }
        }
    }
    LeaveCriticalSection(&s_plugin_lock);
}

void reload_if_changed()
{
    uint64_t stamp = 0;
    uint64_t size = 0;
    if (!file_stamp(s_config_w, &stamp, &size)) {
        if (s_config_stamp != 0) {
            log_msg("[plugins] config removed; unloading plugins");
            load_plugins_exclusive();
        }
        return;
    }
    if (stamp == s_config_stamp && size == s_config_size) {
        return;
    }
    log_msg("[plugins] config changed; reloading");
    load_plugins_exclusive();
}

/* ==================== 服务线程 ==================== */

DWORD WINAPI service_proc(LPVOID param)
{
    (void)param;
    uint64_t next_config_check = GetTickCount64() + 2000;

    while (s_service_running) {
        uint64_t now = GetTickCount64();
        if (now >= next_config_check) {
            next_config_check = now + 2000;
            reload_if_changed();
            check_plugin_configs();
        }

        now = GetTickCount64();
        run_behaviors(now);
        now = GetTickCount64();
        if (now >= s_next_analysis) {
            run_analysis_cycle(now);
            now = GetTickCount64();
        }
        tick_plugins(now);

        uint32_t wait_ms = 2000;
        EnterCriticalSection(&s_plugin_lock);
        uint32_t tick = min_tick_locked();
        LeaveCriticalSection(&s_plugin_lock);
        if (tick > 0 && tick < wait_ms) {
            wait_ms = tick;
        }
        uint64_t now2 = GetTickCount64();
        if (s_next_analysis > now2 &&
            s_next_analysis - now2 < static_cast<uint64_t>(wait_ms)) {
            wait_ms = static_cast<uint32_t>(s_next_analysis - now2);
        }
        if (s_behavior_active) {
            if (s_behavior_wait == 1 && s_behavior_due > now2 &&
                s_behavior_due - now2 < static_cast<uint64_t>(wait_ms)) {
                wait_ms = static_cast<uint32_t>(s_behavior_due - now2);
            } else if (s_behavior_wait == 2 && wait_ms > 20) {
                wait_ms = 20;
            } else if (s_behavior_wait == 0 && wait_ms > 10) {
                wait_ms = 10;
            }
        }
        if (wait_ms < 1) {
            wait_ms = 1;
        }
        WaitForSingleObject(s_service_wake, wait_ms);
    }
    return 0;
}

} // namespace

/* ==================== 对外接口 ==================== */

bool plugin_host_start(const char *config_path_utf8)
{
    if (!s_plugin_lock_ready) {
        InitializeCriticalSection(&s_plugin_lock);
        s_plugin_lock_ready = true;
    }
    if (!resolve_config_path(config_path_utf8, s_config_w)) {
        log_msg("[plugins] cannot resolve config path");
        return false;
    }
    log_msg("[plugins] config: %ls", s_config_w);

    load_plugins_exclusive();

    s_service_wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (s_service_wake == nullptr) {
        log_msg("[plugins] service event create failed");
        return s_loaded_count > 0;
    }

    s_service_running = true;
    s_service = CreateThread(nullptr, 0, service_proc, nullptr, 0, nullptr);
    if (s_service == nullptr) {
        s_service_running = false;
        CloseHandle(s_service_wake);
        s_service_wake = nullptr;
        log_msg("[plugins] service thread create failed");
        return s_loaded_count > 0;
    }
    SetThreadPriority(s_service, THREAD_PRIORITY_BELOW_NORMAL);
    return s_loaded_count > 0;
}

void plugin_host_set_demo_fullscreen(bool on)
{
    s_demo_fullscreen = on;
}

bool plugin_host_config_hidden_start()
{
    /* 只读取顶层 hidden_start；配置缺失或格式不对时按关闭处理。
     * 该选项只在进程启动阶段使用（main.cpp 决定是否建托盘图标/日志窗口
     * 以及是否替换旧实例），不属于热重载范围。 */
    wchar_t path[MAX_PATH];
    if (!resolve_config_path(nullptr, path)) {
        return false;
    }
    std::string text;
    if (!read_text_file(path, text)) {
        return false;
    }

    const char *p = text.c_str();
    if (text.size() >= 3 && static_cast<unsigned char>(p[0]) == 0xEF &&
        static_cast<unsigned char>(p[1]) == 0xBB &&
        static_cast<unsigned char>(p[2]) == 0xBF) {
        p += 3;
    }
    p = skip_ws(p);
    if (*p != '{') {
        return false;
    }
    return object_bool(p, "hidden_start", false);
}

void plugin_host_reload()
{
    if (!s_plugin_lock_ready) {
        return;
    }
    log_msg("[plugins] manual reload");
    load_plugins_exclusive();
}

void plugin_host_stop()
{
    s_service_running = false;
    if (s_service_wake != nullptr) {
        SetEvent(s_service_wake);
    }
    if (s_service != nullptr) {
        WaitForSingleObject(s_service, 5000);
        CloseHandle(s_service);
        s_service = nullptr;
    }
    if (s_service_wake != nullptr) {
        CloseHandle(s_service_wake);
        s_service_wake = nullptr;
    }

    if (!s_plugin_lock_ready) {
        return;
    }
    EnterCriticalSection(&s_plugin_lock);
    unload_plugins_locked();
    LeaveCriticalSection(&s_plugin_lock);
}

void plugin_host_dispatch_key(const PluginKeyInput &in)
{
    if (!s_plugin_lock_ready) {
        return;
    }
    plugin_key_event ev;
    ev.vk = in.vk;
    ev.scan = in.scan;
    ev.text = in.text;
    ev.text_len = in.text_len;
    ev.shift = in.shift ? 1u : 0u;
    ev.ctrl = in.ctrl ? 1u : 0u;
    ev.alt = in.alt ? 1u : 0u;
    ev.win = in.win ? 1u : 0u;
    ev.caps = in.caps ? 1u : 0u;

    EnterCriticalSection(&s_plugin_lock);
    for (int i = 0; i < s_loaded_count; i++) {
        LoadedPlugin &lp = s_loaded[i];
        if (lp.category != CAT_M || !lp.enabled || lp.api == nullptr ||
            lp.api->on_key == nullptr) {
            continue;
        }
        if (lp.call_lock_ready) {
            EnterCriticalSection(&lp.call_lock);
        }
        lp.api->on_key(&ev);
        if (lp.call_lock_ready) {
            LeaveCriticalSection(&lp.call_lock);
        }
    }
    for (int i = 0; i < s_loaded_count; i++) {
        LoadedPlugin &lp = s_loaded[i];
        if (lp.category != CAT_R || !lp.enabled || lp.api == nullptr ||
            lp.api->on_key == nullptr) {
            continue;
        }
        if (lp.call_lock_ready) {
            EnterCriticalSection(&lp.call_lock);
        }
        lp.api->on_key(&ev);
        if (lp.call_lock_ready) {
            LeaveCriticalSection(&lp.call_lock);
        }
    }
    LeaveCriticalSection(&s_plugin_lock);
}

void selftest_drain_behaviors()
{
    int guard = 0;
    while (s_behavior_active && guard++ < 200) {
        run_behaviors(s_test_now);
        if (!s_behavior_active) {
            break;
        }
        if ((s_behavior_wait == 1 || s_behavior_wait == 2) &&
            s_behavior_due > s_test_now) {
            s_test_now = s_behavior_due;
        } else {
            s_test_now += 10;
        }
    }
}

bool plugin_host_selftest(const char *config_path_utf8)
{
    s_test_mode = true;
    s_test_now = 1000;
    s_test_fullscreen = false;
    s_capture_count = 0;

    if (!s_plugin_lock_ready) {
        InitializeCriticalSection(&s_plugin_lock);
        s_plugin_lock_ready = true;
    }
    if (!resolve_config_path(config_path_utf8, s_config_w)) {
        s_test_mode = false;
        return false;
    }
    log_msg("[plugins] config: %ls", s_config_w);

    load_plugins_exclusive();
    if (s_loaded_count == 0) {
        log_msg("[plugin-selftest] no plugin loaded");
        plugin_host_stop();
        s_test_mode = false;
        return false;
    }

    int monitors = 0;
    int executors = 0;
    for (int i = 0; i < s_loaded_count; i++) {
        if (s_loaded[i].category == CAT_M) {
            monitors++;
        } else {
            executors++;
        }
    }

    /* 1) 三个按键 -> 下一个分析周期识别 typing -> 启用 letter_rain */
    static const char word[] = { 'A', 'B', 'C' };
    for (int i = 0; i < static_cast<int>(sizeof(word)); i++) {
        PluginKeyInput in;
        memset(&in, 0, sizeof(in));
        in.vk = static_cast<uint32_t>(word[i]);
        in.text = &word[i];
        in.text_len = 1;
        plugin_host_dispatch_key(in);
    }

    s_test_now += static_cast<uint64_t>(s_analysis_interval_ms);
    run_analysis_cycle(s_test_now);
    selftest_drain_behaviors();

    /* 打字模式已启用 letter_rain：再按一个键生成 ml:c */
    static const char key_d = 'D';
    PluginKeyInput in2;
    memset(&in2, 0, sizeof(in2));
    in2.vk = static_cast<uint32_t>(key_d);
    in2.text = &key_d;
    in2.text_len = 1;
    plugin_host_dispatch_key(in2);

    /* 2) 冷却结束后没有新的 typing -> 停掉 letter_rain */
    if (s_test_now < s_cooldown_until) {
        s_test_now = s_cooldown_until;
    }
    run_analysis_cycle(s_test_now);
    selftest_drain_behaviors();

    /* 3) 全屏观影 -> watching 概率 -> 切换到 coin_rain */
    s_test_now += static_cast<uint64_t>(s_analysis_interval_ms);
    s_test_fullscreen = true;
    run_analysis_cycle(s_test_now);
    selftest_drain_behaviors();

    /* 4) 推进系统时间让 coin_rain spawn / kill */
    s_test_now += 500;
    tick_plugins(s_test_now);
    s_test_now += 6000;
    tick_plugins(s_test_now);

    // Repeated winner must not replay actions. Then release fullscreen
    // and let persist decide whether we return to idle.
    for (int pass = 0; pass < 2; ++pass) {
        s_test_fullscreen = pass == 0;
        s_test_now += static_cast<uint64_t>(s_analysis_interval_ms);
        if (s_test_now < s_cooldown_until) s_test_now = s_cooldown_until;
        run_analysis_cycle(s_test_now);
        selftest_drain_behaviors();
    }

    int label_cmds = 0;
    int coin_cmds = 0;
    int kills = 0;
    for (int i = 0; i < s_capture_count; i++) {
        if (strstr(s_capture[i], ",label,") != nullptr) {
            label_cmds++;
        }
        if (strstr(s_capture[i], ",button,") != nullptr) {
            coin_cmds++;
        }
        if (strncmp(s_capture[i], "ml:k,", 5) == 0) {
            kills++;
        }
    }

    log_msg("[plugin-selftest] M=%d R=%d bindings=%d captured=%d "
            "letter=%d coin=%d kill=%d", monitors, executors,
            s_binding_count, s_capture_count, label_cmds, coin_cmds, kills);
    for (int i = 0; i < s_capture_count && i < 8; i++) {
        log_msg("  %s", s_capture[i]);
    }

    plugin_host_stop();
    s_test_mode = false;
    return monitors >= 2 && executors >= 2 && label_cmds > 0 &&
           coin_cmds > 0 && kills > 0;
}
