/*
 * Coin Rain — R 型（执行）插件：金币字母雨
 *
 * 启用后不需要键盘输入，按 spawn_interval_ms 持续生成：
 *   - 金色圆形背景（button：w=h=size，radius=size/2，bg=FFD700）
 *   - 白色、统一字号的随机字母（font 固定）
 *   - 从屏幕上方随机 x 落下
 *   - 每颗金币的 lv 图层随机 0/1
 * 到期由插件发送 ml:k 显式销毁；disable 时清理自己仍存活的槽位。
 *
 * 动态配置：支持 coin_rain_config.json 热更新。
 */
#include "plugin_api.h"

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace {

constexpr int kMaxSlots = 32;
constexpr int kCmdMax = 256;

struct Config {
    int slot_count;
    int spawn_interval_ms;
    int fall_min_ms;
    int fall_max_ms;
    int fall_distance;
    int size;
    int font;
    int margin_ms;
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
uint64_t s_next_spawn = 0;

int clamp_int(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

uint32_t next_random()
{
    uint32_t x = s_rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    s_rng = x;
    return x;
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

void set_defaults()
{
    s_cfg.slot_count = 16;          /* 屏幕卡顿时的首要调节项 */
    s_cfg.spawn_interval_ms = 500;
    s_cfg.fall_min_ms = 2200;
    s_cfg.fall_max_ms = 3600;
    s_cfg.fall_distance = 320;
    s_cfg.size = 42;
    s_cfg.font = 24;
    s_cfg.margin_ms = 120;
}

void parse_config(const char *json)
{
    set_defaults();
    s_cfg.slot_count = clamp_int(cfg_int(json, "slot_count", 16),
                                 1, kMaxSlots);
    s_cfg.spawn_interval_ms = clamp_int(cfg_int(json, "spawn_interval_ms", 500),
                                        100, 10000);
    s_cfg.fall_min_ms = clamp_int(cfg_int(json, "fall_min_ms", 2200),
                                  200, 60000);
    s_cfg.fall_max_ms = clamp_int(cfg_int(json, "fall_max_ms", 3600),
                                  s_cfg.fall_min_ms, 60000);
    s_cfg.fall_distance = clamp_int(cfg_int(json, "fall_distance", 320),
                                    1, 2000);
    s_cfg.size = clamp_int(cfg_int(json, "size", 42), 16, 120);
    s_cfg.font = clamp_int(cfg_int(json, "font", 24), 14, 32);
    s_cfg.margin_ms = clamp_int(cfg_int(json, "margin_ms", 120), 0, 5000);
}

void reset_slots_locked()
{
    for (int i = 0; i < kMaxSlots; i++) {
        s_drops[i].active = false;
        s_drops[i].destroy_at = 0;
    }
}

int find_slot_locked()
{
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
    return slot;
}

void spawn_coin_locked(uint64_t now)
{
    int slot = find_slot_locked();
    if (slot < 0) {
        return;
    }

    int size = s_cfg.size;
    int x = 4 + static_cast<int>(next_random() %
                                 static_cast<uint32_t>(240 - size - 8));
    int y = -size - static_cast<int>(next_random() % 48u);
    int span = s_cfg.fall_max_ms - s_cfg.fall_min_ms;
    int fall_ms = s_cfg.fall_min_ms +
                  (span > 0 ? static_cast<int>(next_random() %
                                               static_cast<uint32_t>(span + 1))
                            : 0);
    int lv = static_cast<int>(next_random() & 1u);
    char letter = static_cast<char>('A' + (next_random() % 26u));

    char cmd[kCmdMax];
    snprintf(cmd, sizeof(cmd),
             "ml:c,%d,button,(x=%d,y=%d,w=%d,h=%d,radius=%d,"
             "bg=FFD700,border_w=0,text=%c,font=%d,color=FFFFFF),"
             "(line,0,%d,%d,0,linear),%d,none",
             slot, x, y, size, size, size / 2, letter, s_cfg.font,
             s_cfg.fall_distance, fall_ms, lv);

    if (g_host != nullptr && g_host->send_line(g_host->ctx, cmd)) {
        s_drops[slot].active = true;
        s_drops[slot].destroy_at =
            now + static_cast<uint64_t>(fall_ms + s_cfg.margin_ms);
    }
}

void kill_expired_locked(uint64_t now)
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
    }
}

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
    s_next_spawn = now;
    s_enabled = true;
    LeaveCriticalSection(&s_lock);
    return 0;
}

void plugin_disable()
{
    if (!s_lock_ready) {
        return;
    }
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

void plugin_on_tick(uint64_t now_ms)
{
    if (!s_enabled || !s_lock_ready) {
        return;
    }
    EnterCriticalSection(&s_lock);
    if (s_enabled) {
        /* 补发到期的生成；每 tick 最多 4 颗，避免长时间卡顿后突然爆发 */
        int budget = 4;
        while (now_ms >= s_next_spawn && budget-- > 0) {
            spawn_coin_locked(now_ms);
            s_next_spawn += static_cast<uint64_t>(s_cfg.spawn_interval_ms);
        }
        if (now_ms < s_next_spawn - static_cast<uint64_t>(s_cfg.spawn_interval_ms)) {
            /* 时间被重置（例如测试时钟回退）时重新对齐 */
            s_next_spawn = now_ms;
        }
        kill_expired_locked(now_ms);
    }
    LeaveCriticalSection(&s_lock);
}

int plugin_reconfigure(const char *config_json)
{
    parse_config(config_json);
    return 0;
}

const plugin_port_desc s_inputs[] = {
    {"watching", "观影", "全屏观影时持续生成金币字母雨"},
    {"game", "游戏", "全屏游戏时持续生成金币字母雨"},
};

const plugin_manifest s_manifest = {
    "金币雨",
    "通过 ml 的 button 生成金色圆形字母雨；不需要打字，按 tick 自动生成。",
    "R",
    2,
    s_inputs,
    0,
    nullptr,
};

const plugin_api s_api = {
    PLUGIN_API_VERSION,
    "coin_rain",
    "1.1.0",
    100,                            /* 100ms tick：生成/到期检查 */
    plugin_init,
    plugin_shutdown,
    plugin_enable,
    plugin_disable,
    nullptr,                        /* on_key：不需要打字 */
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
