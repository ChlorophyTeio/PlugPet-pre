/*
 * app/moncfg.h -- 监控助手配置（PC_Monitor config.json / M-R 插件元数据 / 仿真）
 *
 * 读取 <exe目录>\PC_Monitor\config.json 及其插件目录下的 DLL / 独立配置；
 * 通过 plugin_api v4 的 manifest 获取 M 输出模式与 R 输入模式，供图形化
 * 节点编辑器绘制和连线；同时提供不依赖设备的插件仿真。
 */
#ifndef PC_ASSISTANT_MONCFG_H
#define PC_ASSISTANT_MONCFG_H

#include <stddef.h>
#include <stdint.h>
#include <wchar.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MONCFG_MAX_MONITORS 16
#define MONCFG_MAX_EXECUTORS 16
#define MONCFG_MAX_BINDINGS 64
#define MONCFG_MAX_PORTS 16
#define MONCFG_MAX_ACTIONS 16
#define MONCFG_NAME_MAX 64
#define MONCFG_DLL_MAX 300
#define MONCFG_PATH_MAX 600
#define MONCFG_CFG_MAX 2048
#define MONCFG_DESC_MAX 200
#define MONCFG_MODE_MAX 40
#define MONCFG_LABEL_MAX 64
#define MONCFG_ERROR_MAX 512

typedef struct moncfg_port {
        char id[MONCFG_MODE_MAX];
        char label[MONCFG_LABEL_MAX];
        char description[MONCFG_DESC_MAX];
} moncfg_port;

enum {
        MONCFG_ACT_SERIAL = 0,   /* 直接发送 ESP32 串口指令 */
        MONCFG_ACT_DELAY = 1,    /* 等待 ms */
        MONCFG_ACT_WAIT_SERIAL = 2, /* 等待串口返回匹配文本 */
        MONCFG_ACT_LOG = 3,      /* 只写运行日志 */
};

typedef struct moncfg_action {
        int type;
        int value;               /* delay ms / wait timeout ms */
        char text[256];          /* serial cmd / match / log text */
} moncfg_action;

typedef struct moncfg_plugin {
        char name[MONCFG_NAME_MAX];          /* config.json 里的 name */
        char dll[MONCFG_DLL_MAX];            /* config.json 里的相对 dll */
        char dll_path[MONCFG_PATH_MAX];      /* UTF-8 绝对路径（界面显示） */
        wchar_t dll_path_w[512];             /* 绝对路径（LoadLibraryW） */
        char display_name[MONCFG_LABEL_MAX]; /* manifest.display_name，失败时=name */
        char description[MONCFG_DESC_MAX];
        char version[32];
        char kind;                           /* 'M' / 'R' */
        int enabled;
        int persist;                         /* M 专用：分析失败时沿用上次 R */
        int cooldown_ms;                     /* M 专用 */
        char inline_config[MONCFG_CFG_MAX];  /* config.json 里的 config 原文 */
        char config_json[MONCFG_CFG_MAX];    /* 实际传给 init 的配置（独立文件优先） */
        char config_path[MONCFG_PATH_MAX];   /* <name>_config.json（UTF-8），没有则为空 */
        wchar_t config_path_w[512];
        int api_ready;                       /* ABI 和角色检查结果 */
        uint32_t tick_interval_ms;
        int can_reconfigure;
        char config_error[MONCFG_DESC_MAX];
        char metadata_error[MONCFG_DESC_MAX];
        int input_count;
        moncfg_port inputs[MONCFG_MAX_PORTS];
        int output_count;
        moncfg_port outputs[MONCFG_MAX_PORTS];
        /* M 专用：一个 M 最多连接一个 R（图形化编辑时维护）。 */
        char link_mode[MONCFG_MODE_MAX];
        char link_exec[MONCFG_NAME_MAX];
        /* M 专用：M 触发后、启用 R 之前执行的行为指令。 */
        int action_count;
        moncfg_action actions[MONCFG_MAX_ACTIONS];
        int has_position;
        float x, y;                          /* 画布坐标，由界面维护 */
        void *dll_handle;                    /* HMODULE，仅供 moncfg 内部使用 */
} moncfg_plugin;

typedef struct moncfg_binding {
        char mode[MONCFG_MODE_MAX];
        char exec[MONCFG_NAME_MAX];
} moncfg_binding;

typedef struct moncfg {
        wchar_t exe_dir[512];
        wchar_t dir[512];                    /* <exe目录>\PC_Monitor */
        wchar_t config_path[512];
        char config_path_u8[MONCFG_PATH_MAX];
        int version;
        int analysis_interval_ms;
        int min_probability;
        int monitor_count;
        moncfg_plugin monitors[MONCFG_MAX_MONITORS];
        int executor_count;
        moncfg_plugin executors[MONCFG_MAX_EXECUTORS];
        int binding_count;
        moncfg_binding bindings[MONCFG_MAX_BINDINGS];
        char error[MONCFG_ERROR_MAX];
} moncfg;

/* 初始化：记录 exe 目录并推导 PC_Monitor 路径。 */
void moncfg_init(moncfg *cfg, const wchar_t *exe_dir);

/* 重新读取 config.json、插件独立配置、DLL manifest。成功返回 1。 */
int moncfg_load(moncfg *cfg);

/* 释放 DLL 引用（界面关闭/重载前调用）。 */
void moncfg_free(moncfg *cfg);

/* 写回 config.json（保留 known 字段与内联 config 原文）。成功返回 1。 */
int moncfg_save(moncfg *cfg);

/* M→R 图形化连接：一个 M 最多一个 link；R 可被多个 M 连接。
 * moncfg_rebuild_bindings() 会按所有 M link + always 重建 config bindings。
 * moncfg_infer_links() 在读取 config 后推断每个 M 的连接。 */
int moncfg_link_monitor(moncfg *cfg, const char *monitor, const char *mode,
                        const char *exec);
int moncfg_unlink_monitor(moncfg *cfg, const char *monitor);
int moncfg_unlink_input(moncfg *cfg, const char *mode, const char *exec);
void moncfg_rebuild_bindings(moncfg *cfg);
void moncfg_infer_links(moncfg *cfg);

/* 箭头（M→R）行为指令编辑。 */
int moncfg_add_action(moncfg *cfg, const char *monitor,
                      const moncfg_action *action);
int moncfg_remove_action(moncfg *cfg, const char *monitor, int index);

/* 监控助手实时运行：直接启用一个 M 或 R 插件。
 * 关闭运行日志时调用 monrun_stop()。 */
int monrun_start(moncfg *cfg, char kind, const char *name, char *msg,
                 size_t msg_cap);
void monrun_stop(void);
int monrun_active(void);
void monrun_poll(void);
void monrun_on_key(uint32_t vk, const char *text, int text_len);
const char *monrun_log(void);

/* 绑定查询/编辑。 */
int moncfg_has_binding(const moncfg *cfg, const char *mode, const char *exec);
int moncfg_add_binding(moncfg *cfg, const char *mode, const char *exec);
int moncfg_remove_binding(moncfg *cfg, const char *mode, const char *exec);
/* 有则删除、无则添加。返回 1=已添加, 0=已删除, -1=失败。 */
int moncfg_toggle_binding(moncfg *cfg, const char *mode, const char *exec);

moncfg_plugin *moncfg_find_monitor(moncfg *cfg, const char *name);
moncfg_plugin *moncfg_find_executor(moncfg *cfg, const char *name);

/* 已知模式的中文短标签（typing/browsing/game/watching/always）。 */
const char *moncfg_mode_label(const char *mode);

typedef enum moncfg_scene {
        MONCFG_SCENE_TYPING,
        MONCFG_SCENE_WATCHING,
        MONCFG_SCENE_BROWSING,
        MONCFG_SCENE_IDLE,
        MONCFG_SCENE_COUNT
} moncfg_scene;

const char *moncfg_scene_name(moncfg_scene scene);

/* kind='M' 分析概率，kind='R' 执行回调，kind=0 联调当前 M/R 绑定。
 * 串口输出由模拟宿主记录。返回 1 成功、0 失败，具体信息写入 out。 */
int moncfg_simulate(moncfg *cfg, char kind, const char *name,
                    moncfg_scene scene, char *out, size_t out_cap);

#ifdef __cplusplus
}
#endif

#endif
