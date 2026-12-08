/*
 * Watching Monitor — M 型（监控）插件：全屏播放（观影）识别
 *
 * 每个分析周期（由宿主按 analysis_interval_ms 驱动）检查前台窗口是否
 * 全屏；若是，按 exe 类型报告 "watching" 概率：
 *   watch_exe 列表（播放器）   -> prob_player   (默认 95)
 *   browser_exe 列表（网页视频）-> prob_browser  (默认 80)
 *   其它全屏窗口              -> prob_fullscreen(默认 60)
 *
 * 与 Activity Monitor 并行运行：全屏游戏时若 Activity 的 game_exe 命中了
 * 更高的 game 概率，则 game 会胜出。
 */
#include "plugin_api.h"

#include <windows.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace {

constexpr int kMaxExes = 8;
constexpr int kExeLen = 64;

struct ExeList {
    char items[kMaxExes][kExeLen];
    int count;
};

struct Config {
    int prob_player;
    int prob_browser;
    int prob_fullscreen;
    ExeList watch;
    ExeList browser;
};

Config s_cfg;
const plugin_host_api *g_host = nullptr;
bool s_enabled = false;

int clamp_int(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

int cfg_int(const char *json, const char *key, int def)
{
    if (json == nullptr || key == nullptr) {
        return def;
    }
    char pat[64];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    const char *p = strstr(json, pat);
    if (p == nullptr) {
        return def;
    }
    p += strlen(pat);
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') {
        p++;
    }
    if (*p != ':') {
        return def;
    }
    p++;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') {
        p++;
    }
    char *end = nullptr;
    long v = strtol(p, &end, 10);
    return end == p ? def : static_cast<int>(v);
}

bool cfg_string(const char *json, const char *key, char *out, int cap)
{
    if (json == nullptr || key == nullptr || out == nullptr || cap <= 0) {
        return false;
    }
    char pat[64];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    const char *p = strstr(json, pat);
    if (p == nullptr) {
        return false;
    }
    p += strlen(pat);
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') {
        p++;
    }
    if (*p != ':') {
        return false;
    }
    p++;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') {
        p++;
    }
    if (*p != '"') {
        return false;
    }
    p++;
    int n = 0;
    while (*p != '\0' && *p != '"') {
        char c = *p++;
        if (c == '\\') {
            char e = *p++;
            switch (e) {
            case 'n': c = '\n'; break;
            case 't': c = '\t'; break;
            case 'r': c = '\r'; break;
            case '"': c = '"'; break;
            case '\\': c = '\\'; break;
            case '/': c = '/'; break;
            default: c = e; break;
            }
        }
        if (n + 1 < cap) {
            out[n++] = c;
        }
    }
    out[n] = '\0';
    return true;
}

void list_add(ExeList *l, const char *s, int len)
{
    while (len > 0 && isspace(static_cast<unsigned char>(*s))) {
        s++;
        len--;
    }
    while (len > 0 && isspace(static_cast<unsigned char>(s[len - 1]))) {
        len--;
    }
    if (len <= 0 || l->count >= kMaxExes) {
        return;
    }
    int n = len < kExeLen - 1 ? len : kExeLen - 1;
    for (int i = 0; i < n; i++) {
        l->items[l->count][i] =
            static_cast<char>(tolower(static_cast<unsigned char>(s[i])));
    }
    l->items[l->count][n] = '\0';
    l->count++;
}

void parse_list(const char *csv, ExeList *l)
{
    l->count = 0;
    if (csv == nullptr) {
        return;
    }
    const char *start = csv;
    for (const char *p = csv;; p++) {
        if (*p == ',' || *p == ';' || *p == '\0') {
            list_add(l, start, static_cast<int>(p - start));
            if (*p == '\0') {
                break;
            }
            start = p + 1;
        }
    }
}

void set_defaults()
{
    s_cfg.prob_player = 95;
    s_cfg.prob_browser = 80;
    s_cfg.prob_fullscreen = 60;
    parse_list("vlc.exe,potplayermini64.exe,potplayermini.exe,mpc-hc64.exe,mpc-hc.exe,mpv.exe",
               &s_cfg.watch);
    parse_list("chrome.exe,msedge.exe,firefox.exe,iexplore.exe,brave.exe,opera.exe",
               &s_cfg.browser);
}

void parse_config(const char *json)
{
    set_defaults();
    s_cfg.prob_player = clamp_int(cfg_int(json, "prob_player", 95), 0, 100);
    s_cfg.prob_browser = clamp_int(cfg_int(json, "prob_browser", 80), 0, 100);
    s_cfg.prob_fullscreen = clamp_int(cfg_int(json, "prob_fullscreen", 60), 0, 100);

    char buf[256];
    if (cfg_string(json, "watch_exe", buf, sizeof(buf))) {
        parse_list(buf, &s_cfg.watch);
    }
    if (cfg_string(json, "browser_exe", buf, sizeof(buf))) {
        parse_list(buf, &s_cfg.browser);
    }
}

bool in_list(const ExeList *l, const char *exe)
{
    if (exe == nullptr || exe[0] == '\0') {
        return false;
    }
    for (int i = 0; i < l->count; i++) {
        if (strcmp(l->items[i], exe) == 0) {
            return true;
        }
    }
    return false;
}

int plugin_init(const plugin_host_api *host, const char *config_json)
{
    if (host == nullptr || host->api_version != PLUGIN_API_VERSION) {
        return 1;
    }
    g_host = host;
    parse_config(config_json);
    return 0;
}

void plugin_shutdown()
{
    g_host = nullptr;
}

int plugin_enable()
{
    s_enabled = true;
    return 0;
}

void plugin_disable()
{
    s_enabled = false;
}

void plugin_on_analyze(uint64_t now_ms)
{
    (void)now_ms;
    if (!s_enabled || g_host == nullptr || g_host->is_fullscreen == nullptr) {
        return;
    }
    if (!g_host->is_fullscreen(g_host->ctx)) {
        return;
    }

    plugin_foreground fg;
    memset(&fg, 0, sizeof(fg));
    g_host->get_foreground(g_host->ctx, &fg);

    int prob;
    if (in_list(&s_cfg.watch, fg.exe)) {
        prob = s_cfg.prob_player;
    } else if (in_list(&s_cfg.browser, fg.exe)) {
        prob = s_cfg.prob_browser;
    } else {
        prob = s_cfg.prob_fullscreen;
    }
    if (prob > 0 && g_host->report_probability != nullptr) {
        g_host->report_probability(g_host->ctx, "watching", prob);
    }
}

int plugin_reconfigure(const char *config_json)
{
    parse_config(config_json);
    return 0;
}

const plugin_port_desc s_outputs[] = {
    {"watching", "观影", "前台窗口全屏且属于播放器/浏览器/其它全屏"},
};

const plugin_manifest s_manifest = {
    "全屏观影监控",
    "通过前台窗口是否全屏识别观影：播放器 95 / 浏览器 80 / 其它全屏 60。",
    "M",
    0,
    nullptr,
    1,
    s_outputs,
};

const plugin_api s_api = {
    PLUGIN_API_VERSION,
    "watching",
    "1.1.0",
    0,
    plugin_init,
    plugin_shutdown,
    plugin_enable,
    plugin_disable,
    nullptr,                        /* on_key */
    nullptr,                        /* on_tick */
    plugin_on_analyze,
    plugin_reconfigure,
    &s_manifest,
};

} // namespace

extern "C" __declspec(dllexport) const plugin_api *plugin_get_api(void)
{
    return &s_api;
}
