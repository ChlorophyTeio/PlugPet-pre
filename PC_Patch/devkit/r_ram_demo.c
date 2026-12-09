#include "plugin_api.h"

static const plugin_host_api *host;
static int queried;

static int init(const plugin_host_api *api, const char *config_json)
{
    (void)config_json;
    if (api->api_version != PLUGIN_API_VERSION || !api->log ||
        !api->send_line || !api->is_connected) return 1;
    host = api;
    return 0;
}

static int enable(void)
{
    queried = 0;
    return 0;
}

static void tick(uint64_t now_ms)
{
    (void)now_ms;
    if (queried || !host->is_connected(host->ctx)) return;
    queried = 1;
    if (host->send_line(host->ctx, "cn:ram")) {
        host->log(host->ctx, 0, "已请求设备内存状态");
    } else {
        host->log(host->ctx, 1, "请求设备内存状态失败");
    }
}

static const plugin_port_desc inputs[] = {
    {"demo_fullscreen", "全屏示例", "激活时查询一次设备内存"}
};

static const plugin_manifest manifest = {
    .display_name = "内存查询示例",
    .description = "启用并连接后发送一次 cn:ram",
    .kind = "R",
    .input_count = sizeof(inputs) / sizeof(inputs[0]),
    .inputs = inputs
};

static const plugin_api api = {
    .api_version = PLUGIN_API_VERSION,
    .name = "ram_demo",
    .version = "1.0.0",
    .tick_interval_ms = 100,
    .init = init,
    .enable = enable,
    .on_tick = tick,
    .manifest = &manifest
};

const plugin_api *plugin_get_api(void)
{
    return &api;
}
