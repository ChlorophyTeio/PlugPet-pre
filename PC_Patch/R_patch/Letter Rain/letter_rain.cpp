/*
 * Letter Rain — PC_Monitor 插件：把键盘输入的字母/数字变成 ESP32 屏幕上的下落标签。
 *
 * 设备端只需执行 ml 指令：
 *   ml:c,<slot>,label,(x=..,y=..,text=..,font=..,color=..),(line,0,320,ms,delay,path),lv,none
 *   ml:k,<slot>
 * 插件负责生成/计时/销毁，PC_Monitor 只做插件宿主与串口转发。
 *
 * 设计目标：常驻、固定内存（无堆分配）、on_key 极短、on_tick 只做到期检查。
 */
#include "plugin_api.h"

#include <windows.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace {

constexpr int kMaxSlots = 32;       /* 与固件 SYS_ML_MAX 一致 */
constexpr int kCmdMax = 192;

struct Config {
    int slot_count;
    int fall_min_ms;
    int fall_max_ms;
    int fall_distance;
    int margin_ms;
    int layer;
};

struct DropSlot {
    bool active;
    uint64_t destroy_at;
};

Config s_cfg;
DropSlot s_drops[kMaxSlots];
const plugin_host_api *g_host = nullptr;
CRITICAL_SECTION s_lock;
bool s_lock_ready = false;
bool s_enabled = false;
uint32_t s_rng = 0x9E3779B9u;

/* ---------- 小工具 ---------- */

uint32_t next_random()
{
    uint32_t x = s_rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    s_rng = x;
    return x;
}

void set_defaults()
{
    s_cfg.slot_count = kMaxSlots;
    s_cfg.fall_min_ms = 1800;
    s_cfg.fall_max_ms = 3200;
    s_cfg.fall_distance = 320;
    s_cfg.margin_ms = 120;
    s_cfg.layer = 1;
}

/* 只解析扁平的 "key": <int>，足够读取插件配置；找不到就用默认值。 */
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
    if (end == p) {
        return def;
    }
    return static_cast<int>(v);
}

int clamp_int(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

void parse_config(const char *json)
{
    set_defaults();
    s_cfg.slot_count = clamp_int(cfg_int(json, "slot_count", kMaxSlots),
                                 1, kMaxSlots);
    s_cfg.fall_min_ms = clamp_int(cfg_int(json, "fall_min_ms", 1800),
                                  200, 60000);
    s_cfg.fall_max_ms = clamp_int(cfg_int(json, "fall_max_ms", 3200),
                                  s_cfg.fall_min_ms, 60000);
    s_cfg.fall_distance = clamp_int(cfg_int(json, "fall_distance", 320),
                                    1, 2000);
    s_cfg.margin_ms = clamp_int(cfg_int(json, "margin_ms", 120), 0, 5000);
    s_cfg.layer = clamp_int(cfg_int(json, "layer", 1), 0, 1);
}

void reset_slots_locked()
{
    for (int i = 0; i < kMaxSlots; i++) {
        s_drops[i].active = false;
        s_drops[i].destroy_at = 0;
    }
}

int find_slot_locked(uint64_t now)
{
    (void)now;
    int slot = -1;
    uint64_t earliest = UINT64_MAX;
    for (int i = 0; i < s_cfg.slot_count; i++) {
        if (!s_drops[i].active) {
            return i;
        }
        if (s_drops[i].destroy_at <= earliest) {
            earliest = s_drops[i].destroy_at;
            slot = i;
        }
    }
    return slot;                    /* 全忙：复用最早到期的标号（ml:c 即修改） */
}

void send_locked_letter(char letter, uint64_t now)
{
    static const uint32_t colors[] = {
        0x4AA3FFu, 0xFFB300u, 0x7CFF6Bu, 0xFF5E7Eu, 0xE8E8E8u, 0xB98CFFu,
    };
    static const int fonts[] = { 20, 24, 28, 32 };
    static const char *paths[] = { "linear", "ease_in", "ease_out" };

    int slot = find_slot_locked(now);
    if (slot < 0) {
        return;
    }

    int x = 4 + static_cast<int>(next_random() % 208u);
    int y = -48 + static_cast<int>(next_random() % 32u);
    int span = s_cfg.fall_max_ms - s_cfg.fall_min_ms;
    int fall_ms = s_cfg.fall_min_ms +
                  (span > 0 ? static_cast<int>(next_random() %
                                               static_cast<uint32_t>(span + 1))
                            : 0);
    int delay_ms = static_cast<int>(next_random() % 180u);
    uint32_t color = colors[next_random() % (sizeof(colors) / sizeof(colors[0]))];
    int font = fonts[next_random() % (sizeof(fonts) / sizeof(fonts[0]))];
    const char *path = paths[next_random() % (sizeof(paths) / sizeof(paths[0]))];

    char cmd[kCmdMax];
    snprintf(cmd, sizeof(cmd),
             "ml:c,%d,label,(x=%d,y=%d,text=%c,font=%d,color=%06X),"
             "(line,0,%d,%d,%d,%s),%d,none",
             slot, x, y, letter, font, static_cast<unsigned>(color),
             s_cfg.fall_distance, fall_ms, delay_ms, path, s_cfg.layer);

    if (g_host != nullptr && g_host->send_line(g_host->ctx, cmd)) {
        s_drops[slot].active = true;
        s_drops[slot].destroy_at =
            now + static_cast<uint64_t>(delay_ms + fall_ms + s_cfg.margin_ms);
    }
}

void kill_expired(uint64_t now)
{
    char cmd[32];
    for (int i = 0; i < s_cfg.slot_count; i++) {
        if (!s_drops[i].active || now < s_drops[i].destroy_at) {
            continue;
        }
        snprintf(cmd, sizeof(cmd), "ml:k,%d", i);
        if (g_host != nullptr && g_host->send_line(g_host->ctx, cmd)) {
            s_drops[i].active = false;
        }
        /* 发送失败（未连接/队列满）时保持 active，下个 tick 重试 */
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
    if (!s_lock_ready) {
        InitializeCriticalSection(&s_lock);
        s_lock_ready = true;
    }
    EnterCriticalSection(&s_lock);
    s_enabled = false;
    reset_slots_locked();
    LeaveCriticalSection(&s_lock);
    return 0;
}

void plugin_shutdown()
{
    if (s_lock_ready) {
        EnterCriticalSection(&s_lock);
        s_enabled = false;
        reset_slots_locked();
        LeaveCriticalSection(&s_lock);
        DeleteCriticalSection(&s_lock);
        s_lock_ready = false;
    }
    g_host = nullptr;
}

int plugin_enable()
{
    if (!s_lock_ready || g_host == nullptr) {
        return 1;
    }
    uint64_t now = g_host->now_ms(g_host->ctx);
    EnterCriticalSection(&s_lock);
    reset_slots_locked();
    s_rng = static_cast<uint32_t>(now) | 1u;
    if (s_rng == 0) {
        s_rng = 1;
    }
    s_enabled = true;
    LeaveCriticalSection(&s_lock);
    return 0;
}

void plugin_disable()
{
    if (!s_lock_ready) {
        return;
    }

    /* 先收集本插件仍存活的标号，再逐个 ml:k，避免误删其他插件的组件 */
    int alive[kMaxSlots];
    int n = 0;
    EnterCriticalSection(&s_lock);
    s_enabled = false;
    for (int i = 0; i < s_cfg.slot_count; i++) {
        if (s_drops[i].active) {
            alive[n++] = i;
        }
    }
    reset_slots_locked();
    LeaveCriticalSection(&s_lock);

    if (g_host != nullptr && g_host->is_connected(g_host->ctx)) {
        char cmd[32];
        for (int i = 0; i < n; i++) {
            snprintf(cmd, sizeof(cmd), "ml:k,%d", alive[i]);
            g_host->send_line(g_host->ctx, cmd);
        }
    }
}

void plugin_on_key(const plugin_key_event *ev)
{
    if (ev == nullptr || !s_enabled || !s_lock_ready) {
        return;
    }
    if (ev->text_len != 1 || ev->text == nullptr) {
        return;
    }
    char c = ev->text[0];
    if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
          (c >= '0' && c <= '9'))) {
        return;
    }
    uint64_t now = g_host->now_ms(g_host->ctx);
    EnterCriticalSection(&s_lock);
    if (s_enabled) {
        send_locked_letter(c, now);
    }
    LeaveCriticalSection(&s_lock);
}

void plugin_on_tick(uint64_t now_ms)
{
    if (!s_enabled || !s_lock_ready) {
        return;
    }
    EnterCriticalSection(&s_lock);
    if (s_enabled) {
        kill_expired(now_ms);
    }
    LeaveCriticalSection(&s_lock);
}

int plugin_reconfigure(const char *config_json)
{
    parse_config(config_json);
    return 0;
}

const plugin_port_desc s_inputs[] = {
    {"typing", "打字", "键盘打字时生成下落字母"},
};

const plugin_manifest s_manifest = {
    "字母雨",
    "打字时通过 ml 动态组件生成下落字母；支持鼠标/键盘事件仿真。",
    "R",
    1,
    s_inputs,
    0,
    nullptr,
};

const plugin_api s_api = {
    PLUGIN_API_VERSION,
    "letter_rain",
    "1.2.0",
    50,                             /* 20Hz：只做到期检查，足够且省 CPU */
    plugin_init,
    plugin_shutdown,
    plugin_enable,
    plugin_disable,
    plugin_on_key,
    plugin_on_tick,
    nullptr,                        /* on_analyze：R 插件不用 */
    plugin_reconfigure,
    &s_manifest,
};

} // namespace

extern "C" __declspec(dllexport) const plugin_api *plugin_get_api(void)
{
    return &s_api;
}
