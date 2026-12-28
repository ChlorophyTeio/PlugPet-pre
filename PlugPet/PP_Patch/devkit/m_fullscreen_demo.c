#include "plugin_api.h"

static const plugin_host_api *host;

static int init(const plugin_host_api *api, const char *config_json)
{
    (void)config_json;
    if (api->api_version != PLUGIN_API_VERSION || !api->is_fullscreen ||
        !api->report_probability) return 1;
    host = api;
    return 0;
}

static void analyze(uint64_t now_ms)
{
    (void)now_ms;
    int fullscreen = host->is_fullscreen(host->ctx);
    host->report_probability(host->ctx, "demo_fullscreen", fullscreen ? 85 : 0);
}

static const plugin_port_desc outputs[] = {
    {"demo_fullscreen", "全屏示例", "检测前台窗口是否全屏"}
};

static const plugin_manifest manifest = {
    .display_name = "全屏监控示例",
    .description = "全屏时报告 85% 概率",
    .kind = "M",
    .output_count = sizeof(outputs) / sizeof(outputs[0]),
    .outputs = outputs
};

static const plugin_api api = {
    .api_version = PLUGIN_API_VERSION,
    .name = "fullscreen_demo",
    .version = "1.0.0",
    .init = init,
    .on_analyze = analyze,
    .manifest = &manifest
};

const plugin_api *plugin_get_api(void)
{
    return &api;
}
