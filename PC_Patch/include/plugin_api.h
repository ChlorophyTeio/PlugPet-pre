/*
 * plugin_api.h — PC_Monitor 插件 ABI（C 接口，DLL 与宿主共用）
 *
 * 插件分两类（由 config.json 的 monitors / executors 段决定）：
 *   M — 监控型：每隔 analysis_interval_ms 由宿主**并行**调用 on_analyze，
 *       通过 host->report_probability() 报告各模式概率；宿主取最高概率启用
 *       绑定的 R 插件，然后按该 M 的 cooldown_ms 进入冷却（期间 R 继续执行）。
 *   R — 执行型：由选中的模式触发 enable；执行串口命令调控 ESP32。
 *       模式被新行为替换或退出时宿主调用 disable()。
 *
 * 并发模型：不同 M 插件的 on_analyze 在不同线程并行；同一插件的 on_key 与
 * on_analyze/on_tick 由宿主串行化。插件内部通常不需要加锁。
 * set_mode/report_probability 只能在 on_key/on_analyze/on_tick 内调用。
 *
 * 动态配置：宿主若在 exe 同目录找到 <name>_config.json，会用它代替
 * config.json 里的内联 config 传给 init()，并在文件变化时调用 reconfigure()。
 *
 * 一个插件 DLL 只需导出 plugin_get_api()，返回静态 plugin_api 表。
 */
#ifndef PC_PLUGIN_API_H
#define PC_PLUGIN_API_H

#include <stdint.h>

#define PLUGIN_API_VERSION 4u
#define PLUGIN_MAX_PORTS 8

/* 插件端口描述（用于 PC_Assistant 图形化配置/仿真）。
 *   M 插件：outputs 列出它可能 report_probability() 的模式；
 *            物理上仍只有一个“模式输出”口，模式名就是绑定键。
 *   R 插件：inputs 列出它接受绑定的模式名（bindings 的键）。
 * id 必须与 config.json 的 bindings 键完全一致，例如 "typing"。 */
typedef struct plugin_port_desc {
    const char *id;
    const char *label;
    const char *description;
} plugin_port_desc;

/* 插件自描述信息。plugin_api.manifest 指向静态数据，无需释放。 */
typedef struct plugin_manifest {
    const char *display_name;       /* 中文显示名，例如 "活动监控" */
    const char *description;        /* 一句话说明 */
    const char *kind;               /* "M" 监控型 / "R" 执行型 */
    uint32_t input_count;
    const plugin_port_desc *inputs; /* R 专用：接受的模式 */
    uint32_t output_count;
    const plugin_port_desc *outputs;/* M 专用：可能报告的模式 */
} plugin_manifest;

/* 前台窗口信息（get_foreground 输出） */
typedef struct plugin_foreground {
    char exe[128];                  /* 小写 exe 文件名，例如 "chrome.exe"；取不到为空 */
    char title[256];                /* 窗口标题 UTF-8；取不到为空 */
} plugin_foreground;

/* 宿主提供给插件的服务 */
typedef struct plugin_host_api {
    uint32_t api_version;           /* 必须等于 PLUGIN_API_VERSION */

    void *ctx;                      /* 插件上下文（每个插件不同），原样回传 */

    /* 发送一条串口指令（不带换行；宿主负责追加 '\n' 并排队）。
     * 返回 1 = 已入队，0 = 未连接/队列满。线程安全、不阻塞。 */
    int (*send_line)(void *ctx, const char *line);

    /* 串口是否已绑定 ESP32。 */
    int (*is_connected)(void *ctx);

    /* 单调毫秒时钟（用于插件自身计时/tick）。 */
    uint64_t (*now_ms)(void *ctx);

    /* 日志：level 0=info 1=warn 2=error。 */
    void (*log)(void *ctx, int level, const char *message);

    /* M 插件专用：报告当前识别到的模式（mode="" 或 NULL = 无模式）。
     * 旧接口，等价 report_probability(mode, 100)；新插件请用概率接口。
     * 返回 1 = 已接受；R 插件调用会返回 0。 */
    int (*set_mode)(void *ctx, const char *mode);

    /* 取当前前台窗口的 exe/标题（用于浏览/游戏/观影识别）。
     * 返回 1 = 成功取到窗口；0 = 无前台窗口。 */
    int (*get_foreground)(void *ctx, plugin_foreground *out);

    /* 系统空闲时间（键盘+鼠标，毫秒）。 */
    uint32_t (*get_idle_ms)(void *ctx);

    /* M 插件专用：在 on_analyze 里报告某模式的概率（0..100）。
     * 宿主每个分析周期并行调用所有 M 的 on_analyze，聚合后取概率最高者
     * 启用其 bindings 绑定的 R 插件；低概率（< min_probability）忽略。 */
    int (*report_probability)(void *ctx, const char *mode, int probability);

    /* 前台窗口是否全屏（覆盖整个显示器，容差约 2px）。 */
    int (*is_fullscreen)(void *ctx);
} plugin_host_api;

/* 键盘事件（只在 on_key 调用期间有效） */
typedef struct plugin_key_event {
    uint32_t vk;
    uint32_t scan;
    const char *text;               /* UTF-8，可能为空串 */
    int32_t text_len;               /* 字节数 */
    uint32_t shift;
    uint32_t ctrl;
    uint32_t alt;
    uint32_t win;
    uint32_t caps;
} plugin_key_event;

/* 插件实现表 */
typedef struct plugin_api {
    uint32_t api_version;           /* 必须等于 PLUGIN_API_VERSION */
    const char *name;               /* 简短名字，例如 "activity" / "letter_rain" */
    const char *version;            /* 例如 "1.0.0" */

    /* >0 时宿主按该周期调用 on_tick；0 = 不需要 tick。 */
    uint32_t tick_interval_ms;

    /* 加载后调用一次。config_json 是 config.json 中该插件的
     * "config" 对象原文（没有则为 "{}"）。返回 0 = 成功。 */
    int (*init)(const plugin_host_api *host, const char *config_json);
    void (*shutdown)(void);

    /* 启用/停用。M 插件在加载后立即 enable；R 插件由模式绑定触发。
     * enable 返回 0 = 成功。disable 应撤销插件在设备上的残留效果。 */
    int (*enable)(void);
    void (*disable)(void);

    /* 事件（可为 NULL）。 */
    void (*on_key)(const plugin_key_event *ev);
    void (*on_tick)(uint64_t now_ms);

    /* M 专用（可为 NULL）：每隔 analysis_interval_ms 由宿主在独立线程里
     * 并行调用；插件在此调用 report_probability() 报告各模式概率。
     * 与 on_key 由宿主按插件串行化，插件内部通常无需加锁。 */
    void (*on_analyze)(uint64_t now_ms);

    /* 动态配置（可为 NULL）：宿主发现 <name>_config.json 变化时调用，
     * 传入新文件内容；插件重新解析即可，不应重建串口/设备状态。 */
    int (*reconfigure)(const char *config_json);

    /* 自描述信息（可为 NULL，旧插件兼容）。PC_Assistant 用它绘制
     * M/R 节点、输入/输出端口，并决定仿真时使用的模式。 */
    const plugin_manifest *manifest;
} plugin_api;

#ifdef __cplusplus
extern "C" {
#endif

/* 插件 DLL 必须导出该函数（宿主用 GetProcAddress 查找）。 */
const plugin_api *plugin_get_api(void);

#ifdef __cplusplus
}
#endif

#endif /* PC_PLUGIN_API_H */
