/*
 * Activity Monitor — M 型（监控）插件
 *
 * 宿主每隔 analysis_interval_ms 并行调用 on_analyze；本插件根据
 * 上一个周期内的按键数 + 前台窗口，报告各模式概率：
 *   typing / browsing / game / watching
 * 宿主取概率最高者启用绑定的 R 插件。
 *
 * 动态配置：支持 <name>_config.json（activity_config.json）热更新。
 * 不使用堆分配；on_key 只累加计数，on_analyze 查询一次前台窗口。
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
    int typing_min_keys;
    int typing_window_ms;
    int typing_prob;
    int game_prob;
    int watch_prob;
    int browse_prob;
    ExeList browse;
    ExeList watch;
    ExeList game;
};

constexpr int kKeyRing = 16;

Config s_cfg;
const plugin_host_api *g_host = nullptr;
bool s_enabled = false;
uint64_t s_key_times[kKeyRing];
int s_key_pos = 0;

/* ---------- 配置解析 ---------- */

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
    s_cfg.typing_min_keys = 3;
    s_cfg.typing_window_ms = 5000;
    s_cfg.typing_prob = 88;
    s_cfg.game_prob = 95;
    s_cfg.watch_prob = 40;          /* 专用 Watching 插件会给更高概率 */
    s_cfg.browse_prob = 75;
    parse_list("chrome.exe,msedge.exe,firefox.exe,iexplore.exe,brave.exe,opera.exe",
               &s_cfg.browse);
    parse_list("vlc.exe,potplayermini64.exe,potplayermini.exe,mpc-hc64.exe,mpc-hc.exe,mpv.exe",
               &s_cfg.watch);
    s_cfg.game.count = 0;
}

void parse_config(const char *json)
{
    set_defaults();
    s_cfg.typing_min_keys = clamp_int(cfg_int(json, "typing_min_keys", 3),
                                      1, kKeyRing);
    s_cfg.typing_window_ms = clamp_int(cfg_int(json, "typing_window_ms", 5000),
                                       500, 60000);
    s_cfg.typing_prob = clamp_int(cfg_int(json, "typing_prob", 88), 0, 100);
    s_cfg.game_prob = clamp_int(cfg_int(json, "game_prob", 95), 0, 100);
    s_cfg.watch_prob = clamp_int(cfg_int(json, "watch_prob", 40), 0, 100);
    s_cfg.browse_prob = clamp_int(cfg_int(json, "browse_prob", 75), 0, 100);

    char buf[256];
    if (cfg_string(json, "browse_exe", buf, sizeof(buf))) {
        parse_list(buf, &s_cfg.browse);
    }
    if (cfg_string(json, "watch_exe", buf, sizeof(buf))) {
        parse_list(buf, &s_cfg.watch);
    }
    if (cfg_string(json, "game_exe", buf, sizeof(buf))) {
        parse_list(buf, &s_cfg.game);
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

void report(const char *mode, int prob)
{
    if (prob > 0 && g_host != nullptr && g_host->report_probability != nullptr) {
        g_host->report_probability(g_host->ctx, mode, prob);
    }
}

/* ---------- 插件生命周期 ---------- */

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
    memset(s_key_times, 0, sizeof(s_key_times));
    s_key_pos = 0;
    return 0;
}

void plugin_disable()
{
    s_enabled = false;
}

void plugin_on_key(const plugin_key_event *ev)
{
    if (!s_enabled || ev == nullptr) {
        return;
    }
    bool counted = ev->text_len > 0 || ev->vk == VK_RETURN ||
                   ev->vk == VK_BACK || ev->vk == VK_SPACE;
    if (counted && g_host != nullptr && g_host->now_ms != nullptr) {
        s_key_times[s_key_pos] = g_host->now_ms(g_host->ctx);
        s_key_pos = (s_key_pos + 1) % kKeyRing;
    }
}

void plugin_on_analyze(uint64_t now_ms)
{
    if (!s_enabled) {
        return;
    }

    plugin_foreground fg;
    memset(&fg, 0, sizeof(fg));
    bool have_fg = g_host->get_foreground != nullptr &&
                   g_host->get_foreground(g_host->ctx, &fg) != 0;

    int keys = 0;
    for (int i = 0; i < kKeyRing; i++) {
        uint64_t t = s_key_times[i];
        if (t != 0 && now_ms >= t &&
            now_ms - t <= static_cast<uint64_t>(s_cfg.typing_window_ms)) {
            keys++;
        }
    }

    if (have_fg && in_list(&s_cfg.game, fg.exe)) {
        report("game", s_cfg.game_prob);
    }
    if (keys >= s_cfg.typing_min_keys) {
        int prob = s_cfg.typing_prob + keys;
        report("typing", clamp_int(prob, 0, 100));
    }
    if (have_fg && in_list(&s_cfg.watch, fg.exe)) {
        report("watching", s_cfg.watch_prob);
    }
    if (have_fg && in_list(&s_cfg.browse, fg.exe)) {
        report("browsing", s_cfg.browse_prob);
    }
}

int plugin_reconfigure(const char *config_json)
{
    parse_config(config_json);
    return 0;
}

const plugin_port_desc s_outputs[] = {
    {"typing", "打字", "最近窗口内按键数达到 typing_min_keys"},
    {"browsing", "浏览", "前台窗口属于 browse_exe 列表"},
    {"game", "游戏", "前台窗口属于 game_exe 列表"},
    {"watching", "观影", "前台窗口属于 watch_exe 列表"},
};

const plugin_manifest s_manifest = {
    "活动监控",
    "统计键盘输入与前台窗口，报告 typing/browsing/game/watching 概率。",
    "M",
    0,
    nullptr,
    4,
    s_outputs,
};

const plugin_api s_api = {
    PLUGIN_API_VERSION,
    "activity",
    "1.2.0",
    0,                              /* 不需要快速 tick，分析由宿主周期驱动 */
    plugin_init,
    plugin_shutdown,
    plugin_enable,
    plugin_disable,
    plugin_on_key,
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
