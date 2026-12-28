#include "plugin_api.h"
#include "response_config.h"

static const plugin_host_api *host;
static response_config config;
static bool active, entered, finished;
static uint64_t last_activity;

static void tick(uint64_t now)
{
    if (!active || !host->is_connected(host->ctx)) return;
    if (!entered) {
        if (!host->send_line(host->ctx, config.command[0])) return;
        entered = true;
        last_activity = now;
    }
    if (!finished && config.command[1][0] && now >= last_activity &&
        now - last_activity >= (uint64_t)config.delay_ms) {
        finished = host->send_line(host->ctx, config.command[1]) != 0;
    }
}

static int enable(void)
{
    active = true;
    entered = finished = false;
    tick(host->now_ms(host->ctx));
    return 0;
}

static void disable(void)
{
    if (active && entered && config.command[2][0] &&
        !host->send_line(host->ctx, config.command[2])) {
        host->log(host->ctx, 1, "response: exit command could not be queued");
    }
    active = false;
}

static int configure(const char *json)
{
    response_config next;
    if (!response_parse(json, &next)) return 1;
    bool restart = active;
    if (restart) disable();
    config = next;
    return restart ? enable() : 0;
}

static int init(const plugin_host_api *api, const char *json)
{
    if (!api || api->api_version != PLUGIN_API_VERSION) return 1;
    host = api;
    return configure(json);
}

static void on_key(const plugin_key_event *event)
{
    (void)event;
    if (!active) return;
    last_activity = host->now_ms(host->ctx);
    if (finished) enable();
}

static const plugin_port_desc inputs[] = {
    {"typing", "打字", "键盘输入"}, {"browsing", "浏览", "浏览网页"},
    {"game", "游戏", "游戏窗口"}, {"watching", "观影", "全屏播放"}
};
static const plugin_manifest manifest = {
    "通用响应", "激活时发送指令，停止输入后可切换动画或界面。", "R",
    4, inputs, 0, NULL
};
static const plugin_api api = {
    PLUGIN_API_VERSION, "response", "1.0.0", 50,
    init, disable, enable, disable, on_key, tick, NULL, configure, &manifest
};

__declspec(dllexport) const plugin_api *plugin_get_api(void)
{
    return &api;
}
