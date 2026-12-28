/**
 * ESP32-S3 桌宠 —— SD 配置驱动的 UI / 动画系统
 *
 * 上电读取 /sdcard/config.txt；动画帧/静态图片由 SD 动态加载，LVGL 负责
 * 图片控件与文本框的定位/镜像/播放；改配置后发送 "sr" 热重载，无需重编译。
 *
 * 串口指令（规范见 document/功能指令表.xlsx）：
 *   sa:<index>[,<x>,<y>,<m>,<times>,<stop>,<clean>[,<back>[,<ov>]]]
 *       index  动画索引（[anim:X]）
 *       x,y    本次播放位置；留空用配置默认值
 *       m      镜像：x / y / xy（留空不镜像）
 *       times  播放次数；0 或留空 = 无限循环
 *       stop   播完指定次数后的下一轮在第 N 帧暂停
 *       clean  播完指定次数后的下一轮在第 N 帧清除（优先于 stop）
 *       back   非空（如 b）= 播完后串口返回 "sa:<index> over"
 *       ov     1=保留已有画面并叠加（动画冻结上一帧为背景），0=替换；省略为旧规则
 *   sa:stop    停止动画（非常驻缓存释放，[always] 常驻缓存保留）
 *   sa:list    打印配置索引与缓存状态
 *   pl:<class>,<num>   预加载资源（class = anim|img|ui）
 *   pl:img,<n>,x,y,w,h,m,ov  立即显示静态图片（空位置用配置，w/h=0 用原尺寸）
 *   ul:<class>,<num>   卸载资源；ul:all 卸载全部非常驻资源
 *   clr:ui|anim|img|all  隐藏当前界面/动画/图片，不卸载缓存或动态组件
 *   cn:ram     查询 PSRAM 占用，应答 "bk:ram,<百分比>"
 *   cn:esp     握手，应答 "bk:esp"（兼容旧写法 "cn esp" -> "bk esp"）
 *   cfg:begin / cfg:data / cfg:end  校验并替换 TF 卡上的 config.txt
 *   su:<idx>[,<lv>[,<ov>[,<x>,<y>]]]  显示描述型 UI；lv 0=动图下面（默认），1=动图上面
 *              （省略 lv 时用 [ui:idx] 的 lv=；ov=1 保留已有画面并叠在最前，0=替换）
 *   ef:<0|1>,rtc  开关时钟和信号刷新（兼容旧 rtc=1 的 label）
 *   cn:rtc,<年>,<月>,<日>,<时>,<分>[,<秒>]  设置内部 RTC 时间
 *   sr         重新读取 config.txt
 *
 * 描述型 UI（[ui:X] dir=ui/clock.txt）：
 *   sdcard/ui/<name>.txt 用 [ui]/[rect]/[label]/[image]/[bar]/[arc]/[line]/[button]
 *   段描述控件，格式见 sdcard/ui/clock.txt 顶部注释；由 sys_render 解析并创建。
 *   上电/sr 不创建描述型界面：su:X（或显式 pl:ui / [always]）时才加载，
 *   ul:ui / ul:all 完全删除控件并释放图片缓冲。signal= 可显示时钟和设备
 *   指标；旧 rtc=1 的 label 按 signal=clock 解析，text 用 strftime。
 *
 * LVGL 文件系统：lv_fs_posix_init() 把 S: 映射到 /sdcard/fonts
 *   （访问写 "S:/xxx"；字体策略：不编译中文字库，个别字形用 sdcard/img 图片）。
 *
 * config.txt（INI 风格，路径相对 /sdcard，#/; 开头为注释）：
 *   [system]
 *   bg=000000
 *   mirror=                 ; x / y / xy，留空不镜像（硬件 MADCTL）
 *
 *   [always]
 *   lab=anim:1, anim:2      ; 常驻资源：初始化即加载，ul 不能卸载
 *
 *   [anim:0]                 ; 指令 sa:0
 *   name=idle
 *   dir=anim/neco_idle       ; 帧目录
 *   frames=10
 *   x=48
 *   y=38
 *   w=144
 *   h=163
 *   t=100                    ; ms/frame
 *   frame_ms=30x2,80,30x3    ; 可选逐帧时长；与 frames 一一对应，按时间轴播放
 *
 *   [img:0]                  ; 静态图片（LVGL lv_img）
 *   name=logo
 *   dir=images/logo.espimg   ; 也可写目录，自动找 <dir>/<name>.espimg
 *   x=0
 *   y=0
 *   w=240
 *   h=40
 *
 *   [event]                  ; 用户事件：动作是串口指令列表 [..],[..]
 *   touchLD=[sa:1,6,70,x,2,0,b],[ul:all] ; D=按下
 *   touchLU=                             ; U=抬起（可空）
 *   touchLB=[sa:1,6,70,x,2,0,b],[pl:anim,2]  ; B=D/U back 后
 *   touchLO=[sa:2,70,70,,2,0,b],[ul:n,anim,2] ; O=B 的 back 后
 *   ... touchMU/MD/MB/MO, touchRU/RD/RB/RO, upSD
 *
 *   [ui:0]                   ; 描述型界面（默认隐藏，su:0 显示）
 *   name=clock
 *   dir=ui/clock.txt
 *   lv=0                     ; 0 = 动图下面（默认），1 = 动图上面
 *
 *   [ui:1]                   ; 旧写法（固定文本框）仍兼容，但主配置不再需要
 *   lab=Some text            ; 坐标/尺寸项（x/y/w/h）已从 [ui:X] 移除
 */

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#include <fcntl.h>
#include <stdatomic.h>
#include <stdarg.h>
#include <sys/param.h>
#include "anim_timeline.h"
#include "ff.h"
#include "diskio_sdmmc.h"

#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "driver/gpio.h"
#include "driver/sdmmc_host.h"
#include "driver/spi_master.h"
#include "driver/uart.h"
#include "driver/uart_vfs.h"

#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_image_format.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_commands.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_st7789.h"
#include "esp_lcd_panel_vendor.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_attr.h"
#include "esp_rom_crc.h"
#include "esp_timer.h"
#include "esp_vfs_fat.h"
#include "sdmmc_cmd.h"

#include "lvgl.h"

#include "board_pins.h"
#include "lcd_region.h"
#include "lcd_brightness.h"
#include "network.h"
#include <stdatomic.h>
#include "resource_flash.h"
#include "ram_preview.h"

static const char *TAG = "sys";

/* ============================ 屏幕参数 ============================ */
#define LCD_HOST            SPI2_HOST
#define LCD_H_RES           240
#define LCD_V_RES           240
#define LCD_DRAW_PIXELS     (LCD_H_RES * LCD_V_RES)
#define LCD_DMA_ROWS        16
#define LCD_INVERT_COLOR    1
#define LCD_RGB_ELEMENT_ORDER   LCD_RGB_ELEMENT_ORDER_RGB
#define LCD_X_GAP           0
#define LCD_Y_GAP           0

/* ============================ SD / 串口 ============================ */
#define SD_MOUNT_POINT   "/sdcard"
#define CFG_PATH         SD_MOUNT_POINT "/config.txt"
#define SD_SDIO_FREQ_KHZ 40000
#define SD_SDIO_WIDTH    4

#define UART_INPUT_PORT  UART_NUM_0
#define UART_RX_BUF_SIZE 16384   /* 串口接收缓冲区 */
#define UART_BAUD_RATE   115200

/* ============================ 系统配置 ============================ */
#define SYS_MAX_ANIMS         16
#define SYS_MAX_IMAGES        8
#define SYS_MAX_UIS           8
#define SYS_NAME_MAX          32
#define SYS_DIR_MAX           96
#define SYS_PATH_MAX          160
static void protocol_write(const char *data, size_t len)
{
    network_output(data,len);
    uart_write_bytes(UART_INPUT_PORT,data,len);
}

#define SYS_LINE_MAX          256
#define IMG_HEADER_SIZE       32
#define SYS_CMD_QUEUE_LEN     16
#define SYS_MAX_CACHED_FRAMES 64
#define MIRROR_MODE_COUNT     4   /* bit0=x, bit1=y */
#define SYS_MAX_ALWAYS        32  /* [always] 最多条目数 */
#define IMG_MAX_DATA_SIZE     (4u * 1024 * 1024)
#define SYS_ANIM_CACHE_MAX    (6u * 1024 * 1024)
#define IMAGE_MEMORY_CAPS     (MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)

/* 后台预加载分片：每次只做一小步，保证动画播放不被长时间阻塞 */
#define ANIM_JOB_IO_CHUNK     32768  /* 每步从 SD 读取的字节数 */
#define ANIM_JOB_PREP_ROWS    8      /* 每步最近邻缩放的行数 */
#define ANIM_JOB_PUMP_MS      4      /* 播放中每轮渲染最多占用的 ms */
#define ANIM_JOB_PUMP_IDLE_MS 10     /* 空闲时每轮渲染最多占用的 ms */

/* 用户事件 [event]：U/D/B/O 四阶段 + upSD，每个事件最多动作数/长度 */
#define EVT_MAX_ACTIONS      4
#define EVT_ACTION_LEN       81 /* 80 bytes plus NUL */
#define EVT_COUNT            13
#define EVT_BTN_COUNT        3

/* [event] 索引：L/M/R 各 4 个（U/D/B/O），最后是 upSD */
enum {
    EVT_TOUCH_LU = 0,
    EVT_TOUCH_LD,
    EVT_TOUCH_LB,
    EVT_TOUCH_LO,
    EVT_TOUCH_MU,
    EVT_TOUCH_MD,
    EVT_TOUCH_MB,
    EVT_TOUCH_MO,
    EVT_TOUCH_RU,
    EVT_TOUCH_RD,
    EVT_TOUCH_RB,
    EVT_TOUCH_RO,
    EVT_UPSD,
};
/* D/U 序列阶段：SEQ 期间等待抬起 + D/U 的 back，全部满足后执行 B */
#define EVT_STAGE_IDLE       0
#define EVT_STAGE_SEQ        1
#define EVT_STAGE_B_BACK     2

/* 触摸阈值与采样 */
#define TOUCH_POLL_MS        20
#define TOUCH_ACTIVE_PCT     15
#define TOUCH_RELEASE_PCT     5
#define TOUCH_DEBOUNCE       4     /* 中值滤波后连续 4 次（约 80ms）确认 */
#define TOUCH_MEDIAN         5     /* 5 点中值滤波，去掉单次尖峰噪声 */

typedef struct {
    uint8_t press;
    uint8_t release;
} touch_threshold_t;

#define TOUCH_DEFAULT {TOUCH_ACTIVE_PCT, TOUCH_RELEASE_PCT}
static const touch_threshold_t s_touch_defaults[EVT_BTN_COUNT] = {
    TOUCH_DEFAULT, TOUCH_DEFAULT, TOUCH_DEFAULT,
};
static touch_threshold_t s_touch_thresholds[EVT_BTN_COUNT] = {
    TOUCH_DEFAULT, TOUCH_DEFAULT, TOUCH_DEFAULT,
};
static portMUX_TYPE s_touch_lock = portMUX_INITIALIZER_UNLOCKED;

#define TOUCH_DEFAULT_PINS { TOUCH_GPIO_LEFT, TOUCH_GPIO_MIDDLE, TOUCH_GPIO_RIGHT }
static const int s_default_pins[EVT_BTN_COUNT] = TOUCH_DEFAULT_PINS;
static int s_requested_pins[EVT_BTN_COUNT] = TOUCH_DEFAULT_PINS;

static void touch_set_config(const touch_threshold_t thresholds[EVT_BTN_COUNT], const int *pins)
{
    portENTER_CRITICAL(&s_touch_lock);
    memcpy(s_requested_pins, pins, sizeof(s_requested_pins));
    memcpy(s_touch_thresholds, thresholds, sizeof(s_touch_thresholds));
    portEXIT_CRITICAL(&s_touch_lock);
}

/* 描述型 UI（[ui:X] dir=ui/clock.txt） */
#define SYS_UI_MAX_PARTS      24     /* 单个 UI 最多控件数 */
#define SYS_UI_MAX_POINTS     12     /* [line] 最多点数 */
#define SYS_UI_FMT_MAX        96     /* 时间格式串长度（与 text= 上限一致） */
#define SYS_SIGNAL_WIDGETS    (SYS_UI_MAX_PARTS * SYS_MAX_UIS) /* 覆盖全部界面 */

#define SYS_ML_MAX            32     /* ml: 动态 LVGL 组件槽位数 */
#define SYS_ML_CMD_MAX        384    /* ml: 原始指令最大长度（含括号参数） */
#define SYS_LINE_BUF          512    /* 串口行缓冲（ml 指令较长） */

/* ============================ 数据结构 ============================ */
typedef struct {
    uint8_t *data;      /* .espimg 原始大端 RGB565（= LV_COLOR_16_SWAP 下的 lv_color_t） */
    size_t cap;
    uint16_t w;
    uint16_t h;
    uint8_t bpp;        /* 2 = RGB565，3 = RGB565 + alpha8（.espimg format=1） */
    bool keyed;
} img_buf_t;

static int img_buf_bpp(const img_buf_t *b)
{
    return b->bpp == 3 ? 3 : 2;
}

typedef struct {
    bool valid;
    char name[SYS_NAME_MAX];
    char dir[SYS_DIR_MAX];
    char prefix[SYS_NAME_MAX];
    int frames;
    int start;
    int x, y;                   /* INT_MIN = 居中 */
    int w, h;                   /* 0 = 原始尺寸 */
    int interval_ms;
    uint16_t *frame_ms;         /* 可选，逐帧原时长；与 interval_ms 的平均值互为校验 */
    int frame_ms_count;
    uint32_t frame_ms_total;
    bool frame_ms_invalid;
} anim_cfg_t;

typedef struct {
    bool valid;
    bool visible;
    bool pinned;                /* [always] 常驻，ul 不可卸载 */
    char name[SYS_NAME_MAX];
    char dir[SYS_DIR_MAX];      /* 文件或目录（相对 /sdcard） */
    int x, y;
    int w, h;
    img_buf_t buf;
    lv_obj_t *obj;
    lv_img_dsc_t dsc;
} image_cfg_t;

/* 描述型 UI 的单个控件（[rect]/[label]/[image]/...） */
typedef enum {
    UI_PART_LABEL = 0,
    UI_PART_RECT,
    UI_PART_IMAGE,
    UI_PART_BAR,
    UI_PART_ARC,
    UI_PART_LINE,
    UI_PART_BUTTON,
} ui_part_kind_t;

/* Component bindings use the same U/D ids as the capacitive keys. Never
 * interpret arbitrary text from a UI description as a serial command. */
enum { UI_BIND_NONE, UI_BIND_TOGGLE, UI_BIND_PLAY, UI_BIND_STOP, UI_BIND_SHOW };
typedef struct {
    uint8_t event, action, target;
} ui_binding_t;

static ui_binding_t ui_binding_parse(const char *val)
{
    ui_binding_t bind = {0};
    if (!val[0] || !strchr("014589", val[0]) || val[1] != ',') return bind;
    bind.event = val[0] - '0';
    val += 2;
    if (!strcmp(val, "toggle")) bind.action = UI_BIND_TOGGLE;
    else if (!strcmp(val, "sa:stop")) bind.action = UI_BIND_STOP;
    else if (!strncmp(val, "sa:", 3) || !strncmp(val, "su:", 3)) {
        bool play = val[1] == 'a';
        const char *num = val + 3;
        if (!*num || strlen(num) > 2 || strspn(num, "0123456789") != strlen(num)) return bind;
        int target = atoi(num);
        if (target >= (play ? SYS_MAX_ANIMS : SYS_MAX_UIS)) return bind;
        bind.target = target;
        bind.action = play ? UI_BIND_PLAY : UI_BIND_SHOW;
    }
    return bind;
}

/* 仅真正需要变换的控件才分配，避免每个 ui_part_t 常驻数十字节内部 RAM。 */
typedef struct {
    lv_obj_t *source;           /* 隐藏的原控件（快照来源） */
    uint16_t rotate;            /* 顺时针角度 0..359 */
    uint8_t mirror;             /* bit0 左右翻转，bit1 上下翻转 */
    lv_coord_t pivot_x;         /* 相对父容器，名义图层框中心 */
    lv_coord_t pivot_y;
    uint8_t *pixels;            /* 变换输出 TRUE_COLOR_ALPHA，PSRAM */
    uint32_t size;
    lv_img_dsc_t dsc;
} ui_view_t;

typedef struct {
    ui_binding_t binding;
    ui_part_kind_t kind;
    lv_obj_t *obj;              /* 控件本身（image 的像素缓冲另存） */
    ui_view_t *view;            /* 有变换时保存快照源、像素与描述符 */
    uint8_t signal;             /* 绑定设备信号；0 = 静态控件 */
    char fmt[SYS_UI_FMT_MAX];
    img_buf_t buf;              /* [image] PSRAM 像素 */
    lv_img_dsc_t dsc;
    lv_point_t points[SYS_UI_MAX_POINTS];   /* [line] lv_line 直接引用该数组 */
} ui_part_t;

/* [event] 单个事件的串口动作列表（字符串在 sys_render 里执行） */
typedef struct {
    int count;
    char actions[EVT_MAX_ACTIONS][EVT_ACTION_LEN];
} event_cfg_t;

typedef struct {
    bool valid;
    bool pinned;                /* [always] 常驻，ul 不可卸载 */
    char name[SYS_NAME_MAX];
    char lab[64];               /* 旧写法：固定文本 */
    char dir[SYS_DIR_MAX];      /* 描述文件（相对 /sdcard）；空 = 旧 lab 模式 */
    bool from_file;
    int lv;                     /* 图层：0 = 动图下面（默认），1 = 动图上面 */
    lv_obj_t *obj;              /* label（旧）或 容器（描述型，整屏） */
    int part_count;
    ui_part_t parts[SYS_UI_MAX_PARTS];
} ui_cfg_t;

/*
 * ml: 动态 LVGL 组件（完全由上位机创建/修改/销毁）。
 * 每个槽位持有一个由描述型 UI 解析器创建的控件；mov 用渲染循环自己推进
 * translate（不依赖 lv_anim/lv_timer_handler），ak 到期自动销毁。
 */
// Optional state owned by the rectangle. Its LVGL children are deleted with it.
typedef struct {
    lv_obj_t *label;
    char rows[4][96];       // outgoing line, then the three visible lines
    char pending[2][96];    // a scroll commits only when all three lines arrive
    int staged, pitch;
    TickType_t started;
    bool moving;
} ml_rows_t;

typedef struct {
    bool used;
    int num;                    /* 上位机标号（0..SYS_ML_MAX-1） */
    lv_obj_t *obj;
    ml_rows_t *rows;
    ui_part_t part;             /* 复用描述型 UI 的缓冲/折线点所有权 */
    int lv;                     /* 0 = 动图下面，1 = 上面 */
    int mov_mode;               /* 0 none, 1 line(dx,dy), 2 to(x,y) */
    int base_x, base_y;         /* 创建时对象坐标（to 的参照） */
    int dx, dy;                 /* line=位移；to=目标-当前 */
    int mov_ms, mov_delay, mov_repeat;
    int path;                   /* 0 linear ... 6 step */
    int ak_mode;                /* 0 none, 1 move, 2 ms */
    int ak_ms;                  /* ak=ms,<n> */
    TickType_t start_tick;      /* 延迟之后开始移动 */
    TickType_t expire_tick;     /* 0 = 不自动销毁 */
    TickType_t born_tick;       /* 槽位占满时淘汰最旧 */
    int last_tx, last_ty;
} ml_comp_t;

/* pl/ul 的资源类型；RES_CLASS_ALL 仅 ul:all 使用 */
typedef enum {
    RES_CLASS_ANIM = 0,
    RES_CLASS_IMG,
    RES_CLASS_UI,
    RES_CLASS_ALL,
} res_class_t;

typedef struct {
    res_class_t cls;
    int num;
} always_item_t;

typedef struct {
    bool loaded;
    uint32_t bg_rgb;            /* 0xRRGGBB */
    bool mirror_x;              /* 屏幕镜像（硬件 MADCTL） */
    bool mirror_y;
    anim_cfg_t anims[SYS_MAX_ANIMS];
    image_cfg_t images[SYS_MAX_IMAGES];
    ui_cfg_t uis[SYS_MAX_UIS];
    int image_count;
    int ui_count;
    int always_count;
    always_item_t always[SYS_MAX_ALWAYS];
    event_cfg_t events[EVT_COUNT];
} sys_cfg_t;

/*
 * 每个 [anim:X] 的独立资源缓存：基础帧（不镜像）+ x/y/xy 三种镜像变体，
 * 短动画缓存整段，长动画缓存首帧，其余按播放顺序读取。
 */
typedef struct {
    bool valid;
    bool pinned;                /* [always] 常驻，不被 ul/LRU 卸载 */
    bool packed;                /* RGB565 全帧 + alpha PackBits，按需解为 RGBA */
    int count;
    int cfg_w, cfg_h;           /* 配置 w/h（资源签名） */
    int cfg_frames;
    int start;
    char dir[SYS_DIR_MAX];
    char prefix[SYS_NAME_MAX];
    uint32_t last_use_ms;       /* LRU 淘汰用 */
    size_t bytes;               /* 本缓存占用的像素字节数 */
    img_buf_t *base;                        /* [count]，不镜像 */
    img_buf_t *mirror[MIRROR_MODE_COUNT];   /* [count]，1=x 2=y 3=xy */
    bool mirror_valid[MIRROR_MODE_COUNT];
    int mirror_count[MIRROR_MODE_COUNT];
    uint16_t packed_w, packed_h;
    uint8_t *packed_rgb;        /* count * packed_w * packed_h * 2 */
    uint8_t **packed_alpha;     /* [count]，每帧独立的 PackBits 透明通道 */
    uint32_t *packed_alpha_size;
} anim_cache_t;

/*
 * 后台预加载任务（pl:anim 使用）：把“读 SD + 校验 + 缩放 + 生成镜像”
 * 拆成多个小步骤，由渲染任务在动画播放的空隙里逐步执行。
 * 只有 sys_render 任务会推进它，因此与缓存结构保持单线程访问。
 */
typedef enum {
    ANIM_JOB_OPEN = 0,      /* 打开当前帧文件 */
    ANIM_JOB_HEADER,        /* 读 32B 头并校验 */
    ANIM_JOB_ALLOC,         /* 分配像素缓冲 */
    ANIM_JOB_PIXELS,        /* 分块读像素 + 增量 CRC */
    ANIM_JOB_PREPARE,       /* 分块最近邻缩放 */
    ANIM_JOB_MIRROR,        /* 逐帧生成 x/y/xy 镜像变体 */
} anim_job_phase_t;

typedef struct {
    bool active;
    anim_job_phase_t phase;
    int idx;                /* 目标 [anim:idx] */
    int count;              /* 帧数 */
    int frame;              /* 当前基础帧 */
    int mirror_mode;        /* 1..3；>= MIRROR_MODE_COUNT 表示完成 */
    int mirror_frame;
    int fd;
    DWORD *raw_clmt;        /* 流式帧的连续簇映射：Word0 长度，之后 len/start 对 */
    bool raw;
    char path[SYS_PATH_MAX + 32];
    img_buf_t *dst;         /* 当前基础帧的目标缓冲 */
    uint8_t hdr[IMG_HEADER_SIZE];
    int hdr_read;
    uint16_t src_w, src_h;
    uint8_t bpp;            /* 2 = RGB565，3 = RGB565+alpha */
    uint32_t pixel_bytes, expected_crc, crc, read_off;
    uint8_t *scale_out;     /* 缩放输出（完成后成为基础帧） */
    int scale_w, scale_h, scale_y;
    size_t added;           /* 基础帧累计字节 */
    size_t mirror_added;    /* 当前镜像模式累计字节 */
    bool room_reserved, streaming, startup, raw_first;
    bool packed, no_pack;   /* 长动画尝试紧凑全缓存；失败后本次配置改走流式 */
    uint64_t playback_cycle; /* 流式预取帧所属的时间轴轮次 */
    int64_t started_us;
    uint32_t open_us, read_us, crc_us, copy_us, lcd_us, bytes_read;
} anim_load_job_t;

typedef enum {
    SYS_CMD_PLAY = 0,
    SYS_CMD_STOP,
    SYS_CMD_CLEAR,          /* clr:ui|anim|img|all：只隐藏画面，不卸载资源 */
    SYS_CMD_RELOAD,
    SYS_CMD_LIST,
    SYS_CMD_PRELOAD,
    SYS_CMD_UNLOAD,
    SYS_CMD_RAM,
    SYS_CMD_SHOW_UI,        /* su:<idx>：显示描述型 UI */
    SYS_CMD_EF,             /* ef:<0|1>,rtc：开关 RTC 刷新 */
    SYS_CMD_RTC_SET,        /* cn:rtc,y,m,d,h,mi,s */
    SYS_CMD_EVENT,          /* 用户事件（触摸 U/D 或 ev: 调试触发） */
    SYS_CMD_CONFIG,
    SYS_CMD_SD_DIAG,
    SYS_CMD_PREVIEW,
    SYS_CMD_ML,             /* ml:c/k,...：动态 LVGL 组件创建/销毁 */
} sys_cmd_type_t;

typedef struct {
    sys_cmd_type_t type;
    int index;
    int x, y;                   /* INT_MIN = 使用配置默认值 */
    int w, h;                   /* 运行时图片尺寸；0 = 原始/配置尺寸 */
    bool mirror_x;
    bool mirror_y;
    bool overlay;               /* 保留上一画面并叠加到最前 */
    bool overlay_set;           /* 显式给出叠加参数；省略时保持旧图层行为 */
    bool show;                  /* pl:img 扩展参数：显示并调整图片，而非仅预载 */
    int times;                  /* 0 = 无限 */
    int stop_frame;             /* >=0：times 播完后的下一轮在该帧暂停 */
    int clean_frame;            /* >=0：times 播完后的下一轮在该帧清除 */
    bool report_back;
    res_class_t res_cls;        /* pl/ul */
    int res_num;                /* pl/ul，-1 = 全部 */
    bool ef_on;                 /* ef:<0|1>,rtc */
    int rtc[6];                 /* cn:rtc 年/月/日/时/分/秒 */
    bool lv_set;                /* su:<idx>[,<lv>] 是否显式给图层 */
    int lv;                     /* 0 = 动图下面，1 = 上面 */
    bool res_inverse;           /* ul:n,<class>,<num>：反选卸载 */
    int event_id;               /* [event] 索引 0..EVT_COUNT-1 */
    uint8_t clear_mask;         /* SYS_CMD_CLEAR：要隐藏的画面层 */
    char ml_raw[SYS_ML_CMD_MAX];/* ml: 原始指令（在 sys_render 里解析/建控件） */
} sys_cmd_t;

#define CLEAR_MASK_ANIM 0x01u
#define CLEAR_MASK_IMG  0x02u
#define CLEAR_MASK_UI   0x04u

/* ============================ 运行时状态 ============================ */
static esp_lcd_panel_handle_t s_lcd_panel;
static SemaphoreHandle_t s_lcd_done_sem;
static uint16_t *s_lcd_dma, *s_lcd_alt;
static esp_lcd_panel_io_handle_t lcd_io;
static unsigned lcd_pending;
static atomic_bool lcd_streaming = true;
static atomic_uint lcd_windows;
static lv_area_t dirty_area;
static atomic_uint lcd_frames, lcd_pixels, lcd_last_us, lcd_errors;
static uint16_t *s_lcd_fb;          /* LVGL 输出缓冲（面板大端字节序） */

static sdmmc_card_t *s_sd_card;
static bool s_sd_mounted;
static SemaphoreHandle_t s_sd_mutex;

static QueueHandle_t s_cmd_queue;
static sys_cfg_t s_cfg;

static lv_img_dsc_t s_frame_dsc[SYS_MAX_CACHED_FRAMES];  /* 当前播放动画的描述符 */
static int s_anim_frame_count;
/*
 * Slot zero stays in anim_cache_t.base[0]. Slots 1 and 2 are ping-pong
 * buffers for the next streamed frame, so decoding never overwrites the
 * pixels currently passed to LVGL. Only the render task owns these buffers.
 */
static struct {
    img_buf_t buf[3];
    size_t reserved[3];
    int mode, visible, ready, ready_slot;
    uint64_t ready_cycle;
} s_stream;
/* 紧凑全帧缓存的下一帧由渲染核心的低优先级任务预解码，与 SPI 刷屏重叠。 */
typedef struct {
    const anim_cache_t *cache;
    img_buf_t *dst;
    int frame, mode;
    uint64_t cycle;
} anim_pdecode_req_t;
static anim_pdecode_req_t s_pdecode_req;
static TaskHandle_t s_pdecode_task;
static volatile int s_pdecode_state; /* 0 空闲，1 解码中，2 成功，3 失败 */
/* Built once per playback: per-frame start cluster and exact file size. */
static struct {
    int anim, count;
    uint32_t *first, *size;
    FATFS *fs;
} s_stream_index;
static anim_cache_t s_anim_cache[SYS_MAX_ANIMS];         /* 每个动画独立的 PSRAM 缓存 */
static bool s_anim_no_pack[SYS_MAX_ANIMS];
static size_t s_anim_cache_bytes;                        /* 所有动画缓存占用（像素字节） */
static anim_load_job_t s_anim_job;                       /* 后台预加载任务（一次一个） */

static ml_comp_t s_ml_comps[SYS_ML_MAX];
static ui_cfg_t s_ml_build;     /* ml:c 临时构建区（避免大结构占任务栈） */

static int s_cur_anim = -1;
static int s_cur_frame;
static bool s_anim_active;
static uint64_t s_anim_started_us;

static int s_play_times;
static int s_play_cycles;
static int s_play_stop_frame;       /* -1 = 不暂停 */
static int s_play_clean_frame;      /* -1 = 不清理 */
static bool s_play_back;
static bool s_play_reported;

static bool s_uart_ready;

/* LVGL */
static lv_disp_t *s_lv_disp;
static lv_obj_t *s_anim_img;        /* 当前动画的 lv_img 控件 */
/* 叠加动画时冻结上一帧为整屏背景；仅按需分配 PSRAM。 */
static uint16_t *s_overlay_pixels;
static lv_img_dsc_t s_overlay_dsc;
static lv_obj_t *s_overlay_img;
static bool s_overlay_captured;
static bool s_ui_dirty;
static lv_obj_t *s_splash, *s_splash_logo, *s_splash_progress;
static uint32_t s_splash_start, s_splash_last;
static unsigned s_splash_max_gap;
static sys_cmd_t s_boot_play;
static bool s_boot_anim_pending;
static int64_t s_app_start_us;
static unsigned s_boot_logo_ms, s_boot_play_ms, s_boot_load_ms, s_boot_read_ms;
static DMA_ATTR uint8_t s_anim_read_buf[ANIM_JOB_IO_CHUNK]
    __attribute__((aligned(64)));

/* One outstanding read. Only the render task owns the file, cache and LVGL.
 * The worker borrows the fd and destination until it signals completion. */
typedef struct {
    int fd;
    uint8_t *dst;
    size_t size;
    ssize_t result;
    uint32_t elapsed_us;
} anim_read_t;

static anim_read_t s_read;
static TaskHandle_t s_reader;
static SemaphoreHandle_t s_read_done;
static StaticSemaphore_t s_read_done_storage;
static bool s_read_pending;
static uint8_t *s_boot_dma;
#define BOOT_DMA_SIZE (32 * 1024)

static esp_timer_handle_t s_lv_tick_timer;

/* 信号绑定：时钟按 strftime，设备指标按模板刷新文本或百分比控件。 */
typedef struct {
    lv_obj_t *obj;
    uint8_t kind;
    uint8_t signal;
    char fmt[SYS_UI_FMT_MAX];
} ui_signal_widget_t;

enum {
    UI_SIGNAL_NONE = 0,
    UI_SIGNAL_CLOCK,
    UI_SIGNAL_CPU,
    UI_SIGNAL_RAM,
    UI_SIGNAL_PSRAM,
    UI_SIGNAL_FLASH,
    UI_SIGNAL_WIFI,
};

/* [event] U/D/B/O 状态：每个按键独立。
 * B 只有在“已抬起 + D 的 back 完成 + U 的 back 完成”后才执行。 */
typedef struct {
    bool pressed;
    bool released;              /* 本轮已收到 U */
    bool d_wait_back;           /* D 的 sa 带 back，尚未收到 over */
    int d_anim;
    bool u_wait_back;           /* U 的 sa 带 back，尚未收到 over */
    int u_anim;
    int stage;                  /* EVT_STAGE_* */
    int b_anim;                 /* B 等待的 sa over */
} btn_evt_state_t;

static btn_evt_state_t s_btn_state[EVT_BTN_COUNT];

static bool s_rtc_enabled = true;
static atomic_bool render_alive;
static int64_t s_signal_last_sec;
static int64_t s_signal_last_us;
static uint32_t s_signal_idle[2];
static int s_signal_value[UI_SIGNAL_WIFI + 1];
static bool s_signal_cpu_primed;
static int s_signal_flash_percent;
/* 注册表只保存 GUI 指针和小模板；放大到 PSRAM，给内部 RAM 留出 HTTP 栈空间。 */
static ui_signal_widget_t *s_signal_widgets;
static int s_signal_widget_count;

/* 前向声明 */
static bool sd_mount(void);
static bool system_reload(void);
static bool sd_update_recover(void);
static void anim_frame_path(const anim_cfg_t *a, int frame, char *out, size_t out_size);
static void anim_cache_release(int idx);
static void anim_cache_release_all(void);
static anim_cache_t *anim_cache_ensure(int idx);
static void anim_stop_playing(bool hide);
static void anim_packed_decode_wait(void);
static bool anim_packed_decode_submit(const anim_cache_t *c, int frame,
                                      img_buf_t *dst, int mode, uint64_t cycle);
static int anim_packed_decode_poll(void);
static void anim_packed_decode_worker(void *arg);
static void img_buf_release(img_buf_t *b);
static void img_mirror_in_place(img_buf_t *b, bool mirror_x, bool mirror_y);
static bool img_prepare(img_buf_t *b, int w, int h, bool mirror_x, bool mirror_y);
static bool image_show_runtime(const sys_cmd_t *cmd);
static void overlay_hide(void);
static void composition_clear(void);
static bool espimg_load(const char *path, img_buf_t *buf);
static bool ui_part_refresh_view(ui_part_t *part);
static void ui_part_apply_transform(ui_part_t *part, int rotate, int mirror,
                                    int pivot_x, int pivot_y);
static void ui_part_view_release(ui_part_t *part);
static void ui_transforms_refresh(void);
static void ui_refresh(void);
static void ui_debug_stats(void);
static bool image_build_one(int i);
static bool ui_build_one(int i);
static void preload_always(void);
static void handle_sa_fields(char *arg, bool startup);
static void fill_frame_dsc_from(const img_buf_t *frames, int i);
static void event_normalize_cmd(char *cmd);
static void report_ram(bool reply);
static const char *res_class_name(res_class_t cls);
static void send_over(int index);
static void queue_cmd(const sys_cmd_t *cmd);
static void anim_job_abort(bool failed);
static void anim_job_finish_sync(void);
static void anim_tick(void);
static void anim_load_pump(uint32_t budget_ms);
static void sd_reply(const char *msg);
static bool ui_parse_desc_file(int idx);
static void ui_delete_parts(ui_cfg_t *u);
static void ui_signal_registry_rebuild(void);
static void ui_signal_refresh(bool force);
static void ui_signal_tick(void);
static void ui_show_index(int idx, bool lv_set, int lv, int x, int y,
                          bool overlay, bool overlay_set);
static void ui_log_mem(const char *what);
static void lv_fs_selftest(void);
static void event_apply(int ev_id);
static void event_on_back(int anim_idx);
static int touch_input_init(void);
static int event_id_by_key(const char *key);
static void parse_event_actions(const char *val, event_cfg_t *ev);
static void event_normalize_cmd(char *cmd);
static void ml_apply(const char *raw);
static void ml_tick(void);
static void ml_clear_all(void);

/* ============================== 小工具 ============================== */

static char *trim_ws(char *s)
{
    while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') {
        s++;
    }
    size_t len = strlen(s);
    while (len > 0 && (s[len - 1] == ' ' || s[len - 1] == '\t' ||
                       s[len - 1] == '\r' || s[len - 1] == '\n')) {
        s[--len] = '\0';
    }
    return s;
}

static void strip_quotes(char *s)
{
    size_t n = strlen(s);
    if (n >= 2 && ((s[0] == '"' && s[n - 1] == '"') ||
                   (s[0] == '\'' && s[n - 1] == '\''))) {
        s[n - 1] = '\0';
        memmove(s, s + 1, n - 1);
    }
}

static void strip_inline_comment(char *s)
{
    for (char *p = s; *p != '\0'; p++) {
        if ((*p == '#' || *p == ';') &&
            (p == s || p[-1] == ' ' || p[-1] == '\t')) {
            *p = '\0';
            return;
        }
    }
}

static bool parse_long(const char *s, long *out)
{
    if (s == NULL || *s == '\0') {
        return false;
    }
    char *end = NULL;
    errno = 0;
    long v = strtol(s, &end, 0);
    if (end == s || errno == ERANGE) {
        return false;
    }
    while (*end == ' ' || *end == '\t') {
        end++;
    }
    if (*end != '\0') {
        return false;
    }
    *out = v;
    return true;
}

static int parse_int_or(const char *s, int def)
{
    long v;
    return parse_long(s, &v) ? (int)v : def;
}

static bool ascii_ieq(const char *a, const char *b);

/* 逗号分字段；保留空字段（空坐标表示沿用默认位置）。 */
static int split_csv(char *s, char **fields, int max)
{
    int n = 0;
    fields[n++] = trim_ws(s);
    for (char *p = s; *p != '\0' && n < max; p++) {
        if (*p == ',') {
            *p = '\0';
            fields[n++] = trim_ws(p + 1);
        }
    }
    return n;
}

static bool parse_switch(const char *s, bool *out)
{
    if (ascii_ieq(s, "1") || ascii_ieq(s, "on") || ascii_ieq(s, "true") ||
        ascii_ieq(s, "yes") || ascii_ieq(s, "ov") || ascii_ieq(s, "overlay")) {
        *out = true;
        return true;
    }
    if (ascii_ieq(s, "0") || ascii_ieq(s, "off") || ascii_ieq(s, "false") ||
        ascii_ieq(s, "no") || ascii_ieq(s, "n")) {
        *out = false;
        return true;
    }
    return false;
}

/* 十进制解析（parse_long 用 base=0，会把 "09" 当非法八进制） */
static bool parse_long_dec(const char *s, long *out)
{
    if (s == NULL || *s == '\0') {
        return false;
    }
    char *end = NULL;
    errno = 0;
    long v = strtol(s, &end, 10);
    if (end == s || errno == ERANGE) {
        return false;
    }
    while (*end == ' ' || *end == '\t') {
        end++;
    }
    if (*end != '\0') {
        return false;
    }
    *out = v;
    return true;
}

// Only free S3 touch channels on this board. GPIO3, 8..12 drive the LCD, 14 is SD D3.
static bool parse_touch_pins(char *value, int pins[EVT_BTN_COUNT])
{
    int next[EVT_BTN_COUNT];
    for (int i = 0; i < EVT_BTN_COUNT; ++i) {
        char *comma = strchr(value, ',');
        if ((comma != NULL) != (i + 1 < EVT_BTN_COUNT)) return false;
        if (comma) *comma++ = '\0';
        long n;
        if (!parse_long_dec(trim_ws(value), &n) ||
            !(n == 1 || n == 2 || (n >= 4 && n <= 7) || n == 13)) return false;
        for (int j = 0; j < i; ++j) if (next[j] == n) return false;
        next[i] = (int)n;
        value = comma;
    }
    memcpy(pins, next, sizeof(next));
    return true;
}

static bool ascii_ieq_n(const char *a, const char *b, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        if (a[i] == '\0' ||
            tolower((unsigned char)a[i]) != tolower((unsigned char)b[i])) {
            return false;
        }
    }
    return true;
}

static bool ascii_ieq(const char *a, const char *b)
{
    while (*a != '\0' && *b != '\0') {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) {
            return false;
        }
        a++;
        b++;
    }
    return *a == '\0' && *b == '\0';
}

static bool ends_with_ci(const char *s, const char *suffix)
{
    size_t ls = strlen(s);
    size_t lf = strlen(suffix);
    if (lf > ls) {
        return false;
    }
    for (size_t i = 0; i < lf; i++) {
        if (tolower((unsigned char)s[ls - lf + i]) !=
            tolower((unsigned char)suffix[i])) {
            return false;
        }
    }
    return true;
}

static void normalize_rel_path(char *s)
{
    while (*s == '/' || *s == '\\') {
        memmove(s, s + 1, strlen(s));
    }
    size_t len = strlen(s);
    while (len > 0 && (s[len - 1] == '/' || s[len - 1] == '\\')) {
        s[--len] = '\0';
    }
    for (char *p = s; *p != '\0'; p++) {
        if (*p == '\\') {
            *p = '/';
        }
    }
}

static void path_basename(const char *path, char *out, size_t out_size)
{
    const char *slash = strrchr(path, '/');
    const char *base = slash != NULL ? slash + 1 : path;
    size_t n = strnlen(base, out_size - 1);
    memcpy(out, base, n);
    out[n] = '\0';
}

/* ============================== 屏幕 ============================== */

static bool lcd_color_trans_done_cb(esp_lcd_panel_io_handle_t panel_io,
                                    esp_lcd_panel_io_event_data_t *edata,
                                    void *user_ctx)
{
    BaseType_t woken = pdFALSE;
    xSemaphoreGiveFromISR((SemaphoreHandle_t)user_ctx, &woken);
    return woken == pdTRUE;
}

static esp_err_t backlight_init_off(void)
{
    gpio_config_t bl_cfg = {
        .pin_bit_mask = 1ULL << LCD_PIN_BL,
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&bl_cfg), TAG, "backlight gpio init failed");
    return gpio_set_level(LCD_PIN_BL, 0);
}

static esp_err_t display_init(void)
{
    spi_bus_config_t bus_cfg = {
        .sclk_io_num = LCD_PIN_SCLK,
        .mosi_io_num = LCD_PIN_MOSI,
        .miso_io_num = -1,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = LCD_H_RES * LCD_DMA_ROWS * sizeof(uint16_t),
    };
    ESP_RETURN_ON_ERROR(spi_bus_initialize(LCD_HOST, &bus_cfg, SPI_DMA_CH_AUTO),
                        TAG, "LCD spi bus init failed");

    esp_lcd_panel_io_handle_t io = NULL;
    esp_lcd_panel_io_spi_config_t io_cfg = {
        .cs_gpio_num = LCD_PIN_CS,
        .dc_gpio_num = LCD_PIN_DC,
        .spi_mode = 0,
        .pclk_hz = LCD_PIXEL_CLOCK_HZ,
        .trans_queue_depth = 10,
        .lcd_cmd_bits = 8,
        .lcd_param_bits = 8,
    };
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)LCD_HOST,
                                                 &io_cfg, &io),
                        TAG, "LCD panel io init failed");

    lcd_io = io;
    s_lcd_done_sem = xSemaphoreCreateCounting(2, 0);
    if (s_lcd_done_sem == NULL) {
        return ESP_ERR_NO_MEM;
    }

    esp_lcd_panel_io_callbacks_t io_cbs = {
        .on_color_trans_done = lcd_color_trans_done_cb,
    };
    ESP_RETURN_ON_ERROR(esp_lcd_panel_io_register_event_callbacks(io, &io_cbs,
                                                                  s_lcd_done_sem),
                        TAG, "LCD io callback register failed");

    esp_lcd_panel_dev_config_t panel_cfg = {
        .reset_gpio_num = LCD_PIN_RST,
        .rgb_ele_order = LCD_RGB_ELEMENT_ORDER,
        .bits_per_pixel = 16,
    };
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_st7789(io, &panel_cfg, &s_lcd_panel),
                        TAG, "ST7789 panel create failed");

    ESP_RETURN_ON_ERROR(esp_lcd_panel_reset(s_lcd_panel), TAG, "LCD reset failed");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_init(s_lcd_panel), TAG, "LCD init failed");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_invert_color(s_lcd_panel, LCD_INVERT_COLOR),
                        TAG, "LCD invert setting failed");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_set_gap(s_lcd_panel, LCD_X_GAP, LCD_Y_GAP),
                        TAG, "LCD gap setting failed");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_disp_on_off(s_lcd_panel, true),
                        TAG, "LCD display on failed");

    s_lcd_fb = heap_caps_malloc(LCD_DRAW_PIXELS * sizeof(uint16_t), IMAGE_MEMORY_CAPS);
    s_lcd_dma = heap_caps_malloc(LCD_H_RES * LCD_DMA_ROWS * sizeof(uint16_t),
                                 MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA | MALLOC_CAP_8BIT);
    if (!s_lcd_fb || !s_lcd_dma) {
        free(s_lcd_fb);
        free(s_lcd_dma);
        s_lcd_fb = s_lcd_dma = NULL;
        ESP_LOGE(TAG, "frame buffer malloc failed");
        return ESP_ERR_NO_MEM;
    }
    s_lcd_alt = heap_caps_malloc(LCD_H_RES * LCD_DMA_ROWS * sizeof(uint16_t),
                                 MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA | MALLOC_CAP_8BIT);
    ESP_LOGI(TAG, "LCD frame: PSRAM %u bytes, DMA %dx%u bytes", (unsigned)(LCD_DRAW_PIXELS * 2),
             s_lcd_alt ? 2 : 1, (unsigned)(LCD_H_RES * LCD_DMA_ROWS * 2));
    memset(s_lcd_fb, 0, LCD_DRAW_PIXELS * sizeof(uint16_t));

    ESP_LOGI(TAG, "LCD ready: ST7789 %dx%d, SPI %d Hz",
             LCD_H_RES, LCD_V_RES, LCD_PIXEL_CLOCK_HZ);
    return ESP_OK;
}

// SPI completes in FIFO order. Drain before recycling a DMA slot, even after errors.
static bool lcd_drain(unsigned keep)
{
    while (lcd_pending > keep) {
        if (xSemaphoreTake(s_lcd_done_sem, pdMS_TO_TICKS(300)) != pdTRUE) {
            ESP_LOGW(TAG, "LCD transfer timeout");
            ++lcd_errors;
            return false;
        }
        --lcd_pending;
    }
    return true;
}

static esp_err_t lcd_axis(int cmd, int first, int end)
{
    const uint8_t range[] = { first >> 8, first & 255, (end-1) >> 8, (end-1) & 255 };
    return esp_lcd_panel_io_tx_param(lcd_io, cmd, range, sizeof(range));
}

/* ================================ SD 卡 ================================ */

static esp_err_t sd_mount_once(uint32_t freq_khz)
{
    sdmmc_host_t host = SDMMC_HOST_DEFAULT();
    host.slot = SDMMC_HOST_SLOT_1;
    host.max_freq_khz = freq_khz;

    sdmmc_slot_config_t slot_cfg = SDMMC_SLOT_CONFIG_DEFAULT();
    slot_cfg.clk = SD_PIN_CLK;
    slot_cfg.cmd = SD_PIN_CMD;
    slot_cfg.d0 = SD_PIN_D0;
    slot_cfg.d1 = SD_PIN_D1;
    slot_cfg.d2 = SD_PIN_D2;
    slot_cfg.d3 = SD_PIN_D3;
    slot_cfg.width = SD_SDIO_WIDTH;
    slot_cfg.flags |= SDMMC_SLOT_FLAG_INTERNAL_PULLUP;

    esp_vfs_fat_mount_config_t mount_cfg = {
        .format_if_mount_failed = false,
        .max_files = 8,
        .allocation_unit_size = 16 * 1024,
    };

    return esp_vfs_fat_sdmmc_mount(SD_MOUNT_POINT, &host, &slot_cfg,
                                   &mount_cfg, &s_sd_card);
}

static bool sd_mount_locked(void)
{
    if (s_sd_mounted) {
        return true;
    }

    esp_err_t err = sd_mount_once(SD_SDIO_FREQ_KHZ);
    if (err != ESP_OK && SD_SDIO_FREQ_KHZ > 20000) {
        ESP_LOGW(TAG, "SD mount at %lu kHz failed (%s), retry at 20000 kHz",
                 (unsigned long)SD_SDIO_FREQ_KHZ, esp_err_to_name(err));
        err = sd_mount_once(20000);
    }
    if (err != ESP_OK) {
        vTaskDelay(pdMS_TO_TICKS(350));
        err = sd_mount_once(20000);
    }
    if (err == ESP_OK) {
        sd_update_recover();
        s_sd_mounted = true;
        ESP_LOGI(TAG, "SD mounted at %s", SD_MOUNT_POINT);
        sdmmc_card_print_info(stdout, s_sd_card);
        return true;
    }

    ESP_LOGW(TAG, "SD unavailable (%s), trying internal Flash", esp_err_to_name(err));
    s_sd_card = NULL;
    esp_err_t flash_err = resource_flash_mount(SD_MOUNT_POINT);
    if (flash_err == ESP_OK) {
        sd_update_recover();
        s_sd_mounted = true;
        ESP_LOGI(TAG, "Internal Flash (petdata) mounted at %s", SD_MOUNT_POINT);
        return true;
    }
    ESP_LOGE(TAG, "Internal Flash resource mount failed (%s)", esp_err_to_name(flash_err));
    return false;
}

static bool sd_mount(void)
{
    if (s_sd_mounted) {
        return true;
    }
    if (s_sd_mutex == NULL) {
        return sd_mount_locked();
    }
    if (xSemaphoreTake(s_sd_mutex, pdMS_TO_TICKS(5000)) != pdTRUE) {
        ESP_LOGE(TAG, "sd_mount: mutex timeout");
        return false;
    }
    bool ok = sd_mount_locked();
    xSemaphoreGive(s_sd_mutex);
    return ok;
}

/* ============================ .espimg / 图像 ============================ */

/* 查表 CRC32（与位运算版本结果一致）：整帧加载和分片预加载共用 */
static uint32_t s_crc_table[256];

static void img_crc32_init(void)
{
    for (uint32_t i = 0; i < 256; i++) {
        uint32_t c = i;
        for (int b = 0; b < 8; b++) {
            c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
        }
        s_crc_table[i] = c;
    }
}

static uint32_t img_crc32_update(uint32_t crc, const uint8_t *data, size_t len)
{
    for (size_t i = 0; i < len; i++) {
        crc = (crc >> 8) ^ s_crc_table[(crc ^ data[i]) & 0xFF];
    }
    return crc;
}

static uint32_t img_crc32(const uint8_t *data, size_t len)
{
    return ~img_crc32_update(0xFFFFFFFFu, data, len);
}

static void img_buf_release(img_buf_t *b)
{
    if (b->data != NULL) {
        free(b->data);
        b->data = NULL;
    }
    b->cap = 0;
    b->w = 0;
    b->h = 0;
    b->bpp = 0;
}

static uint16_t rd_u16_le(const uint8_t *p)
{
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t rd_u32_le(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static bool espimg_load(const char *path, img_buf_t *buf)
{
    FILE *fp = fopen(path, "rb");
    if (fp == NULL) {
        ESP_LOGE(TAG, "open %s failed: %s", path, strerror(errno));
        return false;
    }

    bool ok = false;
    uint8_t hdr[IMG_HEADER_SIZE];
    if (fread(hdr, 1, sizeof(hdr), fp) != sizeof(hdr)) {
        ESP_LOGE(TAG, "%s: header read failed", path);
        goto out;
    }
    /* format: 0 = RGB565 (2 B/px)，1 = RGB565 + alpha8 (3 B/px) */
    if (memcmp(hdr, "ESPI", 4) != 0 || hdr[4] != 1 ||
        (hdr[5] != 0 && hdr[5] != 1) || hdr[6] != 1) {
        ESP_LOGE(TAG, "%s: bad magic/version/format", path);
        goto out;
    }
    int bpp = hdr[5] == 1 ? 3 : 2;

    uint16_t w = rd_u16_le(hdr + 8);
    uint16_t h = rd_u16_le(hdr + 10);
    uint32_t size = rd_u32_le(hdr + 12);
    uint32_t crc = rd_u32_le(hdr + 16);
    uint32_t pixels = (uint32_t)w * h;
    if (w == 0 || h == 0 || pixels > IMG_MAX_DATA_SIZE / (uint32_t)bpp ||
        size != pixels * (uint32_t)bpp) {
        ESP_LOGE(TAG, "%s: bad size (%ux%u, %lu B)", path, w, h,
                 (unsigned long)size);
        goto out;
    }

    if (buf->cap < size) {
        free(buf->data);
        buf->data = heap_caps_malloc(size, IMAGE_MEMORY_CAPS);
        if (buf->data == NULL) {
            buf->data = malloc(size);
        }
        buf->cap = 0;
        if (buf->data == NULL) {
            ESP_LOGE(TAG, "%s: malloc %lu B failed", path, (unsigned long)size);
            goto out;
        }
        buf->cap = size;
    }

    if (fread(buf->data, 1, size, fp) != size) {
        ESP_LOGE(TAG, "%s: pixel read failed", path);
        goto out;
    }
    if (img_crc32(buf->data, size) != crc) {
        ESP_LOGE(TAG, "%s: CRC mismatch", path);
        goto out;
    }

    buf->w = w;
    buf->h = h;
    buf->bpp = (uint8_t)bpp;
    ok = true;

out:
    fclose(fp);
    return ok;
}

/* 复制一个像素（2B RGB565 或 3B RGB565+A） */
static inline void img_copy_px(uint8_t *dst, const uint8_t *src, int bpp)
{
    if (bpp == 2) {
        dst[0] = src[0];
        dst[1] = src[1];
    } else {
        dst[0] = src[0];
        dst[1] = src[1];
        dst[2] = src[2];
    }
}

static void img_mirror_in_place(img_buf_t *b, bool mirror_x, bool mirror_y)
{
    if (b->data == NULL || b->w == 0 || b->h == 0) {
        return;
    }
    int bpp = img_buf_bpp(b);
    int w = b->w;
    int h = b->h;
    uint8_t *p = b->data;
    if (mirror_x) {
        for (int y = 0; y < h; y++) {
            uint8_t *row = p + (size_t)y * w * bpp;
            for (int x = 0; x < w / 2; x++) {
                uint8_t *a = row + (size_t)x * bpp;
                uint8_t *c = row + (size_t)(w - 1 - x) * bpp;
                for (int k = 0; k < bpp; k++) {
                    uint8_t t = a[k];
                    a[k] = c[k];
                    c[k] = t;
                }
            }
        }
    }
    if (mirror_y) {
        size_t row_bytes = (size_t)w * bpp;
        for (int y = 0; y < h / 2; y++) {
            uint8_t *a = p + (size_t)y * row_bytes;
            uint8_t *c = p + (size_t)(h - 1 - y) * row_bytes;
            for (size_t k = 0; k < row_bytes; k++) {
                uint8_t t = a[k];
                a[k] = c[k];
                c[k] = t;
            }
        }
    }
}

/*
 * 把图像按 w/h 最近邻缩放并可按需镜像。
 * w/h <= 0 时保持原尺寸；同尺寸时只原地镜像，避免额外内存。
 * 支持 2 字节 RGB565 与 3 字节 RGB565+alpha。
 */
static bool img_prepare(img_buf_t *b, int w, int h, bool mirror_x, bool mirror_y)
{
    if (b->data == NULL || b->w == 0 || b->h == 0) {
        return false;
    }
    int dw = w > 0 ? w : b->w;
    int dh = h > 0 ? h : b->h;
    if (dw <= 0 || dh <= 0) {
        return false;
    }
    int bpp = img_buf_bpp(b);

    if (dw == b->w && dh == b->h) {
        img_mirror_in_place(b, mirror_x, mirror_y);
        return true;
    }

    size_t bytes = (size_t)dw * dh * (size_t)bpp;
    uint8_t *out = heap_caps_malloc(bytes, IMAGE_MEMORY_CAPS);
    if (out == NULL) {
        out = malloc(bytes);
    }
    if (out == NULL) {
        ESP_LOGE(TAG, "img_prepare: malloc %u B failed", (unsigned)bytes);
        return false;
    }

    const uint8_t *src = b->data;
    uint8_t *dst = out;
    int sw = b->w;
    int sh = b->h;
    for (int y = 0; y < dh; y++) {
        uint32_t sy = (uint32_t)((uint64_t)y * sh / dh);
        if (mirror_y) {
            sy = (uint32_t)(sh - 1) - sy;
        }
        for (int x = 0; x < dw; x++) {
            uint32_t sx = (uint32_t)((uint64_t)x * sw / dw);
            if (mirror_x) {
                sx = (uint32_t)(sw - 1) - sx;
            }
            img_copy_px(dst + ((size_t)y * dw + x) * bpp,
                        src + ((size_t)sy * sw + sx) * bpp, bpp);
        }
    }

    free(b->data);
    b->data = out;
    b->cap = bytes;
    b->w = (uint16_t)dw;
    b->h = (uint16_t)dh;
    return true;
}

/* ============================== LVGL UI ============================== */

static void ui_flush_cb(lv_disp_drv_t *drv, const lv_area_t *area,
                        lv_color_t *color_p)
{
    (void)color_p;
    // LVGL 8 direct mode passes the full buffer area, but clips each redraw.
    const lv_area_t *clip = drv->draw_ctx->clip_area;
    if (!clip) clip = area;
    if (!s_ui_dirty) dirty_area = *clip;
    else {
        if (clip->x1 < dirty_area.x1) dirty_area.x1 = clip->x1;
        if (clip->y1 < dirty_area.y1) dirty_area.y1 = clip->y1;
        if (clip->x2 > dirty_area.x2) dirty_area.x2 = clip->x2;
        if (clip->y2 > dirty_area.y2) dirty_area.y2 = clip->y2;
    }
    s_ui_dirty = true;
    lv_disp_flush_ready(drv);
}

static void ui_tick_cb(void *arg)
{
    (void)arg;
    lv_tick_inc(5);
}

static int displayed_angle, displayed_mirror, displayed_level = 100;
static lcd_gamma_t lcd_gamma;
static bool notice_visible;
static bool backlight_on;
static bool lcd_present(const uint16_t *pixels, const lv_area_t *dirty)
{
    if (notice_visible) return true;
    const int64_t start = esp_timer_get_time();
    const int angle = network_rotation(), mirror = network_mirror();
    const int n = LCD_H_RES;
    int level = network_brightness();
    lcd_gamma_set(&lcd_gamma, level);
    if (!backlight_on || level != displayed_level || angle != displayed_angle || mirror != displayed_mirror) dirty = NULL;
    lcd_region_t rect = dirty
        ? lcd_region(n, dirty->x1, dirty->y1, dirty->x2+1, dirty->y2+1, angle, mirror)
        : lcd_region(n, 0, 0, n, n, angle, mirror);
    int width = rect.x1-rect.x0;
    int capacity = LCD_DMA_ROWS*n/width;
    uint16_t *buffer = s_lcd_dma;
    const bool stream = lcd_streaming && capacity < rect.y1-rect.y0;
    if (!lcd_drain(0)) return false;
    esp_err_t err = ESP_OK;
    if (stream) {
        err = lcd_axis(LCD_CMD_CASET, rect.x0+LCD_X_GAP, rect.x1+LCD_X_GAP);
        if (err == ESP_OK) err = lcd_axis(LCD_CMD_RASET, rect.y0+LCD_Y_GAP, rect.y1+LCD_Y_GAP);
    }
    for (int y=rect.y0; err == ESP_OK && y<rect.y1; y+=capacity) {
        int rows = rect.y1-y < capacity ? rect.y1-y : capacity;
        if (!lcd_drain(s_lcd_alt ? 1 : 0)) return false;
        lcd_pack(buffer, pixels, n, rect, y, rows);
        lcd_gamma_apply(&lcd_gamma, buffer, rows*width);
        if (stream) {
            // ST7789 data transfer pause: resume at the next pixel after CS rises.
            int cmd = y == rect.y0 ? LCD_CMD_RAMWR : -1;
            err = esp_lcd_panel_io_tx_color(lcd_io, cmd, buffer, rows*width*sizeof(*buffer));
        } else {
            if (!lcd_drain(0)) return false;
            err = esp_lcd_panel_draw_bitmap(s_lcd_panel, rect.x0, y, rect.x1, y+rows, buffer);
        }
        if (err == ESP_OK) ++lcd_pending;
        if (s_lcd_alt) buffer = buffer == s_lcd_dma ? s_lcd_alt : s_lcd_dma;
    }
    if (!lcd_drain(0)) return false;
    if (err != ESP_OK) {
        ++lcd_errors;
        if (stream) lcd_streaming = false;
        ESP_LOGE(TAG, "LCD draw failed: %s", esp_err_to_name(err));
        return false;
    }
    // Keep panel RAM hidden until the first complete frame has drained.
    if (!backlight_on) {
        if (gpio_set_level(LCD_PIN_BL, 1) != ESP_OK) return false;
        backlight_on = true;
    }
    lcd_windows = stream ? 1 : (rect.y1-rect.y0+capacity-1)/capacity;
    displayed_level = level;
    displayed_angle = angle;
    displayed_mirror = mirror;
    lcd_last_us = (unsigned)(esp_timer_get_time()-start);
    lcd_pixels = width*(rect.y1-rect.y0);
    ++lcd_frames;
    return true;
}

static void display_pixels(const uint16_t *pixels)
{
    lcd_present(pixels, NULL);
}

static void ui_flush_pending(void)
{
    if (s_ui_dirty) {
        int64_t before = esp_timer_get_time();
        if (!lcd_present(s_lcd_fb, &dirty_area)) return;
        if (s_anim_job.active) {
            s_anim_job.lcd_us += esp_timer_get_time() - before;
        }
        s_ui_dirty = false;
    }
}

static void ui_refresh(void)
{
    if (s_lv_disp != NULL) {
        lv_timer_handler();
        ui_flush_pending();
    }
}

/* The render task owns both the splash and LVGL. No TF assets are needed. */
static void splash_refresh(void)
{
    if (!s_splash) {
        return;
    }
    uint32_t now = lv_tick_get();
    uint32_t gap = now - s_splash_last;
    if (gap < 60) {
        return;
    }
    if (gap > s_splash_max_gap) {
        s_splash_max_gap = gap;
    }
    s_splash_last = now;
    int phase = (int)((now - s_splash_start) % 2400) * 360 / 2400;
    int glow = (lv_trigo_sin(phase) + 32768) / 512;
    lv_obj_set_style_text_opa(s_splash_logo, 127 + glow, 0);
    lv_obj_align(s_splash_logo, LV_ALIGN_CENTER, 0, -9 - glow / 24);
    if (s_anim_job.active && s_boot_anim_pending && s_anim_job.idx == s_boot_play.index) {
        lv_bar_set_value(s_splash_progress, 100 * s_anim_job.frame / s_anim_job.count,
                         LV_ANIM_OFF);
    }
    lv_refr_now(s_lv_disp);
    ui_flush_pending();
}

static void anim_reader(void *arg)
{
    (void)arg;
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        if (s_read.fd < 0) {
            vTaskDelete(NULL);
            return;
        }
        int64_t start = esp_timer_get_time();
        s_read.result = read(s_read.fd, s_read.dst, s_read.size);
        s_read.elapsed_us = (uint32_t)(esp_timer_get_time() - start);
        xSemaphoreGive(s_read_done);
    }
}

static void boot_reader_start(void)
{
    s_read_done = xSemaphoreCreateBinaryStatic(&s_read_done_storage);
    if (!s_read_done) {
        return;
    }
    if (xTaskCreatePinnedToCore(anim_reader, "boot_read", 4096, NULL, 4,
                                &s_reader, 0) != pdPASS) {
        s_read_done = NULL;
        s_reader = NULL;
        return;
    }
    s_boot_dma = heap_caps_aligned_alloc(64, BOOT_DMA_SIZE, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    ESP_LOGI(TAG, "boot DMA buffer: %u bytes", s_boot_dma ? BOOT_DMA_SIZE : ANIM_JOB_IO_CHUNK);
}

static void boot_read_drain(void)
{
    if (s_read_pending) {
        xSemaphoreTake(s_read_done, portMAX_DELAY);
        s_read_pending = false;
    }
}

static void boot_reader_stop(void)
{
    if (s_reader) {
        boot_read_drain();
        s_read.fd = -1;
        xTaskNotifyGive(s_reader);
        s_reader = NULL;
        s_read_done = NULL;
        free(s_boot_dma);
        s_boot_dma = NULL;
    }
}

static void splash_show(void)
{
    if (!s_lv_disp) {
        return;
    }
    s_splash = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(s_splash);
    lv_obj_set_size(s_splash, LCD_H_RES, LCD_V_RES);
    lv_obj_set_style_bg_color(s_splash, lv_color_hex(0x08121E), 0);
    lv_obj_set_style_bg_opa(s_splash, LV_OPA_COVER, 0);
    s_splash_logo = lv_label_create(s_splash);
    lv_label_set_text(s_splash_logo, "PlugPet");
    lv_obj_set_style_text_font(s_splash_logo, &lv_font_montserrat_32, 0);
    lv_obj_set_style_text_color(s_splash_logo, lv_color_hex(0x77F4D2), 0);
    lv_obj_align(s_splash_logo, LV_ALIGN_CENTER, 0, -12);
    s_splash_progress = lv_bar_create(s_splash);
    lv_obj_set_size(s_splash_progress, 128, 5);
    lv_obj_align(s_splash_progress, LV_ALIGN_CENTER, 0, 34);
    lv_obj_set_style_bg_color(s_splash_progress, lv_color_hex(0x233C50), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_splash_progress, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_bg_color(s_splash_progress, lv_color_hex(0x77F4D2), LV_PART_INDICATOR);
    lv_refr_now(s_lv_disp);
    ui_flush_pending();
    s_boot_logo_ms = esp_log_timestamp();
    s_splash_start = s_splash_last = lv_tick_get();
    ESP_LOGI(TAG, "PlugPet splash: %lld us since app_main",
             (long long)(esp_timer_get_time() - s_app_start_us));
}

static void splash_close(void)
{
    boot_reader_stop();
    if (s_splash) {
        lv_obj_del(s_splash);
        s_splash = NULL;
        ESP_LOGI(TAG, "splash closed after %lu ms, max refresh gap %u ms",
                 (unsigned long)(lv_tick_get() - s_splash_start), s_splash_max_gap);
    }
    s_boot_anim_pending = false;
}

static void ui_style_box(lv_obj_t *o)
{
    lv_obj_set_style_text_font(o, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(o, lv_color_white(), 0);
    lv_obj_set_style_text_align(o, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_bg_color(o, lv_color_hex(0x1E2A38), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(o, 1, 0);
    lv_obj_set_style_border_color(o, lv_color_hex(0x4AA3FF), 0);
    lv_obj_set_style_radius(o, 0, 0);
    lv_obj_set_style_pad_hor(o, 8, 0);
    lv_obj_set_style_pad_ver(o, 3, 0);
}

static void ui_set_screen_style(void)
{
    lv_obj_t *scr = lv_scr_act();
    lv_obj_set_style_bg_color(scr, lv_color_hex(s_cfg.bg_rgb), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(scr, 0, 0);
    lv_obj_set_style_pad_all(scr, 0, 0);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
}

static void image_resolve_path(const image_cfg_t *im, char *out, size_t out_size)
{
    char rel[SYS_DIR_MAX];
    snprintf(rel, sizeof(rel), "%s", im->dir);
    normalize_rel_path(rel);
    if (ends_with_ci(rel, ".espimg")) {
        snprintf(out, out_size, SD_MOUNT_POINT "/%s", rel);
        return;
    }
    char base[SYS_NAME_MAX];
    if (im->name[0] != '\0') {
        snprintf(base, sizeof(base), "%s", im->name);
    } else {
        path_basename(rel, base, sizeof(base));
    }
    snprintf(out, out_size, SD_MOUNT_POINT "/%s/%s.espimg", rel, base);
}

/* ==================== 描述型 UI（[ui:X] dir=ui/clock.txt） ==================== */
/*
 * 文件格式见 sdcard/ui/clock.txt 顶部注释：每个 [段] 创建一个控件，
 * 键值全部是可选的，缺省值见 ui_section_init()。控件按出现顺序叠放。
 */

enum {
    UI_SEC_NONE = -1,
    UI_SEC_CONTAINER = 0,   /* [ui] */
    UI_SEC_RECT,
    UI_SEC_LABEL,
    UI_SEC_IMAGE,
    UI_SEC_BAR,
    UI_SEC_ARC,
    UI_SEC_LINE,
    UI_SEC_BUTTON,
};

typedef struct {
    int kind;
    bool has_x, has_y, has_w, has_h;
    int x, y, w, h;
    int radius, border_w, pad, opa, bg_opa, line_w;
    uint32_t bg, border, color, ind;
    bool has_bg, has_border, has_color, has_ind;
    int font;
    lv_text_align_t align;
    int valign;                 /* 0 top / 1 center / 2 bottom */
    lv_label_long_mode_t long_mode;
    char text[96];
    bool has_text;
    uint8_t signal;
    int rotate;
    uint8_t mirror;
    int zoom;
    int min, max, value;
    char src[SYS_DIR_MAX];
    int start_angle, end_angle;
    bool rounded;
    lv_point_t points[SYS_UI_MAX_POINTS];
    int point_count;
    bool hidden;
    ui_binding_t binding;
} ui_section_t;

static bool ui_parse_color(const char *s, uint32_t *out)
{
    while (*s == ' ' || *s == '\t') {
        s++;
    }
    if (*s == '#') {
        s++;
    }
    char *end = NULL;
    unsigned long v = strtoul(s, &end, 16);
    if (end == s || *trim_ws(end) != '\0') {
        return false;
    }
    *out = (uint32_t)v & 0xFFFFFF;
    return true;
}

static int ui_parse_opa(const char *s)
{
    if (ascii_ieq(s, "transp") || ascii_ieq(s, "transparent")) {
        return 0;
    }
    long v;
    if (!parse_long(s, &v)) {
        return 255;
    }
    if (v < 0) {
        v = 0;
    }
    if (v > 255) {
        v = 255;
    }
    return (int)v;
}

static const lv_font_t *ui_font_pick(int size)
{
    switch (size) {
#if LV_FONT_MONTSERRAT_32
    case 32: return &lv_font_montserrat_32;
#endif
#if LV_FONT_MONTSERRAT_28
    case 28: return &lv_font_montserrat_28;
#endif
#if LV_FONT_MONTSERRAT_24
    case 24: return &lv_font_montserrat_24;
#endif
#if LV_FONT_MONTSERRAT_20
    case 20: return &lv_font_montserrat_20;
#endif
#if LV_FONT_MONTSERRAT_16
    case 16: return &lv_font_montserrat_16;
#endif
    default: return &lv_font_montserrat_14;
    }
}

static int ui_section_kind(const char *name)
{
    if (ascii_ieq(name, "ui")) return UI_SEC_CONTAINER;
    if (ascii_ieq(name, "rect") || ascii_ieq(name, "obj")) return UI_SEC_RECT;
    if (ascii_ieq(name, "label") || ascii_ieq(name, "text")) return UI_SEC_LABEL;
    if (ascii_ieq(name, "image") || ascii_ieq(name, "img")) return UI_SEC_IMAGE;
    if (ascii_ieq(name, "bar")) return UI_SEC_BAR;
    if (ascii_ieq(name, "arc")) return UI_SEC_ARC;
    if (ascii_ieq(name, "line")) return UI_SEC_LINE;
    if (ascii_ieq(name, "button") || ascii_ieq(name, "btn")) return UI_SEC_BUTTON;
    return UI_SEC_NONE;
}

static int ui_signal_kind(const char *name)
{
    if (ascii_ieq(name, "clock") || ascii_ieq(name, "time")) return UI_SIGNAL_CLOCK;
    if (ascii_ieq(name, "cpu")) return UI_SIGNAL_CPU;
    if (ascii_ieq(name, "ram")) return UI_SIGNAL_RAM;
    if (ascii_ieq(name, "psram")) return UI_SIGNAL_PSRAM;
    if (ascii_ieq(name, "flash")) return UI_SIGNAL_FLASH;
    if (ascii_ieq(name, "wifi")) return UI_SIGNAL_WIFI;
    return UI_SIGNAL_NONE;
}

static void ui_section_init(ui_section_t *s, int kind)
{
    memset(s, 0, sizeof(*s));
    s->kind = kind;
    s->x = s->y = 0;
    s->radius = 0;
    s->border_w = 0;
    s->pad = -1;
    s->opa = 255;
    s->bg_opa = 255;
    s->line_w = -1;
    s->font = 14;
    s->align = LV_TEXT_ALIGN_LEFT;
    s->valign = 0;
    s->long_mode = LV_LABEL_LONG_WRAP;
    s->zoom = 256;
    s->min = 0;
    s->max = 100;
    s->value = 0;
    s->start_angle = 135;
    s->end_angle = 45;
    s->rounded = true;
}

static void ui_section_set(ui_section_t *s, const char *key, const char *val)
{
    long v;
    uint32_t c;

    if (ascii_ieq(key, "bind")) {
        s->binding = ui_binding_parse(val);
    } else if (ascii_ieq(key, "x")) {
        if (parse_long(val, &v)) { s->x = (int)v; s->has_x = true; }
    } else if (ascii_ieq(key, "y")) {
        if (parse_long(val, &v)) { s->y = (int)v; s->has_y = true; }
    } else if (ascii_ieq(key, "w")) {
        if (parse_long(val, &v)) { s->w = (int)v; s->has_w = true; }
    } else if (ascii_ieq(key, "h")) {
        if (parse_long(val, &v)) { s->h = (int)v; s->has_h = true; }
    } else if (ascii_ieq(key, "radius")) {
        if (parse_long(val, &v)) s->radius = (int)v;
    } else if (ascii_ieq(key, "border_w")) {
        if (parse_long(val, &v)) s->border_w = (int)v;
    } else if (ascii_ieq(key, "pad")) {
        if (parse_long(val, &v)) s->pad = (int)v;
    } else if (ascii_ieq(key, "opa")) {
        s->opa = ui_parse_opa(val);
    } else if (ascii_ieq(key, "bg_opa")) {
        s->bg_opa = ui_parse_opa(val);
    } else if (ascii_ieq(key, "bg")) {
        if (ui_parse_color(val, &c)) { s->bg = c; s->has_bg = true; }
    } else if (ascii_ieq(key, "border")) {
        if (ui_parse_color(val, &c)) { s->border = c; s->has_border = true; }
    } else if (ascii_ieq(key, "color")) {
        if (ui_parse_color(val, &c)) { s->color = c; s->has_color = true; }
    } else if (ascii_ieq(key, "ind")) {
        if (ui_parse_color(val, &c)) { s->ind = c; s->has_ind = true; }
    } else if (ascii_ieq(key, "font")) {
        if (parse_long(val, &v)) s->font = (int)v;
    } else if (ascii_ieq(key, "align")) {
        if (ascii_ieq(val, "center")) s->align = LV_TEXT_ALIGN_CENTER;
        else if (ascii_ieq(val, "right")) s->align = LV_TEXT_ALIGN_RIGHT;
        else s->align = LV_TEXT_ALIGN_LEFT;
    } else if (ascii_ieq(key, "valign")) {
        if (ascii_ieq(val, "center")) s->valign = 1;
        else if (ascii_ieq(val, "bottom")) s->valign = 2;
        else s->valign = 0;
    } else if (ascii_ieq(key, "long")) {
        if (ascii_ieq(val, "dot")) s->long_mode = LV_LABEL_LONG_DOT;
        else if (ascii_ieq(val, "scroll")) s->long_mode = LV_LABEL_LONG_SCROLL;
        else if (ascii_ieq(val, "circular")) s->long_mode = LV_LABEL_LONG_SCROLL_CIRCULAR;
        else if (ascii_ieq(val, "clip")) s->long_mode = LV_LABEL_LONG_CLIP;
        else s->long_mode = LV_LABEL_LONG_WRAP;
    } else if (ascii_ieq(key, "text")) {
        snprintf(s->text, sizeof(s->text), "%s", val);
        s->has_text = true;
    } else if (ascii_ieq(key, "signal")) {
        s->signal = (uint8_t)ui_signal_kind(val);
    } else if (ascii_ieq(key, "rtc")) {
        if (parse_int_or(val, 0) != 0) s->signal = UI_SIGNAL_CLOCK;
    } else if (ascii_ieq(key, "rotate")) {
        if (parse_long(val, &v) && v >= 0 && v <= 359) s->rotate = (int)v;
    } else if (ascii_ieq(key, "mirror")) {
        if (ascii_ieq(val, "x")) s->mirror = 1;
        else if (ascii_ieq(val, "y")) s->mirror = 2;
        else if (ascii_ieq(val, "xy") || ascii_ieq(val, "yx")) s->mirror = 3;
        else if (*val == '\0' || ascii_ieq(val, "none")) s->mirror = 0;
    } else if (ascii_ieq(key, "src")) {
        snprintf(s->src, sizeof(s->src), "%s", val);
    } else if (ascii_ieq(key, "zoom")) {
        if (parse_long(val, &v) && v > 0) {
            s->zoom = (int)(v * 256 / 100);
        }
    } else if (ascii_ieq(key, "min")) {
        if (parse_long(val, &v)) s->min = (int)v;
    } else if (ascii_ieq(key, "max")) {
        if (parse_long(val, &v)) s->max = (int)v;
    } else if (ascii_ieq(key, "value")) {
        if (parse_long(val, &v)) s->value = (int)v;
    } else if (ascii_ieq(key, "width")) {
        if (parse_long(val, &v)) s->line_w = (int)v;
    } else if (ascii_ieq(key, "start_angle") || ascii_ieq(key, "bg_start_angle")) {
        if (parse_long(val, &v)) s->start_angle = (int)v;
    } else if (ascii_ieq(key, "end_angle") || ascii_ieq(key, "bg_end_angle")) {
        if (parse_long(val, &v)) s->end_angle = (int)v;
    } else if (ascii_ieq(key, "rounded")) {
        s->rounded = parse_int_or(val, 1) != 0;
    } else if (ascii_ieq(key, "hidden")) {
        s->hidden = parse_int_or(val, 0) != 0;
    } else if (ascii_ieq(key, "points")) {
        const char *p = val;
        int n = 0;
        while (*p != '\0' && n < SYS_UI_MAX_POINTS) {
            char *end = NULL;
            long px = strtol(p, &end, 10);
            if (end == p) break;
            p = end;
            while (*p == ' ' || *p == ',') p++;
            long py = strtol(p, &end, 10);
            if (end == p) break;
            p = end;
            s->points[n].x = (lv_coord_t)px;
            s->points[n].y = (lv_coord_t)py;
            n++;
            while (*p == ' ' || *p == ';') p++;
        }
        s->point_count = n;
    }
    /* 其它键（name 等）忽略 */
}

static void ui_apply_box_style(lv_obj_t *o, const ui_section_t *s)
{
    if (s->has_bg) {
        lv_obj_set_style_bg_color(o, lv_color_hex(s->bg), 0);
        lv_obj_set_style_bg_opa(o, (lv_opa_t)s->bg_opa, 0);
    } else {
        lv_obj_set_style_bg_opa(o, LV_OPA_TRANSP, 0);
    }
    lv_obj_set_style_radius(o, (lv_coord_t)s->radius, 0);
    if (s->border_w > 0) {
        lv_obj_set_style_border_width(o, (lv_coord_t)s->border_w, 0);
        lv_obj_set_style_border_color(
            o, lv_color_hex(s->has_border ? s->border : s->bg), 0);
    } else {
        lv_obj_set_style_border_width(o, 0, 0);
    }
    if (s->pad >= 0) {
        lv_obj_set_style_pad_all(o, (lv_coord_t)s->pad, 0);
    }
}

/* 创建 [label]：signal=clock 时 text 为 strftime 格式，其余信号由刷新器写入。 */
static lv_obj_t *ui_make_label(lv_obj_t *parent, const ui_section_t *s,
                               ui_part_t *part)
{
    lv_obj_t *o = lv_label_create(parent);
    const lv_font_t *font = ui_font_pick(s->font);
    lv_obj_set_style_text_font(o, font, 0);
    lv_obj_set_style_text_color(o, lv_color_hex(s->has_color ? s->color : 0xFFFFFF), 0);

    const char *txt = s->has_text ? s->text : "";
    char now_buf[96];
    if (s->signal == UI_SIGNAL_CLOCK) {
        time_t now = time(NULL);
        struct tm tmv;
        localtime_r(&now, &tmv);
        if (strftime(now_buf, sizeof(now_buf), txt, &tmv) > 0) {
            txt = now_buf;
        }
    }
    lv_label_set_text(o, txt);
    lv_label_set_long_mode(o, s->long_mode);
    lv_obj_set_style_text_align(o, s->align, 0);

    int x = s->has_x ? s->x : 0;
    int y = s->has_y ? s->y : 0;
    if (s->has_w && s->w > 0) {
        lv_obj_set_width(o, s->w);
    }
    if (s->has_h && s->h > 0) {
        int lh = lv_font_get_line_height(font);
        if (s->valign == 1) {
            y += (s->h - lh) / 2;
        } else if (s->valign == 2) {
            y += s->h - lh;
        }
    }
    lv_obj_set_pos(o, x, y);

    part->kind = UI_PART_LABEL;
    part->signal = s->signal;
    snprintf(part->fmt, sizeof(part->fmt), "%s", s->has_text ? s->text : "");
    return o;
}

static void ui_part_view_release(ui_part_t *part)
{
    if (part->view != NULL) {
        if (part->view->pixels != NULL) {
            heap_caps_free(part->view->pixels);
        }
        heap_caps_free(part->view);
        part->view = NULL;
    }
}

/*
 * 把原控件快照成 RGB565+alpha，再用最近邻逆映射做镜像和顺时针旋转。
 * 先镜像后旋转，绕名义图层框中心；输出图只覆盖变换后的有界矩形。
 * 全屏矩形旋转时峰值约需 0.5 MiB PSRAM；分配失败由调用方保留原控件。
 */
static bool ui_part_render_pixels(ui_part_t *part, lv_obj_t *src,
                                  int *origin_x, int *origin_y)
{
    ui_view_t *view = part != NULL ? part->view : NULL;
    if (view == NULL || src == NULL) {
        return false;
    }
    uint32_t snap_size = lv_snapshot_buf_size_needed(
        src, LV_IMG_CF_TRUE_COLOR_ALPHA);
    if (snap_size == 0 || snap_size > 1024u * 1024u) {
        ESP_LOGW(TAG, "transform: invalid snapshot size %lu",
                 (unsigned long)snap_size);
        return false;
    }
    uint8_t *snap = heap_caps_malloc(snap_size, IMAGE_MEMORY_CAPS);
    if (snap == NULL) {
        ESP_LOGW(TAG, "transform: snapshot alloc %lu failed",
                 (unsigned long)snap_size);
        return false;
    }
    lv_img_dsc_t src_dsc;
    if (lv_snapshot_take_to_buf(src, LV_IMG_CF_TRUE_COLOR_ALPHA, &src_dsc,
                                snap, snap_size) != LV_RES_OK) {
        heap_caps_free(snap);
        ESP_LOGW(TAG, "transform: snapshot failed");
        return false;
    }

    int sw = src_dsc.header.w;
    int sh = src_dsc.header.h;
    lv_area_t obj_area, parent_area;
    lv_obj_get_coords(src, &obj_area);
    lv_obj_get_coords(lv_obj_get_parent(src), &parent_area);
    lv_coord_t ext = _lv_obj_get_ext_draw_size(src);
    float pivot_sx = (float)view->pivot_x -
                     (float)(obj_area.x1 - ext - parent_area.x1);
    float pivot_sy = (float)view->pivot_y -
                     (float)(obj_area.y1 - ext - parent_area.y1);

    float sign_x = (view->mirror & 1) ? -1.0f : 1.0f;
    float sign_y = (view->mirror & 2) ? -1.0f : 1.0f;
    float radians = (float)(view->rotate % 360) * 3.1415926535897932f / 180.0f;
    float cs = (view->rotate % 360) == 0 ? 1.0f : cosf(radians);
    float sn = (view->rotate % 360) == 0 ? 0.0f : sinf(radians);
    float us[4] = { -pivot_sx, (float)sw - pivot_sx,
                    -pivot_sx, (float)sw - pivot_sx };
    float vs[4] = { -pivot_sy, -pivot_sy,
                    (float)sh - pivot_sy, (float)sh - pivot_sy };
    float min_x = 1e9f, min_y = 1e9f, max_x = -1e9f, max_y = -1e9f;
    for (int k = 0; k < 4; k++) {
        float mx = us[k] * sign_x;
        float my = vs[k] * sign_y;
        float tx = mx * cs - my * sn;
        float ty = mx * sn + my * cs;
        if (tx < min_x) min_x = tx;
        if (tx > max_x) max_x = tx;
        if (ty < min_y) min_y = ty;
        if (ty > max_y) max_y = ty;
    }
    int x0 = (int)floorf(min_x + 0.0001f);
    int x1 = (int)ceilf(max_x - 0.0001f);
    int y0 = (int)floorf(min_y + 0.0001f);
    int y1 = (int)ceilf(max_y - 0.0001f);
    int ow = x1 - x0;
    int oh = y1 - y0;
    if (ow <= 0 || oh <= 0 || ow > 1024 || oh > 1024) {
        heap_caps_free(snap);
        ESP_LOGW(TAG, "transform: invalid view %dx%d", ow, oh);
        return false;
    }
    uint32_t need = (uint32_t)ow * (uint32_t)oh * 3u;
    if (need > view->size) {
        uint8_t *grown = heap_caps_malloc(need, IMAGE_MEMORY_CAPS);
        if (grown == NULL) {
            heap_caps_free(snap);
            ESP_LOGW(TAG, "transform: view alloc %lu failed",
                     (unsigned long)need);
            return false;
        }
        if (view->pixels != NULL) {
            heap_caps_free(view->pixels);
        }
        view->pixels = grown;
        view->size = need;
    }
    uint8_t *dst = view->pixels;
    memset(dst, 0, need);
    const uint8_t *src_px = (const uint8_t *)src_dsc.data;
    for (int oy = 0; oy < oh; oy++) {
        for (int ox = 0; ox < ow; ox++) {
            /* 目标像素中心反向旋转，再反向镜像，找到源图最近邻。 */
            float dx = (float)(x0 + ox) + 0.5f;
            float dy = (float)(y0 + oy) + 0.5f;
            float rx = dx * cs + dy * sn;
            float ry = -dx * sn + dy * cs;
            float fx = rx * sign_x + pivot_sx;
            float fy = ry * sign_y + pivot_sy;
            int sx = (int)floorf(fx);
            int sy = (int)floorf(fy);
            if (sx < 0 || sx >= sw || sy < 0 || sy >= sh) {
                continue;
            }
            memcpy(dst + ((size_t)oy * (size_t)ow + (size_t)ox) * 3u,
                   src_px + ((size_t)sy * (size_t)sw + (size_t)sx) * 3u, 3u);
        }
    }
    heap_caps_free(snap);

    memset(&view->dsc, 0, sizeof(view->dsc));
    view->dsc.header.always_zero = 0;
    view->dsc.header.reserved = 0;
    view->dsc.header.w = (uint32_t)ow;
    view->dsc.header.h = (uint32_t)oh;
    view->dsc.header.cf = LV_IMG_CF_TRUE_COLOR_ALPHA;
    view->dsc.data_size = need;
    view->dsc.data = dst;
    *origin_x = x0;
    *origin_y = y0;
    return true;
}

static void ui_part_apply_transform(ui_part_t *part, int rotate, int mirror,
                                    int pivot_x, int pivot_y)
{
    if (part == NULL || part->obj == NULL || part->view != NULL ||
        ((rotate %= 360) == 0 && mirror == 0)) {
        return;
    }
    part->view = heap_caps_calloc(1, sizeof(*part->view), MALLOC_CAP_INTERNAL |
                                                         MALLOC_CAP_8BIT);
    if (part->view == NULL) {
        ESP_LOGW(TAG, "transform: state alloc failed");
        return;
    }
    part->view->rotate = (uint16_t)rotate;
    part->view->mirror = (uint8_t)mirror;
    part->view->pivot_x = (lv_coord_t)pivot_x;
    part->view->pivot_y = (lv_coord_t)pivot_y;
    int origin_x = 0, origin_y = 0;
    if (!ui_part_render_pixels(part, part->obj, &origin_x, &origin_y)) {
        ui_part_view_release(part);
        return;
    }
    lv_obj_t *src = part->obj;
    lv_obj_t *view = lv_img_create(lv_obj_get_parent(src));
    if (view == NULL) {
        ui_part_view_release(part);
        return;
    }
    bool was_hidden = lv_obj_has_flag(src, LV_OBJ_FLAG_HIDDEN);
    lv_img_set_src(view, &part->view->dsc);
    lv_obj_set_pos(view, part->view->pivot_x + origin_x,
                   part->view->pivot_y + origin_y);
    if (was_hidden) {
        lv_obj_add_flag(view, LV_OBJ_FLAG_HIDDEN);
    }
    lv_obj_add_flag(src, LV_OBJ_FLAG_HIDDEN);
    part->view->source = src;
    part->obj = view;
}

/* 动态信号改动原控件后重拍；保留 view 的绑定状态、移动位移与层级。 */
static bool ui_part_refresh_view(ui_part_t *part)
{
    if (part == NULL || part->view == NULL || part->view->source == NULL ||
        part->obj == NULL) {
        return false;
    }
    int origin_x = 0, origin_y = 0;
    if (!ui_part_render_pixels(part, part->view->source, &origin_x, &origin_y)) {
        return false;
    }
    lv_img_set_src(part->obj, &part->view->dsc);
    lv_obj_set_pos(part->obj, part->view->pivot_x + origin_x,
                   part->view->pivot_y + origin_y);
    return true;
}

static void ui_transforms_refresh(void)
{
    for (int i = 0; i < SYS_MAX_UIS; i++) {
        ui_cfg_t *u = &s_cfg.uis[i];
        if (!u->valid || !u->from_file) {
            continue;
        }
        for (int p = 0; p < u->part_count; p++) {
            ui_part_t *part = &u->parts[p];
            if (part->view != NULL && part->view->source != NULL &&
                part->signal != UI_SIGNAL_NONE) {
                (void)ui_part_refresh_view(part);
            }
        }
    }
}

static void ui_section_finalize(ui_cfg_t *u, const ui_section_t *s, lv_obj_t *parent)
{
    if (s->kind == UI_SEC_CONTAINER) {
        ui_apply_box_style(parent, s);
        return;
    }
    if (s->kind < 0) {
        return;
    }
    if (u->part_count >= SYS_UI_MAX_PARTS) {
        ESP_LOGW(TAG, "ui[%s]: too many objects (max %d)", u->name,
                 SYS_UI_MAX_PARTS);
        return;
    }

    ui_part_t *part = &u->parts[u->part_count];
    memset(part, 0, sizeof(*part));

    int x = s->has_x ? s->x : 0;
    int y = s->has_y ? s->y : 0;
    int w = s->has_w ? s->w : 0;
    int h = s->has_h ? s->h : 0;
    lv_obj_t *o = NULL;

    switch (s->kind) {
    case UI_SEC_RECT: {
        o = lv_obj_create(parent);
        lv_obj_remove_style_all(o);
        lv_obj_clear_flag(o, LV_OBJ_FLAG_SCROLLABLE);
        ui_apply_box_style(o, s);
        lv_obj_set_size(o, (lv_coord_t)(w > 0 ? w : 100),
                        (lv_coord_t)(h > 0 ? h : 50));
        lv_obj_set_pos(o, (lv_coord_t)x, (lv_coord_t)y);
        part->kind = UI_PART_RECT;
        break;
    }
    case UI_SEC_LABEL:
        o = ui_make_label(parent, s, part);
        break;

    case UI_SEC_IMAGE: {
        if (s->src[0] == '\0') {
            ESP_LOGW(TAG, "ui[%s]: [image] missing src", u->name);
            return;
        }
        char path[SYS_PATH_MAX + 16];
        snprintf(path, sizeof(path), SD_MOUNT_POINT "/%s", s->src);
        if (!espimg_load(path, &part->buf)) {
            ESP_LOGE(TAG, "ui[%s]: image %s load failed", u->name, path);
            return;
        }
        if (!img_prepare(&part->buf, w, h, false, false)) {
            img_buf_release(&part->buf);
            return;
        }
        int bpp = img_buf_bpp(&part->buf);
        part->dsc.header.cf = bpp == 3 ? LV_IMG_CF_TRUE_COLOR_ALPHA
                                       : LV_IMG_CF_TRUE_COLOR;
        part->dsc.header.always_zero = 0;
        part->dsc.header.reserved = 0;
        part->dsc.header.w = part->buf.w;
        part->dsc.header.h = part->buf.h;
        part->dsc.data_size = (uint32_t)part->buf.w * part->buf.h * (uint32_t)bpp;
        part->dsc.data = part->buf.data;
        o = lv_img_create(parent);
        lv_img_set_src(o, &part->dsc);
        if (s->zoom != 256) {
            lv_img_set_zoom(o, (uint16_t)s->zoom);
        }
        lv_obj_set_pos(o, (lv_coord_t)x, (lv_coord_t)y);
        part->kind = UI_PART_IMAGE;
        break;
    }
    case UI_SEC_BAR: {
        o = lv_bar_create(parent);
        lv_obj_remove_style_all(o);
        lv_obj_set_style_bg_color(o, lv_color_hex(s->has_bg ? s->bg : 0x333333), 0);
        lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(o, (lv_coord_t)s->radius, 0);
        lv_obj_set_style_bg_color(
            o, lv_color_hex(s->has_ind ? s->ind : 0x4AA3FF), LV_PART_INDICATOR);
        lv_obj_set_style_bg_opa(o, LV_OPA_COVER, LV_PART_INDICATOR);
        lv_obj_set_style_radius(o, (lv_coord_t)s->radius, LV_PART_INDICATOR);
        lv_obj_set_size(o, (lv_coord_t)(w > 0 ? w : 100),
                        (lv_coord_t)(h > 0 ? h : 10));
        lv_obj_set_pos(o, (lv_coord_t)x, (lv_coord_t)y);
        if (s->max != s->min) {
            lv_bar_set_range(o, (int32_t)s->min, (int32_t)s->max);
        }
        lv_bar_set_value(o, (int32_t)s->value, LV_ANIM_OFF);
        part->kind = UI_PART_BAR;
        break;
    }
    case UI_SEC_ARC: {
        o = lv_arc_create(parent);
        int aw = s->line_w > 0 ? s->line_w : 8;
        lv_obj_set_style_bg_opa(o, LV_OPA_TRANSP, 0);
        lv_obj_set_style_arc_width(o, (lv_coord_t)aw, LV_PART_MAIN);
        lv_obj_set_style_arc_color(
            o, lv_color_hex(s->has_bg ? s->bg : 0x333333), LV_PART_MAIN);
        lv_obj_set_style_arc_width(o, (lv_coord_t)aw, LV_PART_INDICATOR);
        lv_obj_set_style_arc_color(
            o, lv_color_hex(s->has_ind ? s->ind : 0x4AA3FF), LV_PART_INDICATOR);
        lv_obj_set_size(o, (lv_coord_t)(w > 0 ? w : 100),
                        (lv_coord_t)(h > 0 ? h : 100));
        lv_obj_set_pos(o, (lv_coord_t)x, (lv_coord_t)y);
        lv_arc_set_bg_angles(o, (uint16_t)s->start_angle,
                             (uint16_t)s->end_angle);
        if (s->max != s->min) {
            lv_arc_set_range(o, (int32_t)s->min, (int32_t)s->max);
        }
        lv_arc_set_value(o, (int32_t)s->value);
        part->kind = UI_PART_ARC;
        break;
    }
    case UI_SEC_LINE: {
        o = lv_line_create(parent);
        int n = s->point_count > 0 ? s->point_count : 0;
        if (n > 0) {
            memcpy(part->points, s->points, sizeof(lv_point_t) * (size_t)n);
            lv_line_set_points(o, part->points, (uint16_t)n);
        }
        lv_obj_set_style_line_color(
            o, lv_color_hex(s->has_color ? s->color : 0xFFFFFF), 0);
        lv_obj_set_style_line_width(
            o, (lv_coord_t)(s->line_w > 0 ? s->line_w : 2), 0);
        lv_obj_set_style_line_rounded(o, s->rounded, 0);
        lv_obj_set_pos(o, (lv_coord_t)x, (lv_coord_t)y);
        part->kind = UI_PART_LINE;
        break;
    }
    case UI_SEC_BUTTON: {
        o = lv_btn_create(parent);
        lv_obj_remove_style_all(o);
        lv_obj_clear_flag(o, LV_OBJ_FLAG_SCROLLABLE);
        ui_apply_box_style(o, s);
        lv_obj_set_size(o, (lv_coord_t)(w > 0 ? w : 80),
                        (lv_coord_t)(h > 0 ? h : 36));
        lv_obj_set_pos(o, (lv_coord_t)x, (lv_coord_t)y);
        if ((s->has_text && s->text[0] != '\0') ||
            s->signal != UI_SIGNAL_NONE) {
            lv_obj_t *lbl = lv_label_create(o);
            lv_obj_set_style_text_font(lbl, ui_font_pick(s->font), 0);
            lv_obj_set_style_text_color(
                lbl, lv_color_hex(s->has_color ? s->color : 0xFFFFFF), 0);
            lv_label_set_text(lbl, s->text);
            lv_obj_center(lbl);
        }
        part->kind = UI_PART_BUTTON;
        break;
    }
    default:
        return;
    }

    if (o == NULL) {
        return;
    }
    if (s->hidden) {
        lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
    }
    if (s->opa < 255) {
        lv_obj_set_style_opa(o, (lv_opa_t)s->opa, 0);
    }
    part->obj = o;
    part->signal = s->signal;
    snprintf(part->fmt, sizeof(part->fmt), "%s", s->has_text ? s->text : "");
    part->binding = s->binding;
    lv_obj_update_layout(o);
    int nominal_w = (s->has_w && s->w > 0) ? s->w : (int)lv_obj_get_width(o);
    int nominal_h = (s->has_h && s->h > 0) ? s->h : (int)lv_obj_get_height(o);
    int pivot_x = x + nominal_w / 2;
    int pivot_y = y + nominal_h / 2;
    u->part_count++;
    if (s->rotate != 0 || s->mirror != 0) {
        ui_part_apply_transform(part, s->rotate, s->mirror, pivot_x, pivot_y);
    }
}

/* 读取并创建 [ui:idx] 的描述文件；容器默认隐藏，等待 su:idx */
static bool ui_parse_desc_file(int idx)
{
    ui_cfg_t *u = &s_cfg.uis[idx];
    char path[SYS_PATH_MAX + 16];
    snprintf(path, sizeof(path), SD_MOUNT_POINT "/%s", u->dir);
    FILE *fp = fopen(path, "r");
    if (fp == NULL) {
        ESP_LOGE(TAG, "ui[%d] '%s': open %s failed: %s",
                 idx, u->name, path, strerror(errno));
        return false;
    }

    /* 描述型界面固定整屏（主配置不再需要 x/y/w/h） */
    lv_obj_t *parent = lv_obj_create(lv_scr_act());
    lv_obj_remove_style_all(parent);
    lv_obj_clear_flag(parent, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_pos(parent, 0, 0);
    lv_obj_set_size(parent, LCD_H_RES, LCD_V_RES);
    lv_obj_add_flag(parent, LV_OBJ_FLAG_HIDDEN);
    u->obj = parent;
    u->from_file = true;
    u->part_count = 0;

    ESP_LOGI(TAG, "ui[%d] '%s': loading %s", idx, u->name, u->dir);

    ui_section_t sec;
    ui_section_init(&sec, UI_SEC_NONE);

    char line[SYS_LINE_MAX];
    while (fgets(line, sizeof(line), fp) != NULL) {
        char *s = trim_ws(line);
        if (*s == '\0' || *s == '#' || *s == ';') {
            continue;
        }
        if (*s == '[') {
            char *close = strchr(s, ']');
            if (close == NULL) {
                continue;
            }
            *close = '\0';
            char *name = trim_ws(s + 1);
            int kind = ui_section_kind(name);
            if (kind == UI_SEC_NONE) {
                ESP_LOGW(TAG, "ui[%s]: unknown section [%s]", u->name, name);
                continue;
            }
            if (sec.kind != UI_SEC_NONE) {
                ui_section_finalize(u, &sec, parent);
            }
            ui_section_init(&sec, kind);
            continue;
        }
        char *eq = strchr(s, '=');
        if (eq == NULL) {
            continue;
        }
        *eq = '\0';
        char *key = trim_ws(s);
        char *val = trim_ws(eq + 1);
        strip_quotes(val);
        ui_section_set(&sec, key, val);
    }
    fclose(fp);
    if (sec.kind != UI_SEC_NONE) {
        ui_section_finalize(u, &sec, parent);
    }

    ESP_LOGI(TAG, "ui[%d] '%s': %d object(s) built", idx, u->name,
             u->part_count);
    return true;
}

static void ui_delete_parts(ui_cfg_t *u)
{
    if (u->obj != NULL) {
        lv_obj_del(u->obj);
        u->obj = NULL;
    }
    for (int i = 0; i < u->part_count; i++) {
        img_buf_release(&u->parts[i].buf);
        ui_part_view_release(&u->parts[i]);
    }
    u->part_count = 0;
    u->from_file = false;
}

/* ==================== ml: 上位机动态 LVGL 组件 ==================== */
/*
 * 语法（字段与 UI 配置规范一致）：
 *   ml:c,<num>,<kind>,(k=v,k=v,...),(<mov>),<lv>,<ak>
 *   ml:k,<num> | ml:k,all
 * kind = label/rect/image/bar/arc/line/button（同描述型 UI 段名）。
 * lab 括号内用 , 或 ; 分隔 key=value，键值与 sdcard/ui 下的描述文件完全相同。
 * mov = none | (line,dx,dy,ms[,delay[,path[,repeat]]])
 *             | (to,x,y,ms[,delay[,path[,repeat]]])
 * path = linear/ease_in/ease_out/ease_in_out/overshoot/bounce/step
 * repeat 省略=1，0 或 -1 = 无限循环
 * lv   = 0（动图图层下面）/ 1（上面）
 * ak   = none | move（移动结束销毁） | ms,<n>（n 毫秒后销毁）
 * 同一个 num 再次 ml:c 视作修改（先删后建）。
 */

static int ml_split(char *s, char **tok, int max)
{
    int n = 0;
    char *p = s;
    while (p != NULL && n < max) {
        tok[n++] = p;
        char *q = strchr(p, ',');
        if (q == NULL) {
            break;
        }
        *q = '\0';
        p = q + 1;
    }
    return n;
}

static char *ml_unwrap(char *s)
{
    s = trim_ws(s);
    if (*s == '(') {
        s++;
        char *close = strrchr(s, ')');
        if (close != NULL) {
            *close = '\0';
        }
    }
    return trim_ws(s);
}

/* 顶层逗号分隔（括号内的逗号不切分），就地修改并把指针推到下一个字段 */
static char *ml_next_field(char **pp)
{
    if (pp == NULL || *pp == NULL) {
        return NULL;
    }
    char *p = *pp;
    while (*p == ' ' || *p == '\t') {
        p++;
    }
    char *start = p;
    int depth = 0;
    for (; *p != '\0'; p++) {
        if (*p == '(') {
            depth++;
        } else if (*p == ')' && depth > 0) {
            depth--;
        } else if (*p == ',' && depth == 0) {
            break;
        }
    }
    if (*p == ',') {
        *p = '\0';
        *pp = p + 1;
    } else {
        *pp = NULL;
    }
    return trim_ws(start);
}

static int ml_path_by_name(const char *s)
{
    if (ascii_ieq(s, "ease_in")) return 1;
    if (ascii_ieq(s, "ease_out")) return 2;
    if (ascii_ieq(s, "ease_in_out")) return 3;
    if (ascii_ieq(s, "overshoot")) return 4;
    if (ascii_ieq(s, "bounce")) return 5;
    if (ascii_ieq(s, "step")) return 6;
    return 0;   /* linear */
}

static float ml_path_apply(int path, float p)
{
    if (p <= 0.0f) {
        return 0.0f;
    }
    if (p >= 1.0f) {
        return 1.0f;
    }
    switch (path) {
    case 1:                     /* ease_in */
        return p * p;
    case 2:                     /* ease_out */
        return 1.0f - (1.0f - p) * (1.0f - p);
    case 3:                     /* ease_in_out */
        return p < 0.5f ? 2.0f * p * p
                        : 1.0f - 2.0f * (1.0f - p) * (1.0f - p);
    case 4: {                   /* overshoot (easeOutBack) */
        float q = p - 1.0f;
        return 1.0f + 2.70158f * q * q * q + 1.70158f * q * q;
    }
    case 5:                     /* bounce */
        if (p < 1.0f / 2.75f) {
            return 7.5625f * p * p;
        } else if (p < 2.0f / 2.75f) {
            p -= 1.5f / 2.75f;
            return 7.5625f * p * p + 0.75f;
        } else if (p < 2.5f / 2.75f) {
            p -= 2.25f / 2.75f;
            return 7.5625f * p * p + 0.9375f;
        }
        p -= 2.625f / 2.75f;
        return 7.5625f * p * p + 0.984375f;
    case 6:                     /* step */
        return p < 1.0f ? 0.0f : 1.0f;
    default:
        return p;
    }
}

static void ml_parse_lab(char *s, ui_section_t *sec)
{
    char *p = s;
    while (p != NULL && *p != '\0') {
        char *tok = p;
        char *q = p;
        while (*q != '\0' && *q != ',' && *q != ';') {
            q++;
        }
        if (*q != '\0') {
            *q = '\0';
            p = q + 1;
        } else {
            p = NULL;
        }
        tok = trim_ws(tok);
        if (*tok == '\0') {
            continue;
        }
        char *eq = strchr(tok, '=');
        if (eq == NULL) {
            continue;
        }
        *eq = '\0';
        char *key = trim_ws(tok);
        char *val = trim_ws(eq + 1);
        strip_quotes(val);
        ui_section_set(sec, key, val);
    }
}

static void ml_parse_mov(char *s, ml_comp_t *c)
{
    c->mov_mode = 0;
    c->mov_ms = 0;
    c->mov_delay = 0;
    c->mov_repeat = 1;
    c->path = 0;

    s = ml_unwrap(s);
    if (*s == '\0' || ascii_ieq(s, "none")) {
        return;
    }
    char *tok[8];
    int n = ml_split(s, tok, 8);
    for (int i = 0; i < n; i++) {
        tok[i] = trim_ws(tok[i]);
    }
    int base = 1;
    if (ascii_ieq(tok[0], "line")) {
        c->mov_mode = 1;
    } else if (ascii_ieq(tok[0], "to")) {
        c->mov_mode = 2;
    } else {
        ESP_LOGW(TAG, "ml: unknown mov '%s' (line|to|none)", tok[0]);
        return;
    }
    long v;
    if (n > base + 0 && parse_long(tok[base + 0], &v)) c->dx = (int)v;
    if (n > base + 1 && parse_long(tok[base + 1], &v)) c->dy = (int)v;
    if (n > base + 2 && parse_long(tok[base + 2], &v) && v >= 0) {
        c->mov_ms = (int)v;
    }
    if (n > base + 3 && parse_long(tok[base + 3], &v) && v >= 0) {
        c->mov_delay = (int)v;
    }
    if (n > base + 4 && tok[base + 4][0] != '\0') {
        c->path = ml_path_by_name(tok[base + 4]);
    }
    if (n > base + 5 && parse_long(tok[base + 5], &v)) {
        c->mov_repeat = (v <= 0) ? 0 : (int)v;   /* 0 = 无限 */
    }
}

static void ml_parse_ak(char *s, ml_comp_t *c)
{
    c->ak_mode = 0;
    c->ak_ms = 0;
    if (s == NULL) {
        return;
    }
    s = ml_unwrap(s);
    if (*s == '\0' || ascii_ieq(s, "none")) {
        return;
    }
    if (ascii_ieq(s, "move") || ascii_ieq(s, "end")) {
        c->ak_mode = 1;
        return;
    }
    if (ascii_ieq_n(s, "ms", 2) && (s[2] == ',' || s[2] == '=')) {
        s += 3;
    }
    long v;
    if (parse_long(s, &v) && v >= 0) {
        c->ak_mode = 2;
        c->ak_ms = (int)v;
    } else {
        ESP_LOGW(TAG, "ml: bad ak '%s' (none|move|ms,<n>)", s);
    }
}

static int ml_find_num(int num)
{
    for (int i = 0; i < SYS_ML_MAX; i++) {
        if (s_ml_comps[i].used && s_ml_comps[i].num == num) {
            return i;
        }
    }
    return -1;
}

static void ml_destroy_slot(int i, const char *why)
{
    if (i < 0 || i >= SYS_ML_MAX || !s_ml_comps[i].used) {
        return;
    }
    ml_comp_t *c = &s_ml_comps[i];
    int num = c->num;
    if (c->obj != NULL) {
        lv_obj_del(c->obj);
    }
    if (c->part.view != NULL && c->part.view->source != NULL) {
        lv_obj_del(c->part.view->source);
    }
    free(c->rows);
    img_buf_release(&c->part.buf);
    ui_part_view_release(&c->part);
    memset(c, 0, sizeof(*c));
    ESP_LOGD(TAG, "ml: destroyed #%d (%s)", num, why != NULL ? why : "cmd");
}

static void ml_clear_all(void)
{
    for (int i = 0; i < SYS_ML_MAX; i++) {
        if (s_ml_comps[i].used) {
            ml_destroy_slot(i, "clear all");
        }
    }
}

static void ml_set_layer(lv_obj_t *o, int lv)
{
    if (lv == 1) {
        lv_obj_move_foreground(o);
        return;
    }
    if (s_anim_img != NULL) {
        int32_t ai = (int32_t)lv_obj_get_index(s_anim_img);
        int32_t oi = (int32_t)lv_obj_get_index(o);
        int32_t target = (oi < ai) ? ai - 1 : ai;
        if (target >= 0) {
            lv_obj_move_to_index(o, target);
        }
    }
}

// (rows,panel,index,slide) keeps ordinary label commands usable on older
// firmware. Here the rectangle owns one clipped multiline label instead.
static void ml_rows_text(ml_rows_t *r)
{
    lv_label_set_text_fmt(r->label, "%s\n%s\n%s\n%s",
                          r->rows[0], r->rows[1], r->rows[2], r->rows[3]);
}

static void ml_rows_update(char *motion, const ui_section_t *sec)
{
    char *fields[5];
    long panel, row, slide;
    if (ml_split(ml_unwrap(motion), fields, 5) != 4 ||
        !parse_long(fields[1], &panel) || panel < 0 || panel >= SYS_ML_MAX ||
        !parse_long(fields[2], &row) || row < 0 || row > 2 ||
        !parse_long(fields[3], &slide) || (slide != 0 && slide != 1)) return;
    int slot = ml_find_num((int)panel);
    if (slot < 0) return;
    ml_comp_t *c = &s_ml_comps[slot];
    if (c->part.kind != UI_PART_RECT || c->part.view || !c->obj) return;
    ml_rows_t *r = c->rows;
    if (!r) {
        const lv_font_t *font = ui_font_pick(sec->font);
        r = heap_caps_calloc(1, sizeof(*r), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!r) return;
        c->rows = r;
        r->pitch = lv_font_get_line_height(font) + 2;
        lv_obj_t *clip = lv_obj_create(c->obj);
        lv_obj_remove_style_all(clip);
        lv_obj_clear_flag(clip, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_OVERFLOW_VISIBLE);
        lv_obj_set_size(clip, lv_pct(100), 3 * r->pitch);
        lv_obj_center(clip);
        r->label = lv_label_create(clip);
        lv_obj_set_style_text_font(r->label, font, 0);
        lv_obj_set_style_text_line_space(r->label, 2, 0);
        lv_obj_set_style_text_color(r->label, lv_color_hex(sec->color), 0);
        lv_obj_set_pos(r->label, 7, -r->pitch);
    }
    if (slide) {
        if (row == 0) r->staged = 0;
        if (r->staged != row) return;
        if (row < 2) {
            strcpy(r->pending[row], sec->text);
            ++r->staged;
            return;
        }
        strcpy(r->rows[0], r->rows[1]);
        strcpy(r->rows[1], r->pending[0]);
        strcpy(r->rows[2], r->pending[1]);
        r->moving = true;
        r->started = xTaskGetTickCount();
        lv_obj_set_y(r->label, 0);
    }
    r->staged = 0;
    strcpy(r->rows[row + 1], sec->text);
    ml_rows_text(r);
    ui_refresh();
}

static bool ml_rows_tick(ml_rows_t *r, TickType_t now)
{
    uint32_t elapsed = (now - r->started) * portTICK_PERIOD_MS;
    float t = elapsed >= 160 ? 1.0f : (float)elapsed / 160.0f;
    int y = -(int)(r->pitch * t * t * (3.0f - 2.0f * t) + 0.5f);
    bool changed = lv_obj_get_style_y(r->label, 0) != y;
    if (changed) lv_obj_set_y(r->label, y);
    if (elapsed >= 160) {
        r->moving = false;
        memset(r->rows[0], 0, sizeof(r->rows[0]));
        ml_rows_text(r);
        return true;
    }
    return changed;
}

static void ml_apply(const char *raw)
{
    if (s_lv_disp == NULL || raw == NULL) {
        return;
    }
    char buf[SYS_ML_CMD_MAX];
    snprintf(buf, sizeof(buf), "%s", raw);
    char *p = buf;
    char *op = ml_next_field(&p);
    if (op == NULL || *op == '\0') {
        ESP_LOGW(TAG, "ml: missing operation (c|k)");
        return;
    }

    // Geometry only. Never echo key input in a diagnostic reply.
    if (ascii_ieq(op, "rows")) {
        long num;
        if (!p || !parse_long(p, &num) || num < 0 || num >= SYS_ML_MAX) return;
        int slot = ml_find_num((int)num);
        ml_rows_t *r = slot < 0 ? NULL : s_ml_comps[slot].rows;
        if (r) network_printf("ml:rows,%ld,%d,%d,%d\n", num, r->pitch,
                              (int)lv_obj_get_style_y(r->label, 0), (int)r->moving);
        else network_printf("ml:rows,%ld,none\n", num);
        return;
    }

    if (ascii_ieq(op, "k") || ascii_ieq(op, "d") || ascii_ieq(op, "del")) {
        char *nums = ml_next_field(&p);
        if (nums == NULL || *nums == '\0') {
            ESP_LOGW(TAG, "ml:k: missing num or all");
            return;
        }
        if (ascii_ieq(nums, "all")) {
            ml_clear_all();
            ui_refresh();
            return;
        }
        long num;
        if (!parse_long(nums, &num) || num < 0 || num >= SYS_ML_MAX) {
            ESP_LOGW(TAG, "ml:k: bad num '%s' (0..%d)", nums, SYS_ML_MAX - 1);
            return;
        }
        int slot = ml_find_num((int)num);
        if (slot >= 0) {
            ml_destroy_slot(slot, "cmd");
            ui_refresh();
        } else {
            ESP_LOGD(TAG, "ml:k #%ld: not found", num);
        }
        return;
    }

    if (!ascii_ieq(op, "c") && !ascii_ieq(op, "create")) {
        ESP_LOGW(TAG, "ml: unknown operation '%s' (c|k)", op);
        return;
    }

    char *num_s = ml_next_field(&p);
    char *kind_s = ml_next_field(&p);
    char *lab_s = ml_next_field(&p);
    char *mov_s = ml_next_field(&p);
    char *lv_s = ml_next_field(&p);
    char *ak_s = p;             /* ak 是最后一个字段，允许内部带逗号 */

    long num;
    if (num_s == NULL || !parse_long(num_s, &num) ||
        num < 0 || num >= SYS_ML_MAX) {
        ESP_LOGW(TAG, "ml:c: bad num '%s' (0..%d)",
                 num_s != NULL ? num_s : "", SYS_ML_MAX - 1);
        return;
    }
    int kind = ui_section_kind(kind_s != NULL ? kind_s : "");
    if (kind == UI_SEC_NONE || kind == UI_SEC_CONTAINER) {
        ESP_LOGW(TAG, "ml:c: bad kind '%s'", kind_s != NULL ? kind_s : "");
        return;
    }

    ui_section_t sec;
    ui_section_init(&sec, kind);
    if (lab_s != NULL && lab_s[0] != '\0') {
        ml_parse_lab(ml_unwrap(lab_s), &sec);
    }

    if (kind == UI_SEC_LABEL && mov_s && ascii_ieq_n(mov_s, "(rows,", 6)) {
        ml_rows_update(mov_s, &sec);
        return;
    }

    ml_comp_t spec;
    memset(&spec, 0, sizeof(spec));
    spec.mov_repeat = 1;
    if (mov_s != NULL && mov_s[0] != '\0') {
        ml_parse_mov(mov_s, &spec);
    }
    int lv = 0;
    if (lv_s != NULL && lv_s[0] != '\0') {
        long v;
        if (parse_long(lv_s, &v) && (v == 0 || v == 1)) {
            lv = (int)v;
        } else {
            ESP_LOGW(TAG, "ml:c: bad lv '%s' (0|1)", lv_s);
        }
    }
    ml_parse_ak(ak_s, &spec);

    /* 建对象：复用描述型 UI 的解析/样式逻辑 */
    ui_cfg_t *tmp = &s_ml_build;
    memset(tmp, 0, sizeof(*tmp));
    snprintf(tmp->name, sizeof(tmp->name), "ml%ld", num);
    ui_section_finalize(tmp, &sec, lv_scr_act());
    if (tmp->part_count < 1 || tmp->parts[0].obj == NULL) {
        ESP_LOGE(TAG, "ml:c #%ld: build failed", num);
        return;
    }

    /* 同标号视作修改；槽位满时淘汰最旧 */
    int slot = ml_find_num((int)num);
    if (slot >= 0) {
        ml_destroy_slot(slot, "modify");
    }
    slot = -1;
    for (int i = 0; i < SYS_ML_MAX; i++) {
        if (!s_ml_comps[i].used) {
            slot = i;
            break;
        }
    }
    if (slot < 0) {
        TickType_t oldest = 0;
        for (int i = 0; i < SYS_ML_MAX; i++) {
            if (slot < 0 || (int32_t)(s_ml_comps[i].born_tick - oldest) < 0) {
                oldest = s_ml_comps[i].born_tick;
                slot = i;
            }
        }
        ml_destroy_slot(slot, "slot full, evict oldest");
    }

    ml_comp_t *c = &s_ml_comps[slot];
    memset(c, 0, sizeof(*c));
    c->used = true;
    c->num = (int)num;
    c->obj = tmp->parts[0].obj;
    c->part = tmp->parts[0];
    tmp->part_count = 0;        /* 所有权转移给 ml 槽位 */
    if (c->part.kind == UI_PART_LINE) {
        /* lv_line 直接引用点数组，复制后必须重新指向新位置 */
        lv_line_set_points(c->obj, c->part.points,
                           (uint16_t)sec.point_count);
    }
    c->lv = lv;
    c->mov_mode = spec.mov_mode;
    c->mov_ms = spec.mov_ms;
    c->mov_delay = spec.mov_delay;
    c->mov_repeat = spec.mov_repeat;
    c->path = spec.path;
    c->ak_mode = spec.ak_mode;
    c->ak_ms = spec.ak_ms;
    c->dx = spec.dx;
    c->dy = spec.dy;
    /* set_pos 写的是样式属性，coords 要等布局后才有效；to 的基准坐标需要它 */
    lv_obj_update_layout(c->obj);
    c->base_x = lv_obj_get_x(c->obj);
    c->base_y = lv_obj_get_y(c->obj);
    c->last_tx = INT_MIN;
    c->last_ty = INT_MIN;
    c->born_tick = xTaskGetTickCount();
    c->start_tick = c->born_tick + pdMS_TO_TICKS(c->mov_delay);
    c->expire_tick = 0;
    if (c->ak_mode == 1 && c->mov_mode != 0 && c->mov_ms > 0 &&
        c->mov_repeat > 0) {
        uint32_t total = (uint32_t)c->mov_delay +
                         (uint32_t)c->mov_ms * (uint32_t)c->mov_repeat;
        c->expire_tick = c->born_tick + pdMS_TO_TICKS(total);
    } else if (c->ak_mode == 2) {
        c->expire_tick = c->born_tick + pdMS_TO_TICKS((uint32_t)c->ak_ms);
    }

    ml_set_layer(c->obj, lv);
    ui_refresh();

    ESP_LOGD(TAG, "ml:c #%ld '%s' at (%d,%d) lv=%d mov=%s ms=%d%s%s",
             num, kind_s, c->base_x, c->base_y, lv,
             c->mov_mode == 2 ? "to" : (c->mov_mode == 1 ? "line" : "none"),
             c->mov_ms, c->expire_tick ? " ak" : "",
             c->part.obj != NULL ? "" : " (no obj)");
}

/* 渲染循环每轮推进：位移 + ak 到期销毁（不依赖 lv_anim/lv_timer） */
static void ml_tick(void)
{
    if (s_lv_disp == NULL) {
        return;
    }
    TickType_t now = xTaskGetTickCount();
    bool dirty = false;

    for (int i = 0; i < SYS_ML_MAX; i++) {
        ml_comp_t *c = &s_ml_comps[i];
        if (!c->used) {
            continue;
        }
        if (c->expire_tick != 0 &&
            (int32_t)(now - c->expire_tick) >= 0) {
            ml_destroy_slot(i, "ak");
            dirty = true;
            continue;
        }
        if (c->rows && c->rows->moving && ml_rows_tick(c->rows, now)) dirty = true;
        if (c->mov_mode == 0 || c->mov_ms <= 0 || c->obj == NULL) {
            continue;
        }
        if ((int32_t)(now - c->start_tick) < 0) {
            continue;           /* mov delay 未到 */
        }

        uint32_t elapsed = (uint32_t)(now - c->start_tick) *
                           (uint32_t)portTICK_PERIOD_MS;
        uint32_t cycle;
        if (c->mov_repeat > 0) {
            uint32_t total = (uint32_t)c->mov_ms *
                             (uint32_t)c->mov_repeat;
            cycle = (elapsed >= total) ? (uint32_t)c->mov_ms
                                       : (elapsed % (uint32_t)c->mov_ms);
        } else {
            cycle = elapsed % (uint32_t)c->mov_ms;
        }
        float p = ml_path_apply(c->path,
                                (float)cycle / (float)c->mov_ms);
        int ddx = (c->mov_mode == 2) ? (c->dx - c->base_x) : c->dx;
        int ddy = (c->mov_mode == 2) ? (c->dy - c->base_y) : c->dy;
        int tx = (int)((float)ddx * p + (ddx >= 0 ? 0.5f : -0.5f));
        int ty = (int)((float)ddy * p + (ddy >= 0 ? 0.5f : -0.5f));
        if (tx != c->last_tx || ty != c->last_ty) {
            lv_obj_set_style_translate_x(c->obj, (lv_coord_t)tx, 0);
            lv_obj_set_style_translate_y(c->obj, (lv_coord_t)ty, 0);
            c->last_tx = tx;
            c->last_ty = ty;
            dirty = true;
        }
    }
    if (dirty) {
        ui_refresh();
    }
}

static const char *ui_signal_name(uint8_t signal)
{
    switch (signal) {
    case UI_SIGNAL_CPU: return "CPU";
    case UI_SIGNAL_RAM: return "RAM";
    case UI_SIGNAL_PSRAM: return "PSRAM";
    case UI_SIGNAL_FLASH: return "Flash";
    case UI_SIGNAL_WIFI: return "Wi-Fi";
    default: return "";
    }
}

static int ui_signal_usage(size_t total, size_t free_bytes)
{
    if (total == 0 || free_bytes >= total) {
        return 0;
    }
    return (int)(((uint64_t)(total - free_bytes) * 100 + total / 2) / total);
}

/* 一次采样覆盖双核：空闲任务的运行时间相对经过时间越多，CPU 越空闲。 */
static void ui_signal_sample_metrics(void)
{
    int64_t now_us = esp_timer_get_time();
    uint32_t idle0 = (uint32_t)ulTaskGetIdleRunTimeCounterForCore(0);
    uint32_t idle1 = (uint32_t)ulTaskGetIdleRunTimeCounterForCore(1);
    if (!s_signal_cpu_primed) {
        s_signal_cpu_primed = true;
        s_signal_idle[0] = idle0;
        s_signal_idle[1] = idle1;
        s_signal_last_us = now_us;
        s_signal_value[UI_SIGNAL_CPU] = 0;
    } else if (now_us - s_signal_last_us >= 1000000) {
        uint64_t elapsed_us = (uint64_t)(now_us - s_signal_last_us);
        uint64_t idle_us = (uint64_t)(uint32_t)(idle0 - s_signal_idle[0]) +
                           (uint64_t)(uint32_t)(idle1 - s_signal_idle[1]);
        uint64_t total_us = elapsed_us * 2;
        uint64_t busy_us = total_us > idle_us ? total_us - idle_us : 0;
        if (busy_us > total_us) busy_us = total_us;
        s_signal_value[UI_SIGNAL_CPU] =
            total_us ? (int)((busy_us * 100 + total_us / 2) / total_us) : 0;
        s_signal_idle[0] = idle0;
        s_signal_idle[1] = idle1;
        s_signal_last_us = now_us;
    }

    size_t ram_total = heap_caps_get_total_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    size_t ram_free = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    size_t psram_total = heap_caps_get_total_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    size_t psram_free = heap_caps_get_free_size(MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    s_signal_value[UI_SIGNAL_RAM] = ui_signal_usage(ram_total, ram_free);
    s_signal_value[UI_SIGNAL_PSRAM] = ui_signal_usage(psram_total, psram_free);

    static bool flash_ready;
    if (!flash_ready) {
        flash_ready = true;
        const esp_partition_t *part = esp_ota_get_running_partition();
        if (part != NULL && part->size > 0) {
            esp_partition_pos_t pos = {
                .offset = (uint32_t)part->address,
                .size = (uint32_t)part->size,
            };
            esp_image_metadata_t meta = {0};
            if (esp_image_get_metadata(&pos, &meta) == ESP_OK && meta.image_len > 0) {
                s_signal_flash_percent =
                    (int)(((uint64_t)meta.image_len * 100 + part->size / 2) / part->size);
                if (s_signal_flash_percent > 100) s_signal_flash_percent = 100;
            }
        }
    }
    s_signal_value[UI_SIGNAL_FLASH] = s_signal_flash_percent;

    int rssi = network_wifi_rssi();
    int wifi = rssi <= -100 ? 0 : rssi >= -50 ? 100 : (rssi + 100) * 2;
    s_signal_value[UI_SIGNAL_WIFI] = wifi;
}

static void ui_signal_format_text(const ui_signal_widget_t *w, char *out,
                                  size_t cap, const struct tm *tmv)
{
    if (cap == 0) {
        return;
    }
    if (w->signal == UI_SIGNAL_CLOCK) {
        if (tmv->tm_year < 120) {
            snprintf(out, cap, "--:--");
        } else if (strftime(out, cap, w->fmt, tmv) <= 0) {
            out[0] = '\0';
        }
        return;
    }

    const char *fmt = w->fmt[0] != '\0' ? w->fmt : "{name} {value}%";
    const char *name = ui_signal_name(w->signal);
    char number[16];
    snprintf(number, sizeof(number), "%d", s_signal_value[w->signal]);
    size_t used = 0;
    const char *p = fmt;
    while (*p != '\0' && used + 1 < cap) {
        const char *insert = NULL;
        size_t skip = 0;
        if (strncmp(p, "{value}", 7) == 0) {
            insert = number;
            skip = 7;
        } else if (strncmp(p, "{name}", 6) == 0) {
            insert = name;
            skip = 6;
        }
        if (insert != NULL) {
            size_t len = strlen(insert);
            if (len > cap - 1 - used) len = cap - 1 - used;
            memcpy(out + used, insert, len);
            used += len;
            p += skip;
        } else {
            out[used++] = *p++;
        }
    }
    out[used] = '\0';
}

/* 重新收集信号控件；对象删除后重建，避免留下悬空指针。 */
static void ui_signal_registry_rebuild(void)
{
    s_signal_widget_count = 0;
    if (s_signal_widgets == NULL) {
        s_signal_widgets = heap_caps_calloc(SYS_SIGNAL_WIDGETS,
                                            sizeof(*s_signal_widgets),
                                            IMAGE_MEMORY_CAPS);
        if (s_signal_widgets == NULL) {
            ESP_LOGE(TAG, "signal widgets alloc failed");
            return;
        }
    }
    for (int i = 0; i < SYS_MAX_UIS; i++) {
        ui_cfg_t *u = &s_cfg.uis[i];
        if (!u->valid || !u->from_file) {
            continue;
        }
        for (int p = 0; p < u->part_count; p++) {
            ui_part_t *part = &u->parts[p];
            if (part->signal == UI_SIGNAL_NONE || part->obj == NULL) {
                continue;
            }
            lv_obj_t *control = part->view != NULL ? part->view->source : part->obj;
            lv_obj_t *target = NULL;
            if (part->kind == UI_PART_LABEL) {
                target = control;
            } else if (part->kind == UI_PART_BUTTON) {
                target = lv_obj_get_child(control, 0);
            } else if (part->kind == UI_PART_BAR || part->kind == UI_PART_ARC) {
                target = control;
            } else {
                continue;
            }
            if (target == NULL || part->signal > UI_SIGNAL_WIFI) {
                continue;
            }
            if (s_signal_widget_count >= SYS_SIGNAL_WIDGETS) {
                ESP_LOGW(TAG, "signal widgets > %d, extra ignored", SYS_SIGNAL_WIDGETS);
                return;
            }
            ui_signal_widget_t *w = &s_signal_widgets[s_signal_widget_count++];
            w->obj = target;
            w->kind = (uint8_t)part->kind;
            w->signal = part->signal;
            snprintf(w->fmt, sizeof(w->fmt), "%s", part->fmt);
        }
    }
    if (s_signal_widget_count == 0) {
        s_signal_cpu_primed = false;
    } else if (!s_signal_cpu_primed) {
        ui_signal_sample_metrics();
    }
    ui_signal_refresh(false);
}

static void ui_signal_refresh(bool force)
{
    if (s_signal_widget_count == 0) {
        return;
    }
    time_t now = time(NULL);
    struct tm tmv;
    localtime_r(&now, &tmv);
    for (int i = 0; i < s_signal_widget_count; i++) {
        ui_signal_widget_t *w = &s_signal_widgets[i];
        if (w->signal == UI_SIGNAL_CLOCK) {
            if (!s_rtc_enabled && !force) {
                continue;
            }
        }
        if (w->kind == UI_PART_LABEL || w->kind == UI_PART_BUTTON) {
            char buf[96];
            ui_signal_format_text(w, buf, sizeof(buf), &tmv);
            lv_label_set_text(w->obj, buf);
        } else if (w->kind == UI_PART_BAR) {
            lv_bar_set_value(w->obj, s_signal_value[w->signal], LV_ANIM_OFF);
        } else if (w->kind == UI_PART_ARC) {
            lv_arc_set_value(w->obj, s_signal_value[w->signal]);
        }
    }
    ui_transforms_refresh();
}

/* 渲染任务每轮调用：时钟跨秒刷新，设备指标每秒采样。 */
static void ui_signal_tick(void)
{
    if (s_signal_widget_count == 0) {
        return;
    }
    int64_t now_sec = (int64_t)time(NULL);
    int64_t now_us = esp_timer_get_time();
    bool clock_due = s_rtc_enabled && now_sec != s_signal_last_sec;
    bool metrics_due = !s_signal_cpu_primed ||
                       now_us - s_signal_last_us >= 1000000;
    if (!clock_due && !metrics_due) {
        return;
    }
    if (clock_due) {
        s_signal_last_sec = now_sec;
    }
    if (metrics_due) {
        ui_signal_sample_metrics();
    }
    ui_signal_refresh(false);
}

/* 把当前已渲染整屏复制到独立 PSRAM 像素，供叠加动画作为冻结底图。 */
static bool overlay_capture(void)
{
    s_overlay_captured = false;
    if (s_lv_disp == NULL || s_lcd_fb == NULL) {
        return false;
    }
    ui_refresh();
    lv_refr_now(s_lv_disp);
    ui_flush_pending();
    if (s_overlay_pixels == NULL) {
        s_overlay_pixels = heap_caps_malloc(LCD_H_RES * LCD_V_RES * sizeof(uint16_t),
                                            IMAGE_MEMORY_CAPS);
        if (s_overlay_pixels == NULL) {
            ESP_LOGW(TAG, "overlay: no PSRAM for %u byte backdrop",
                     (unsigned)(LCD_H_RES * LCD_V_RES * sizeof(uint16_t)));
            return false;
        }
    }
    memcpy(s_overlay_pixels, s_lcd_fb, LCD_H_RES * LCD_V_RES * sizeof(uint16_t));
    s_overlay_captured = true;
    return true;
}

static void overlay_activate(void)
{
    if (!s_overlay_captured || s_overlay_pixels == NULL) {
        return;
    }
    if (s_overlay_img == NULL) {
        s_overlay_img = lv_img_create(lv_scr_act());
        s_overlay_dsc.header.cf = LV_IMG_CF_TRUE_COLOR;
        s_overlay_dsc.header.always_zero = 0;
        s_overlay_dsc.header.reserved = 0;
        s_overlay_dsc.header.w = LCD_H_RES;
        s_overlay_dsc.header.h = LCD_V_RES;
        s_overlay_dsc.data_size = LCD_H_RES * LCD_V_RES * sizeof(uint16_t);
        s_overlay_dsc.data = (const uint8_t *)s_overlay_pixels;
        lv_img_set_src(s_overlay_img, &s_overlay_dsc);
        lv_obj_set_pos(s_overlay_img, 0, 0);
    } else {
        lv_img_set_src(s_overlay_img, &s_overlay_dsc);
    }
    lv_obj_clear_flag(s_overlay_img, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_background(s_overlay_img);
    lv_obj_invalidate(s_overlay_img);
    s_overlay_captured = false;
    ESP_LOGI(TAG, "overlay: backdrop frozen (%d/%d layers kept underneath)",
             (int)SYS_MAX_UIS, (int)SYS_MAX_IMAGES);
}

static void overlay_hide(void)
{
    s_overlay_captured = false;
    if (s_overlay_img != NULL) {
        lv_obj_add_flag(s_overlay_img, LV_OBJ_FLAG_HIDDEN);
    }
}

/* 选择性地隐藏显示层；缓存、资源索引和动态组件都保留，便于再次显示。 */
static void composition_clear_mask(uint8_t mask)
{
    if (mask & CLEAR_MASK_ANIM) {
        overlay_hide();
        if (s_anim_img != NULL) {
            anim_stop_playing(true);
        }
    }
    if (mask & CLEAR_MASK_UI) {
        for (int i = 0; i < SYS_MAX_UIS; i++) {
            if (s_cfg.uis[i].obj != NULL) {
                lv_obj_add_flag(s_cfg.uis[i].obj, LV_OBJ_FLAG_HIDDEN);
            }
        }
    }
    if (mask & CLEAR_MASK_IMG) {
        for (int i = 0; i < SYS_MAX_IMAGES; i++) {
            if (s_cfg.images[i].obj != NULL) {
                lv_obj_add_flag(s_cfg.images[i].obj, LV_OBJ_FLAG_HIDDEN);
            }
        }
    }
}

/* 显式 ov=0 时替换画面：隐藏旧显示层，停止旧动画（不卸载缓存）。 */
static void composition_clear(void)
{
    composition_clear_mask(CLEAR_MASK_ANIM | CLEAR_MASK_IMG | CLEAR_MASK_UI);
}

static void ui_show_index(int idx, bool lv_set, int lv, int x, int y,
                          bool overlay, bool overlay_set)
{
    if (!s_cfg.loaded || idx < 0 || idx >= SYS_MAX_UIS ||
        !s_cfg.uis[idx].valid) {
        ESP_LOGW(TAG, "su:%d: unknown ui index", idx);
        return;
    }
    ui_cfg_t *u = &s_cfg.uis[idx];
    if (u->obj == NULL && !ui_build_one(idx)) {
        ESP_LOGE(TAG, "su:%d: build failed", idx);
        return;
    }

    int level = lv_set ? lv : u->lv;
    if (level < 0 || level > 1) {
        ESP_LOGW(TAG, "su:%d: bad lv %d (0/1), use 0", idx, level);
        level = 0;
    }

    if (overlay_set && overlay) {
        /* ov=1：保留其他控件（含运行中的动画），当前界面叠到最前。 */
        lv_obj_clear_flag(u->obj, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_pos(u->obj, x, y);
        lv_obj_move_foreground(u->obj);
    } else if (overlay_set) {
        /* 显式 ov=0：替换画面；界面层独占显示，位置为扩展参数。 */
        composition_clear();
        lv_obj_clear_flag(u->obj, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_pos(u->obj, x, y);
        lv_obj_move_foreground(u->obj);
    } else {
        /* 旧 su:<idx>[,lv]：保持互斥界面与动图上下层旧行为。 */
        overlay_hide();
        for (int i = 0; i < SYS_MAX_UIS; i++) {
            ui_cfg_t *o = &s_cfg.uis[i];
            if (i == idx || !o->valid || !o->from_file || o->obj == NULL) {
                continue;
            }
            lv_obj_add_flag(o->obj, LV_OBJ_FLAG_HIDDEN);
        }
        lv_obj_clear_flag(u->obj, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_pos(u->obj, 0, 0);

        /* lv=1 在最前（动图上面）；lv=0 放到动图图层正下方。 */
        if (level == 1) {
            lv_obj_move_foreground(u->obj);
        } else if (s_anim_img != NULL) {
            int32_t ai = (int32_t)lv_obj_get_index(s_anim_img);
            int32_t ui_i = (int32_t)lv_obj_get_index(u->obj);
            int32_t target = (ui_i < ai) ? ai - 1 : ai;
            lv_obj_move_to_index(u->obj, target);
        }
    }

    ui_signal_refresh(s_rtc_enabled);
    /* LVGL 刷新定时器可能还没到期：强制整屏渲染，保证 su 立即上屏 */
    ui_refresh();
    lv_obj_invalidate(lv_scr_act());
    lv_refr_now(s_lv_disp);
    ui_flush_pending();

    ESP_LOGI(TAG, "show ui[%d] '%s' (%d object(s), %s) lv=%d (%s animation) pos=(%d,%d) mode=%s",
             idx, u->name[0] != '\0' ? u->name : (u->from_file ? u->dir : u->lab),
             u->part_count, u->from_file ? "file" : "label",
             level, level ? "above" : "below", x, y,
             !overlay_set ? "legacy" : overlay ? "overlay" : "replace");
    if (u->from_file && s_anim_img != NULL) {
        ESP_LOGI(TAG, "z-order: ui index=%u, anim index=%u (larger = front)",
                 (unsigned)lv_obj_get_index(u->obj),
                 (unsigned)lv_obj_get_index(s_anim_img));
    }

    if (u->from_file) {
        lv_area_t a;
        lv_obj_get_coords(u->obj, &a);
        int inside = 0;
        uint32_t sum = 0;
        for (int y = a.y1; y <= a.y2; y++) {
            if (y < 0 || y >= LCD_V_RES) continue;
            for (int x = a.x1; x <= a.x2; x++) {
                if (x < 0 || x >= LCD_H_RES) continue;
                uint16_t px = s_lcd_fb[y * LCD_H_RES + x];
                if (px != 0) inside++;
                sum = sum * 31u + px;
            }
        }
        ESP_LOGI(TAG, "ui check[%d]: (%d,%d)-(%d,%d), nonblack=%d sum=%08x",
                 idx, a.x1, a.y1, a.x2, a.y2, inside, (unsigned)sum);
    }
    ui_log_mem("su");
}

/* 删除配置生成的 LVGL 控件并释放静态图片缓冲（动画缓存单独释放） */
static void ui_delete_dynamic(void)
{
    if (s_lv_disp == NULL) {
        return;
    }
    if (s_anim_img != NULL) {
        lv_obj_del(s_anim_img);
        s_anim_img = NULL;
    }
    if (s_overlay_img != NULL) {
        lv_obj_del(s_overlay_img);
        s_overlay_img = NULL;
    }
    free(s_overlay_pixels);
    s_overlay_pixels = NULL;
    s_overlay_captured = false;
    memset(&s_overlay_dsc, 0, sizeof(s_overlay_dsc));
    /* 上位机动态组件随配置重建一起清掉（对象挂在 scr 上，不会自动删） */
    ml_clear_all();
    for (int i = 0; i < SYS_MAX_IMAGES; i++) {
        image_cfg_t *im = &s_cfg.images[i];
        if (im->obj != NULL) {
            lv_obj_del(im->obj);
            im->obj = NULL;
        }
        img_buf_release(&im->buf);
    }
    for (int i = 0; i < SYS_MAX_UIS; i++) {
        ui_delete_parts(&s_cfg.uis[i]);
    }
    ui_signal_registry_rebuild();
}

/* 加载并创建单个 [img:X]（pl:img 也用它重建被 ul 卸载的图片） */
static bool image_build_one(int i)
{
    if (i < 0 || i >= SYS_MAX_IMAGES) {
        return false;
    }
    image_cfg_t *im = &s_cfg.images[i];
    if (!im->valid) {
        return false;
    }
    if (im->obj != NULL) {
        return true;
    }

    char path[SYS_PATH_MAX + 8];
    image_resolve_path(im, path, sizeof(path));
    if (!espimg_load(path, &im->buf)) {
        ESP_LOGE(TAG, "image[%d] '%s' load failed", i, im->name);
        return false;
    }
    if (!img_prepare(&im->buf, im->w, im->h, false, false)) {
        im->valid = false;
        img_buf_release(&im->buf);
        return false;
    }
    int bpp = img_buf_bpp(&im->buf);
    im->dsc.header.cf = bpp == 3 ? LV_IMG_CF_TRUE_COLOR_ALPHA
                                 : LV_IMG_CF_TRUE_COLOR;
    im->dsc.header.always_zero = 0;
    im->dsc.header.reserved = 0;
    im->dsc.header.w = im->buf.w;
    im->dsc.header.h = im->buf.h;
    im->dsc.data_size = (uint32_t)im->buf.w * im->buf.h * (uint32_t)bpp;
    im->dsc.data = im->buf.data;

    im->obj = lv_img_create(lv_scr_act());
    lv_img_set_src(im->obj, &im->dsc);
    int x = im->x != INT_MIN ? im->x : (LCD_H_RES - (int)im->buf.w) / 2;
    int y = im->y != INT_MIN ? im->y : (LCD_V_RES - (int)im->buf.h) / 2;
    lv_obj_set_pos(im->obj, x, y);
    if (!im->visible) {
        lv_obj_add_flag(im->obj, LV_OBJ_FLAG_HIDDEN);
    }
    ESP_LOGI(TAG, "image[%d] '%s' -> (%d,%d) %ux%u",
             i, im->name, x, y, im->buf.w, im->buf.h);
    return true;
}

/* pl:img 扩展参数：重新读原图、按运行时尺寸/镜像缩放，显示在最前。
 * 只在命令带扩展字段时调用，原本的 pl:img,<idx> 仍仅预载。 */
static bool image_show_runtime(const sys_cmd_t *cmd)
{
    int i = cmd->res_num;
    if (i < 0 || i >= SYS_MAX_IMAGES || !s_cfg.images[i].valid) {
        ESP_LOGW(TAG, "pl:img,%d: invalid index", i);
        return false;
    }
    image_cfg_t *im = &s_cfg.images[i];
    if (im->obj != NULL) {
        lv_obj_del(im->obj);
        im->obj = NULL;
    }
    img_buf_release(&im->buf);
    if (!cmd->overlay) {
        composition_clear();
    }

    char path[SYS_PATH_MAX + 8];
    image_resolve_path(im, path, sizeof(path));
    if (!espimg_load(path, &im->buf)) {
        ESP_LOGE(TAG, "image[%d] '%s' runtime load failed", i, im->name);
        return false;
    }
    int w = cmd->w > 0 ? cmd->w : im->w;
    int h = cmd->h > 0 ? cmd->h : im->h;
    if (!img_prepare(&im->buf, w, h, cmd->mirror_x, cmd->mirror_y)) {
        img_buf_release(&im->buf);
        return false;
    }
    int bpp = img_buf_bpp(&im->buf);
    im->dsc.header.cf = bpp == 3 ? LV_IMG_CF_TRUE_COLOR_ALPHA
                                 : LV_IMG_CF_TRUE_COLOR;
    im->dsc.header.always_zero = 0;
    im->dsc.header.reserved = 0;
    im->dsc.header.w = im->buf.w;
    im->dsc.header.h = im->buf.h;
    im->dsc.data_size = (uint32_t)im->buf.w * im->buf.h * (uint32_t)bpp;
    im->dsc.data = im->buf.data;
    im->obj = lv_img_create(lv_scr_act());
    lv_img_set_src(im->obj, &im->dsc);
    int px = cmd->x != INT_MIN ? cmd->x :
             (im->x != INT_MIN ? im->x : (LCD_H_RES - (int)im->buf.w) / 2);
    int py = cmd->y != INT_MIN ? cmd->y :
             (im->y != INT_MIN ? im->y : (LCD_V_RES - (int)im->buf.h) / 2);
    lv_obj_set_pos(im->obj, px, py);
    lv_obj_move_foreground(im->obj);
    lv_obj_invalidate(im->obj);
    ESP_LOGI(TAG, "show img[%d] '%s' pos=(%d,%d) %ux%u mirror=%s%s%s",
             i, im->name, px, py, im->buf.w, im->buf.h,
             cmd->mirror_x ? (cmd->mirror_y ? "xy" : "x") :
             (cmd->mirror_y ? "y" : "none"),
             cmd->overlay ? " overlay" : " replace",
             cmd->w > 0 || cmd->h > 0 ? " scaled" : "");
    return true;
}

/* 创建单个 [ui:X]（描述文件或旧 lab 标签）；pl:ui 也用它重建 */
static bool ui_build_one(int i)
{
    if (i < 0 || i >= SYS_MAX_UIS) {
        return false;
    }
    ui_cfg_t *u = &s_cfg.uis[i];
    if (!u->valid) {
        return false;
    }
    if (u->obj != NULL) {
        return true;
    }
    if (u->dir[0] != '\0') {
        bool ok = ui_parse_desc_file(i);
        ui_signal_registry_rebuild();
        return ok;
    }

    /* 旧写法：顶部居中的固定文本框（主配置不再带坐标/尺寸） */
    u->obj = lv_label_create(lv_scr_act());
    lv_label_set_text(u->obj, u->lab);
    ui_style_box(u->obj);
    lv_obj_align(u->obj, LV_ALIGN_TOP_MID, 0, 2);
    ESP_LOGI(TAG, "ui[%d] '%s' label at top-center", i, u->lab);
    return true;
}

/* LVGL 内部堆用量（48KB 静态池）：验证 ul/su 后完全释放与碎片情况 */
static void ui_log_mem(const char *what)
{
    lv_mem_monitor_t mon;
    lv_mem_monitor(&mon);
    ESP_LOGI(TAG, "LVGL mem [%s]: free %u/%u B, used %u%%, frag %u%%",
             what, (unsigned)mon.free_size, (unsigned)mon.total_size,
             (unsigned)mon.used_pct, (unsigned)mon.frag_pct);
}

/* S: -> /sdcard/fonts 自检：读 fonts/selftest.txt；失败不锁死，下次 reload 重试 */
static void lv_fs_selftest(void)
{
#if LV_USE_FS_POSIX
    static bool done;
    if (done) {
        return;
    }
    lv_fs_file_t f;
    lv_fs_res_t res = lv_fs_open(&f, "S:/selftest.txt", LV_FS_MODE_RD);
    if (res != LV_FS_RES_OK) {
        ESP_LOGW(TAG, "LVGL FS S: open S:/selftest.txt failed (%d); "
                 "check /sdcard/fonts", (int)res);
        return;
    }
    char buf[64];
    uint32_t br = 0;
    res = lv_fs_read(&f, buf, sizeof(buf) - 1, &br);
    lv_fs_close(&f);
    if (res != LV_FS_RES_OK) {
        ESP_LOGW(TAG, "LVGL FS S: read failed (%d)", (int)res);
        return;
    }
    if (br > sizeof(buf) - 1) {
        br = sizeof(buf) - 1;
    }
    buf[br] = '\0';
    ESP_LOGI(TAG, "LVGL FS S: -> %s OK, read %u B: '%s'",
             LV_FS_POSIX_PATH, (unsigned)br, buf);
    done = true;
#else
    ESP_LOGW(TAG, "LVGL FS: LV_USE_FS_POSIX not enabled");
#endif
}

static void ui_build_from_config(void)
{
    ui_set_screen_style();

    /* 静态图片层（LVGL lv_img），按配置顺序 */
    for (int i = 0; i < SYS_MAX_IMAGES; i++) {
        image_build_one(i);
    }

    /* 动画图片控件（默认隐藏，sa 指令时才显示） */
    s_anim_img = lv_img_create(lv_scr_act());
    lv_obj_add_flag(s_anim_img, LV_OBJ_FLAG_HIDDEN);

    /* UI 文本框/标签层；描述型界面按需加载：su / pl:ui / [always] 才创建 */
    for (int i = 0; i < SYS_MAX_UIS; i++) {
        if (s_cfg.uis[i].from_file) {
            continue;
        }
        ui_build_one(i);
    }

    lv_obj_invalidate(lv_scr_act());
    ui_refresh();
    ui_log_mem("boot");
}

static void ui_init(void)
{
    lv_init();

#if LV_USE_FS_POSIX
    /* LVGL 文件系统：S:/xxx -> /sdcard/fonts/xxx（SD 由 newlib VFS 提供） */
    lv_fs_posix_init();
    ESP_LOGI(TAG, "LVGL FS: drive 'S' -> %s", LV_FS_POSIX_PATH);
#endif

    static lv_disp_draw_buf_t draw_buf;
    lv_disp_draw_buf_init(&draw_buf, s_lcd_fb, NULL, LCD_DRAW_PIXELS);

    static lv_disp_drv_t disp_drv;
    lv_disp_drv_init(&disp_drv);
    disp_drv.hor_res = LCD_H_RES;
    disp_drv.ver_res = LCD_V_RES;
    disp_drv.flush_cb = ui_flush_cb;
    disp_drv.draw_buf = &draw_buf;
    disp_drv.direct_mode = 1;
    s_lv_disp = lv_disp_drv_register(&disp_drv);
    if (s_lv_disp == NULL) {
        ESP_LOGE(TAG, "LVGL display register failed");
        return;
    }

    lv_timer_set_period(_lv_disp_get_refr_timer(s_lv_disp), 16);
    ui_set_screen_style();

    esp_timer_create_args_t tick_args = {
        .callback = ui_tick_cb,
        .name = "lv_tick",
    };
    if (esp_timer_create(&tick_args, &s_lv_tick_timer) == ESP_OK) {
        esp_timer_start_periodic(s_lv_tick_timer, 5000);
    }

    // splash_show() forces the first refresh with the logo already in place.
    lv_obj_invalidate(lv_scr_act());
    ESP_LOGI(TAG, "LVGL %d.%d.%d ready", LVGL_VERSION_MAJOR,
             LVGL_VERSION_MINOR, LVGL_VERSION_PATCH);
}

/* 自检：统计每个 [ui:X] 覆盖区域内的非黑像素，确认标签实际渲染 */
static void ui_debug_stats(void)
{
    if (s_lv_disp == NULL) {
        return;
    }
    for (int i = 0; i < SYS_MAX_UIS; i++) {
        ui_cfg_t *u = &s_cfg.uis[i];
        if (!u->valid || u->obj == NULL || u->from_file) {
            continue;   /* 描述型界面默认隐藏，由 su 显示后再自检 */
        }
        lv_area_t a;
        lv_obj_get_coords(u->obj, &a);
        int inside = 0;
        for (int y = a.y1; y <= a.y2; y++) {
            if (y < 0 || y >= LCD_V_RES) {
                continue;
            }
            for (int x = a.x1; x <= a.x2; x++) {
                if (x < 0 || x >= LCD_H_RES) {
                    continue;
                }
                if (s_lcd_fb[y * LCD_H_RES + x] != 0) {
                    inside++;
                }
            }
        }
        ESP_LOGI(TAG, "ui check[%d]: '%s' (%d,%d)-(%d,%d), nonblack=%d",
                 i, u->lab, a.x1, a.y1, a.x2, a.y2, inside);
    }
}

/* ============================ 配置解析 ============================ */

enum {
    SEC_NONE = 0,
    SEC_SYS,
    SEC_ALWAYS,
    SEC_ANIM,
    SEC_IMG,
    SEC_UI,
    SEC_EVENT,
    SEC_TOUCH,
};

static const char *const s_event_keys[EVT_COUNT] = {
    "touchLU", "touchLD", "touchLB", "touchLO",
    "touchMU", "touchMD", "touchMB", "touchMO",
    "touchRU", "touchRD", "touchRB", "touchRO",
    "upSD",
};

static int event_id_by_key(const char *key)
{
    for (int i = 0; i < EVT_COUNT; i++) {
        if (ascii_ieq(key, s_event_keys[i])) {
            return i;
        }
    }
    return -1;
}

/* 兼容 xlsx 示例的 "pl,anim,5" / "su,1,1"：首段没有冒号时把第一个逗号换成冒号 */
static void event_normalize_cmd(char *cmd)
{
    char *comma = strchr(cmd, ',');
    char *colon = strchr(cmd, ':');
    if (comma == NULL || (colon != NULL && colon < comma)) {
        return;
    }
    size_t n = (size_t)(comma - cmd);
    if ((n == 2 && (ascii_ieq_n(cmd, "sa", 2) || ascii_ieq_n(cmd, "pl", 2) ||
                    ascii_ieq_n(cmd, "ul", 2) || ascii_ieq_n(cmd, "su", 2) ||
                    ascii_ieq_n(cmd, "ef", 2) || ascii_ieq_n(cmd, "cn", 2))) ||
        (n == 2 && ascii_ieq_n(cmd, "ev", 2))) {
        *comma = ':';
    }
}

/* touchLB=[sa:1,...,b],[pl:anim,2] -> 逐个 [..] 存成动作字符串 */
static void parse_event_actions(const char *val, event_cfg_t *ev)
{
    ev->count = 0;
    const char *p = val;
    bool bracketed = strchr(val, '[') != NULL;
    while (*p != '\0' && ev->count < EVT_MAX_ACTIONS) {
        const char *start;
        const char *end;
        if (bracketed) {
            while (*p != '\0' && *p != '[') {
                p++;
            }
            if (*p == '\0') {
                break;
            }
            start = p + 1;
            end = strchr(start, ']');
            if (end == NULL) {
                break;
            }
            p = end + 1;
        } else {
            start = p;
            end = p + strlen(p);
            p = end;
        }
        char tmp[EVT_ACTION_LEN];
        size_t n = (size_t)(end - start);
        if (n >= sizeof(tmp)) {
            n = sizeof(tmp) - 1;
        }
        memcpy(tmp, start, n);
        tmp[n] = '\0';
        char *c = trim_ws(tmp);
        if (*c != '\0') {
            event_normalize_cmd(c);
            snprintf(ev->actions[ev->count], EVT_ACTION_LEN, "%s", c);
            ev->count++;
        }
        if (!bracketed) {
            break;
        }
    }
}

static void always_add(res_class_t cls, int num)
{
    if (num < 0) {
        return;
    }
    for (int i = 0; i < s_cfg.always_count; i++) {
        if (s_cfg.always[i].cls == cls && s_cfg.always[i].num == num) {
            return;  /* 去重 */
        }
    }
    if (s_cfg.always_count >= SYS_MAX_ALWAYS) {
        ESP_LOGW(TAG, "[always] too many entries (max %d)", SYS_MAX_ALWAYS);
        return;
    }
    s_cfg.always[s_cfg.always_count].cls = cls;
    s_cfg.always[s_cfg.always_count].num = num;
    s_cfg.always_count++;
}

/* 解析 [always] lab=anim:1, anim:2, img:0, ui:0 */
static void parse_always_list(const char *val)
{
    const char *p = val;
    while (*p != '\0') {
        while (*p == ',' || isspace((unsigned char)*p)) {
            p++;
        }
        if (*p == '\0') {
            break;
        }
        const char *start = p;
        while (*p != '\0' && *p != ',') {
            p++;
        }
        const char *end = p;
        while (end > start && isspace((unsigned char)end[-1])) {
            end--;
        }

        char tok[64];
        size_t n = (size_t)(end - start);
        if (n >= sizeof(tok)) {
            n = sizeof(tok) - 1;
        }
        memcpy(tok, start, n);
        tok[n] = '\0';

        char *colon = strchr(tok, ':');
        if (colon == NULL) {
            ESP_LOGW(TAG, "[always] bad entry '%s' (want <class>:<num>)", tok);
            continue;
        }
        *colon = '\0';
        char *cls = trim_ws(tok);
        char *num_s = trim_ws(colon + 1);
        long num;
        if (!parse_long(num_s, &num) || num < 0) {
            ESP_LOGW(TAG, "[always] bad num '%s'", num_s);
            continue;
        }

        if (ascii_ieq(cls, "anim")) {
            always_add(RES_CLASS_ANIM, (int)num);
        } else if (ascii_ieq(cls, "img") || ascii_ieq(cls, "image")) {
            always_add(RES_CLASS_IMG, (int)num);
        } else if (ascii_ieq(cls, "ui")) {
            always_add(RES_CLASS_UI, (int)num);
        } else {
            ESP_LOGW(TAG, "[always] unknown class '%s'", cls);
        }
    }
}

static void anim_defaults(anim_cfg_t *a)
{
    memset(a, 0, sizeof(*a));
    a->valid = true;
    a->frames = 1;
    a->interval_ms = 100;
    a->x = INT_MIN;
    a->y = INT_MIN;
}

static void anim_timing_free(anim_cfg_t *a)
{
    free(a->frame_ms);
    a->frame_ms = NULL;
    a->frame_ms_count = 0;
    a->frame_ms_total = 0;
}

static void sys_config_free_timelines(sys_cfg_t *cfg)
{
    for (int i = 0; i < SYS_MAX_ANIMS; i++) {
        anim_timing_free(&cfg->anims[i]);
        cfg->anims[i].frame_ms_invalid = false;
    }
}

/* frame_ms=<原时长>[,<原时长>]...，也支持 30x3 这样的连续相同值压缩。 */
static bool anim_timing_append(anim_cfg_t *a, const char *text)
{
    if (a->frame_ms_invalid) return false;
    const char *p = text;
    for (;;) {
        while (isspace((unsigned char)*p)) p++;
        if (!isdigit((unsigned char)*p)) break;
        errno = 0;
        char *end = NULL;
        long duration = strtol(p, &end, 10);
        if (errno != 0 || end == p || duration < (long)ANIM_TIMELINE_MIN_MS ||
            duration > (long)ANIM_TIMELINE_MAX_MS) {
            break;
        }
        p = end;
        while (isspace((unsigned char)*p)) p++;
        long repeat = 1;
        if (*p == 'x' || *p == 'X') {
            p++;
            while (isspace((unsigned char)*p)) p++;
            if (!isdigit((unsigned char)*p)) break;
            errno = 0;
            repeat = strtol(p, &end, 10);
            if (errno != 0 || end == p || repeat < 1 ||
                repeat > ANIM_TIMELINE_MAX_FRAMES) {
                break;
            }
            p = end;
        }
        while (isspace((unsigned char)*p)) p++;
        if (a->frame_ms_count + repeat > ANIM_TIMELINE_MAX_FRAMES) break;
        uint16_t *grown = realloc(a->frame_ms,
                                  (size_t)(a->frame_ms_count + repeat) * sizeof(uint16_t));
        if (grown == NULL) break;
        a->frame_ms = grown;
        for (long i = 0; i < repeat; i++) {
            a->frame_ms[a->frame_ms_count++] = (uint16_t)duration;
        }
        if (*p == '\0') return true;
        if (*p != ',') break;
        p++;
        while (isspace((unsigned char)*p)) p++;
        if (*p == '\0') break;
    }
    anim_timing_free(a);
    a->frame_ms_invalid = true;
    return false;
}

static void image_defaults(image_cfg_t *im, const char *name)
{
    memset(im, 0, sizeof(*im));
    im->valid = true;
    im->visible = true;
    im->x = INT_MIN;
    im->y = INT_MIN;
    snprintf(im->name, sizeof(im->name), "%s", name);
}

static void ui_defaults(ui_cfg_t *u)
{
    memset(u, 0, sizeof(*u));
    u->valid = true;
    u->lv = 0;      /* 0 = 默认在动图下面 */
}

static void derive_prefix(anim_cfg_t *a)
{
    if (a->prefix[0] != '\0') {
        return;
    }
    const char *slash = strrchr(a->dir, '/');
    const char *base = slash != NULL ? slash + 1 : a->dir;
    size_t n = strnlen(base, sizeof(a->prefix) - 1);
    memcpy(a->prefix, base, n);
    a->prefix[n] = '\0';
}

static bool sys_config_load(void)
{
    if (!sd_mount()) {
        return false;
    }

    FILE *fp = fopen(CFG_PATH, "r");
    if (fp == NULL) {
        ESP_LOGE(TAG, "open %s failed: %s", CFG_PATH, strerror(errno));
        return false;
    }

    /* frame_ms 使用堆内存；重读配置前先归还上一份时间轴。 */
    sys_config_free_timelines(&s_cfg);
    memset(&s_cfg, 0, sizeof(s_cfg));

    touch_threshold_t thresholds[EVT_BTN_COUNT];
    int pins[EVT_BTN_COUNT] = TOUCH_DEFAULT_PINS;
    bool pins_seen = false;
    memcpy(thresholds, s_touch_defaults, sizeof(thresholds));
    bool has_section = false;
    int section = SEC_NONE;
    int anim_idx = -1;
    int img_idx = -1;
    int ui_idx = -1;
    int valid_anims = 0;
    int valid_imgs = 0;
    int valid_uis = 0;

    char line[512]; /* Four bracketed 80-byte actions plus key and delimiters. */
    while (fgets(line, sizeof(line), fp) != NULL) {
        char *s = trim_ws(line);
        if (*s == '\0' || *s == '#' || *s == ';') {
            continue;
        }

        if (*s == '[') {
            char *close = strchr(s, ']');
            if (close == NULL) {
                continue;
            }
            *close = '\0';
            char *sec = trim_ws(s + 1);

            section = SEC_NONE;
            anim_idx = img_idx = ui_idx = -1;

            if (ascii_ieq(sec, "sys") || ascii_ieq(sec, "system") ||
                ascii_ieq(sec, "ui")) {
                section = SEC_SYS;
            } else if (ascii_ieq(sec, "always")) {
                section = SEC_ALWAYS;
            } else if (ascii_ieq(sec, "event")) {
                section = SEC_EVENT;
            } else if (ascii_ieq(sec, "touch")) {
                section = SEC_TOUCH;
            } else if (ascii_ieq_n(sec, "anim:", 5)) {
                long idx = parse_int_or(sec + 5, -1);
                if (idx >= 0 && idx < SYS_MAX_ANIMS) {
                    anim_timing_free(&s_cfg.anims[idx]);
                    s_cfg.anims[idx].frame_ms_invalid = false;
                    anim_defaults(&s_cfg.anims[idx]);
                    anim_idx = (int)idx;
                    section = SEC_ANIM;
                } else {
                    ESP_LOGW(TAG, "anim index out of range: %s", sec + 5);
                }
            } else if (ascii_ieq_n(sec, "img:", 4)) {
                long idx = parse_int_or(sec + 4, -1);
                if (idx >= 0 && idx < SYS_MAX_IMAGES) {
                    image_defaults(&s_cfg.images[idx], "");
                    img_idx = (int)idx;
                    section = SEC_IMG;
                    s_cfg.image_count++;
                } else {
                    ESP_LOGW(TAG, "img index out of range: %s", sec + 4);
                }
            } else if (ascii_ieq_n(sec, "ui:", 3)) {
                long idx = parse_int_or(sec + 3, -1);
                if (idx >= 0 && idx < SYS_MAX_UIS) {
                    ui_defaults(&s_cfg.uis[idx]);
                    ui_idx = (int)idx;
                    section = SEC_UI;
                    s_cfg.ui_count++;
                } else {
                    ESP_LOGW(TAG, "ui index out of range: %s", sec + 3);
                }
            } else {
                ESP_LOGW(TAG, "unknown section [%s]", sec);
            }
            has_section |= section != SEC_NONE;
            continue;
        }

        char *eq = strchr(s, '=');
        if (eq == NULL) {
            continue;
        }
        *eq = '\0';
        char *key = trim_ws(s);
        char *val = trim_ws(eq + 1);
        strip_inline_comment(val);
        val = trim_ws(val);
        strip_quotes(val);
        if (*key == '\0' || *val == '\0') {
            continue;
        }

        if (section == SEC_SYS) {
            if (ascii_ieq(key, "bg")) {
                char *end = NULL;
                unsigned long v = strtoul(val, &end, 16);
                if (end != val) {
                    s_cfg.bg_rgb = (uint32_t)v & 0xFFFFFF;
                }
            } else if (ascii_ieq(key, "mirror")) {
                s_cfg.mirror_x = false;
                s_cfg.mirror_y = false;
                for (const char *p = val; *p != '\0'; p++) {
                    if (tolower((unsigned char)*p) == 'x') {
                        s_cfg.mirror_x = true;
                    } else if (tolower((unsigned char)*p) == 'y') {
                        s_cfg.mirror_y = true;
                    }
                }
            }
        } else if (section == SEC_ALWAYS) {
            if (ascii_ieq(key, "lab") || ascii_ieq(key, "labels") ||
                ascii_ieq(key, "list")) {
                parse_always_list(val);
            }
        } else if (section == SEC_ANIM && anim_idx >= 0) {
            anim_cfg_t *a = &s_cfg.anims[anim_idx];
            if (ascii_ieq(key, "name")) {
                snprintf(a->name, sizeof(a->name), "%s", val);
            } else if (ascii_ieq(key, "dir") || ascii_ieq(key, "path")) {
                snprintf(a->dir, sizeof(a->dir), "%s", val);
            } else if (ascii_ieq(key, "prefix")) {
                snprintf(a->prefix, sizeof(a->prefix), "%s", val);
            } else if (ascii_ieq(key, "frames")) {
                a->frames = parse_int_or(val, a->frames);
            } else if (ascii_ieq(key, "start")) {
                a->start = parse_int_or(val, a->start);
            } else if (ascii_ieq(key, "x")) {
                a->x = parse_int_or(val, a->x);
            } else if (ascii_ieq(key, "y")) {
                a->y = parse_int_or(val, a->y);
            } else if (ascii_ieq(key, "w")) {
                a->w = parse_int_or(val, a->w);
            } else if (ascii_ieq(key, "h")) {
                a->h = parse_int_or(val, a->h);
            } else if (ascii_ieq(key, "t") || ascii_ieq(key, "interval")) {
                a->interval_ms = parse_int_or(val, a->interval_ms);
            } else if (ascii_ieq(key, "frame_ms")) {
                anim_timing_append(a, val);
            }
        } else if (section == SEC_IMG && img_idx >= 0) {
            image_cfg_t *im = &s_cfg.images[img_idx];
            if (ascii_ieq(key, "name")) {
                snprintf(im->name, sizeof(im->name), "%s", val);
            } else if (ascii_ieq(key, "dir") || ascii_ieq(key, "path")) {
                snprintf(im->dir, sizeof(im->dir), "%s", val);
            } else if (ascii_ieq(key, "x")) {
                im->x = parse_int_or(val, im->x);
            } else if (ascii_ieq(key, "y")) {
                im->y = parse_int_or(val, im->y);
            } else if (ascii_ieq(key, "w")) {
                im->w = parse_int_or(val, im->w);
            } else if (ascii_ieq(key, "h")) {
                im->h = parse_int_or(val, im->h);
            } else if (ascii_ieq(key, "visible")) {
                im->visible = parse_int_or(val, 1) != 0;
            }
        } else if (section == SEC_UI && ui_idx >= 0) {
            ui_cfg_t *u = &s_cfg.uis[ui_idx];
            if (ascii_ieq(key, "lab") || ascii_ieq(key, "text")) {
                snprintf(u->lab, sizeof(u->lab), "%s", val);
            } else if (ascii_ieq(key, "name")) {
                snprintf(u->name, sizeof(u->name), "%s", val);
            } else if (ascii_ieq(key, "dir") || ascii_ieq(key, "path")) {
                snprintf(u->dir, sizeof(u->dir), "%s", val);
            } else if (ascii_ieq(key, "lv")) {
                int lv = parse_int_or(val, u->lv);
                if (lv < 0 || lv > 1) {
                    ESP_LOGW(TAG, "ui[%d] lv=%d invalid (0/1), use %d",
                             ui_idx, lv, u->lv);
                } else {
                    u->lv = lv;
                }
            }
        } else if (section == SEC_TOUCH) {
            if (ascii_ieq(key, "gpios")) {
                if (pins_seen || !parse_touch_pins(val, pins)) {
                    ESP_LOGW(TAG, "invalid or duplicate [touch] gpios, using defaults");
                    memcpy(pins, s_default_pins, sizeof(pins));
                }
                pins_seen = true;
                continue;
            }
            const char *keys[EVT_BTN_COUNT] = {"left", "middle", "right"};
            for (int i = 0; i < EVT_BTN_COUNT; i++) {
                if (!ascii_ieq(key, keys[i])) {
                    continue;
                }
                char *comma = strchr(val, ',');
                long press, release;
                if (comma != NULL) {
                    *comma++ = '\0';
                }
                if (comma != NULL && parse_long_dec(trim_ws(val), &press) &&
                    parse_long_dec(trim_ws(comma), &release) &&
                    release >= 1 && press > release && press <= 100) {
                    thresholds[i] = (touch_threshold_t){press, release};
                } else {
                    ESP_LOGW(TAG, "[touch] %s expects 1 <= release < press <= 100", key);
                }
                break;
            }
        } else if (section == SEC_EVENT) {
            int id = event_id_by_key(key);
            if (id < 0) {
                ESP_LOGW(TAG, "[event] unknown key '%s'", key);
            } else {
                parse_event_actions(val, &s_cfg.events[id]);
            }
        }
    }
    bool read_ok = !ferror(fp);
    fclose(fp);
    if (!read_ok || !has_section) {
        ESP_LOGE(TAG, "config unreadable or missing a recognized section");
        sys_config_free_timelines(&s_cfg);
        return false;
    }

    for (int i = 0; i < SYS_MAX_ANIMS; i++) {
        anim_cfg_t *a = &s_cfg.anims[i];
        if (!a->valid) {
            continue;
        }
        normalize_rel_path(a->dir);
        derive_prefix(a);
        if (a->dir[0] == '\0' || a->frames <= 0 || a->frames > 999) {
            ESP_LOGW(TAG, "anim[%d] invalid (dir/frames)", i);
            a->valid = false;
            anim_timing_free(a);
            continue;
        }
        if (a->interval_ms < 5) {
            a->interval_ms = 5;
        }
        if (a->interval_ms > 60000) {
            a->interval_ms = 60000;
        }
        if (a->frame_ms_invalid) {
            ESP_LOGW(TAG, "anim[%d]: invalid frame_ms ignored; using t=%d",
                     i, a->interval_ms);
            a->frame_ms_invalid = false;
        }
        if (a->frame_ms != NULL) {
            uint32_t total = anim_timeline_total_ms(a->frame_ms, a->frame_ms_count,
                                                    a->frames, a->interval_ms);
            if (a->frame_ms_count != a->frames || total == 0) {
                ESP_LOGW(TAG, "anim[%d]: frame_ms has %d values for %d frames; using t=%d",
                         i, a->frame_ms_count, a->frames, a->interval_ms);
                anim_timing_free(a);
            } else {
                a->frame_ms_total = total;
            }
        }
        if (a->name[0] == '\0') {
            size_t n = strnlen(a->prefix, sizeof(a->name) - 1);
            memcpy(a->name, a->prefix, n);
            a->name[n] = '\0';
        }
        valid_anims++;
    }

    for (int i = 0; i < SYS_MAX_IMAGES; i++) {
        image_cfg_t *im = &s_cfg.images[i];
        if (!im->valid) {
            continue;
        }
        normalize_rel_path(im->dir);
        if (im->dir[0] == '\0') {
            ESP_LOGW(TAG, "image[%d] invalid (dir)", i);
            im->valid = false;
            continue;
        }
        if (im->name[0] == '\0') {
            path_basename(im->dir, im->name, sizeof(im->name));
            if (ends_with_ci(im->name, ".espimg")) {
                im->name[strlen(im->name) - 7] = '\0';
            }
        }
        valid_imgs++;
    }

    for (int i = 0; i < SYS_MAX_UIS; i++) {
        ui_cfg_t *u = &s_cfg.uis[i];
        if (!u->valid) {
            continue;
        }
        normalize_rel_path(u->dir);
        u->from_file = u->dir[0] != '\0';
        if (!u->from_file && u->lab[0] == '\0') {
            ESP_LOGW(TAG, "ui[%d] invalid (lab/dir)", i);
            u->valid = false;
            continue;
        }
        if (u->name[0] == '\0') {
            if (u->from_file) {
                path_basename(u->dir, u->name, sizeof(u->name));
            } else {
                strncpy(u->name, u->lab, sizeof(u->name) - 1);
                u->name[sizeof(u->name) - 1] = '\0';
            }
        }
        valid_uis++;
    }

    /* [always] 条目校验/压缩：丢弃引用不存在资源的项 */
    int kept = 0;
    for (int i = 0; i < s_cfg.always_count; i++) {
        always_item_t it = s_cfg.always[i];
        bool ok = false;
        if (it.cls == RES_CLASS_ANIM) {
            ok = it.num >= 0 && it.num < SYS_MAX_ANIMS && s_cfg.anims[it.num].valid;
        } else if (it.cls == RES_CLASS_IMG) {
            ok = it.num >= 0 && it.num < SYS_MAX_IMAGES && s_cfg.images[it.num].valid;
        } else if (it.cls == RES_CLASS_UI) {
            ok = it.num >= 0 && it.num < SYS_MAX_UIS && s_cfg.uis[it.num].valid;
        }
        if (ok) {
            s_cfg.always[kept++] = it;
        } else {
            ESP_LOGW(TAG, "[always] skip invalid %s:%d",
                     res_class_name(it.cls), it.num);
        }
    }
    s_cfg.always_count = kept;

    touch_set_config(thresholds, pins);
    s_cfg.loaded = true;
    ESP_LOGI(TAG, "config loaded: %d anim(s), %d img(s), %d ui(s), bg=0x%06lX, "
             "mirror=%s, always=%d",
             valid_anims, valid_imgs, valid_uis, (unsigned long)s_cfg.bg_rgb,
             s_cfg.mirror_x && s_cfg.mirror_y ? "xy" :
             s_cfg.mirror_x ? "x" : s_cfg.mirror_y ? "y" : "none",
             s_cfg.always_count);
    for (int i = 0; i < EVT_COUNT; i++) {
        if (s_cfg.events[i].count > 0) {
            ESP_LOGI(TAG, "[event] %s: %d action(s)", s_event_keys[i],
                     s_cfg.events[i].count);
        }
    }
    return true;
}

static void print_config_list(void)
{
    network_printf("\n----- animations: sa:<idx>[,x,y,m,times,stop,clean[,back]] -----\n");
    int shown = 0;
    for (int i = 0; i < SYS_MAX_ANIMS; i++) {
        anim_cfg_t *a = &s_cfg.anims[i];
        if (!a->valid) {
            continue;
        }
        anim_cache_t *c = &s_anim_cache[i];
        network_printf("[%2d] %-16s frames=%d start=%d t=%dms x=%d y=%d w=%d h=%d "
               "cache=%s%uKB\n",
               i, a->name, a->frames, a->start, a->interval_ms,
               a->x == INT_MIN ? -1 : a->x,
               a->y == INT_MIN ? -1 : a->y,
               a->w, a->h,
               c->valid ? (c->pinned ? "pinned," : "") : "none,",
               (unsigned)(c->valid ? c->bytes / 1024 : 0));
        shown++;
    }
    if (shown == 0) {
        network_printf("(none)\n");
    }
    const event_cfg_t *boot = &s_cfg.events[EVT_UPSD];
    network_printf("boot: storage=%s upSD=%d\n", s_sd_card ? "TF" : (s_sd_mounted ? "Flash" : "none"), boot->count);
    for (int i = 0; i < boot->count; ++i) network_printf("upSD[%d]=%s\n", i, boot->actions[i]);
    network_printf("images=%d ui=%d always=%d anim-cache=%uKB\n",
           s_cfg.image_count, s_cfg.ui_count, s_cfg.always_count,
           (unsigned)(s_anim_cache_bytes / 1024));
    network_printf("-----------------------------------------------------------\n\n");
}

/* ============================ 动画播放 ============================ */

static void anim_frame_path(const anim_cfg_t *a, int frame, char *out, size_t out_size)
{
    snprintf(out, out_size, SD_MOUNT_POINT "/%s/%s_%d.espimg",
             a->dir, a->prefix, a->start + frame);
}

/* ---------------- 多动画资源缓存（常驻 / 预加载 / LRU 淘汰） ---------------- */

static uint32_t anim_now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

static void anim_frames_drop(img_buf_t *frames, int count)
{
    if (frames == NULL) {
        return;
    }
    for (int i = 0; i < count; i++) {
        img_buf_release(&frames[i]);
    }
    free(frames);
}

static void anim_stream_index_clear(void)
{
    free(s_stream_index.first);
    free(s_stream_index.size);
    memset(&s_stream_index, 0, sizeof(s_stream_index));
}

static void anim_stream_reset(void)
{
    anim_packed_decode_wait();
    if (s_anim_job.streaming || s_anim_job.raw_first) {
        anim_job_abort(false);
    }
    anim_stream_index_clear();
    for (int i = 1; i <= 2; ++i) {
        size_t reserved = s_stream.reserved[i];
        img_buf_release(&s_stream.buf[i]);
        s_anim_cache_bytes = s_anim_cache_bytes >= reserved
            ? s_anim_cache_bytes - reserved : 0;
    }
    memset(&s_stream, 0, sizeof(s_stream));
    s_stream.ready = -1;
}

static void anim_stop_playing(bool hide)
{
    if (hide && s_anim_img != NULL) {
        lv_obj_add_flag(s_anim_img, LV_OBJ_FLAG_HIDDEN);
    }
    anim_stream_reset();
    s_anim_active = false;
}

/* 释放单个动画缓存；若正在播放它，先隐藏控件再释放，避免 LVGL 读到悬空像素 */
static void anim_cache_release(int idx)
{
    if (idx < 0 || idx >= SYS_MAX_ANIMS) {
        return;
    }
    anim_cache_t *c = &s_anim_cache[idx];
    if (idx == s_cur_anim) {
        anim_stop_playing(true);
        s_cur_anim = -1;
        s_cur_frame = 0;
        s_anim_frame_count = 0;
    }

    anim_frames_drop(c->base, c->count);
    c->base = NULL;
    if (c->packed_alpha != NULL) {
        for (int i = 0; i < c->count; i++) free(c->packed_alpha[i]);
    }
    free(c->packed_alpha);
    free(c->packed_alpha_size);
    free(c->packed_rgb);
    c->packed_alpha = NULL;
    c->packed_alpha_size = NULL;
    c->packed_rgb = NULL;
    c->packed = false;
    c->packed_w = c->packed_h = 0;
    for (int m = 1; m < MIRROR_MODE_COUNT; m++) {
        anim_frames_drop(c->mirror[m], c->mirror_count[m]);
        c->mirror[m] = NULL;
        c->mirror_valid[m] = false;
        c->mirror_count[m] = 0;
    }

    if (s_anim_cache_bytes >= c->bytes) {
        s_anim_cache_bytes -= c->bytes;
    } else {
        s_anim_cache_bytes = 0;
    }
    c->valid = false;
    c->pinned = false;
    c->count = 0;
    c->bytes = 0;
    c->cfg_w = c->cfg_h = 0;
    c->cfg_frames = 0;
    c->start = 0;
    c->dir[0] = '\0';
    c->prefix[0] = '\0';
}

static void anim_cache_release_all(void)
{
    for (int i = 0; i < SYS_MAX_ANIMS; i++) {
        anim_cache_release(i);
    }
    memset(s_anim_no_pack, 0, sizeof(s_anim_no_pack));
}

/* 最久未使用、且不是常驻/当前播放的缓存；没有则 -1 */
static int anim_cache_lru_victim(int exclude)
{
    int best = -1;
    for (int i = 0; i < SYS_MAX_ANIMS; i++) {
        anim_cache_t *c = &s_anim_cache[i];
        if (!c->valid || c->pinned || i == exclude || i == s_cur_anim ||
            (s_anim_job.active && i == s_anim_job.idx)) {
            continue;
        }
        if (best < 0 ||
            (int32_t)(c->last_use_ms - s_anim_cache[best].last_use_ms) < 0) {
            best = i;
        }
    }
    return best;
}

static bool anim_cache_make_room(size_t need, int exclude)
{
    while (s_anim_cache_bytes + need > SYS_ANIM_CACHE_MAX) {
        int victim = anim_cache_lru_victim(exclude);
        if (victim < 0) {
            ESP_LOGW(TAG, "anim cache cap %u B: need %u B, in use %u B, "
                     "no evictable cache", (unsigned)SYS_ANIM_CACHE_MAX,
                     (unsigned)need, (unsigned)s_anim_cache_bytes);
            return false;
        }
        ESP_LOGI(TAG, "anim cache cap: evict [%d] (%u B) to load [%d]",
                 victim, (unsigned)s_anim_cache[victim].bytes, exclude);
        anim_cache_release(victim);
    }
    return true;
}

/*
 * 长动画的紧凑全帧缓存：RGB565 原样拼接，透明通道按行优先的像素序列做
 * PackBits。控制字节 0..127 表示随后 count+1 个字面量，129..255 表示
 * 随后一个字节重复 257-control 次（2..128）。这样大多数完全不透明帧
 * 只占很小空间，半透明边缘仍精确保留；解码回交错 RGBA 后交给 LVGL。
 */
static bool anim_packed_encode_alpha(const uint8_t *rgba, size_t pixels,
                                     uint8_t *out, size_t *out_size)
{
    size_t src = 0, dst = 0;
    while (src < pixels) {
        size_t run = 1;
        uint8_t a = rgba[src * 3 + 2];
        while (src + run < pixels && run < 128 &&
               rgba[(src + run) * 3 + 2] == a) {
            run++;
        }
        if (run >= 3) {
            out[dst++] = (uint8_t)(257 - run);
            out[dst++] = a;
            src += run;
            continue;
        }
        size_t start = src, count = 0;
        while (src < pixels && count < 128) {
            run = 1;
            a = rgba[src * 3 + 2];
            while (src + run < pixels && run < 3 &&
                   rgba[(src + run) * 3 + 2] == a) {
                run++;
            }
            if (run >= 3) break;
            src++;
            count++;
        }
        out[dst++] = (uint8_t)(count - 1);
        for (size_t i = 0; i < count; i++) {
            out[dst++] = rgba[(start + i) * 3 + 2];
        }
    }
    *out_size = dst;
    return true;
}

/* 为一个原本放不进半预算的 3B/px 动画保留紧凑全帧空间。返回 false 则回退旧策略。 */
static bool anim_packed_reserve(anim_load_job_t *j)
{
    anim_cache_t *c = &s_anim_cache[j->idx];
    if (j->no_pack || j->bpp != 3 || j->count <= 1 ||
        j->scale_w <= 0 || j->scale_h <= 0) {
        return false;
    }
    size_t pixels = (size_t)j->scale_w * j->scale_h;
    size_t rgb_bytes = pixels * 2u * (size_t)j->count;
    size_t table_bytes = (size_t)j->count * (sizeof(uint8_t *) + sizeof(uint32_t));
    if (!anim_cache_make_room(rgb_bytes + table_bytes, j->idx)) {
        return false;
    }
    uint8_t *rgb = heap_caps_malloc(rgb_bytes, IMAGE_MEMORY_CAPS);
    if (rgb == NULL) rgb = malloc(rgb_bytes);
    uint8_t **alpha = calloc((size_t)j->count, sizeof(*alpha));
    uint32_t *sizes = calloc((size_t)j->count, sizeof(*sizes));
    if (rgb == NULL || alpha == NULL || sizes == NULL) {
        free(rgb);
        free(alpha);
        free(sizes);
        return false;
    }
    c->packed = true;
    c->packed_w = (uint16_t)j->scale_w;
    c->packed_h = (uint16_t)j->scale_h;
    c->packed_rgb = rgb;
    c->packed_alpha = alpha;
    c->packed_alpha_size = sizes;
    c->bytes += rgb_bytes + table_bytes;
    s_anim_cache_bytes += rgb_bytes + table_bytes;
    j->packed = true;
    return true;
}

/* 把刚完成 CRC/缩放的 RGBA 帧压进全帧缓存，并释放临时原始帧。 */
static bool anim_packed_store(anim_load_job_t *j, img_buf_t *b)
{
    anim_cache_t *c = &s_anim_cache[j->idx];
    if (!j->packed || b->data == NULL || b->w != c->packed_w ||
        b->h != c->packed_h || j->frame < 0 || j->frame >= c->count) {
        return false;
    }
    size_t pixels = (size_t)b->w * b->h;
    size_t worst = pixels + (pixels + 127u) / 128u + 16u;
    uint8_t *scratch = heap_caps_malloc(worst, IMAGE_MEMORY_CAPS);
    if (scratch == NULL) scratch = malloc(worst);
    if (scratch == NULL) return false;
    size_t used = 0;
    anim_packed_encode_alpha(b->data, pixels, scratch, &used);
    uint8_t *alpha = heap_caps_malloc(used, IMAGE_MEMORY_CAPS);
    if (alpha == NULL) alpha = malloc(used);
    if (alpha == NULL) {
        free(scratch);
        return false;
    }
    memcpy(alpha, scratch, used);
    free(scratch);
    uint8_t *rgb = c->packed_rgb + (size_t)j->frame * pixels * 2u;
    const uint8_t *src = b->data;
    for (size_t i = 0; i < pixels; i++) {
        rgb[i * 2] = src[i * 3];
        rgb[i * 2 + 1] = src[i * 3 + 1];
    }
    c->packed_alpha[j->frame] = alpha;
    c->packed_alpha_size[j->frame] = (uint32_t)used;
    c->bytes += used;
    s_anim_cache_bytes += used;
    img_buf_release(b);
    return true;
}

/* 解一帧紧凑缓存到调用方的 3B/px 目标；镜像直接写入最终位置，避免二次读写 PSRAM。 */
static bool anim_packed_decode(const anim_cache_t *c, int frame, img_buf_t *dst,
                               int mode)
{
    if (c == NULL || !c->packed || frame < 0 || frame >= c->count ||
        dst == NULL || dst->data == NULL) {
        return false;
    }
    size_t pixels = (size_t)c->packed_w * c->packed_h;
    size_t bytes = pixels * 3u;
    if (dst->cap < bytes || dst->w != c->packed_w || dst->h != c->packed_h) {
        return false;
    }
    const uint8_t *alpha = c->packed_alpha[frame];
    size_t alpha_size = c->packed_alpha_size[frame];
    const uint8_t *rgb = c->packed_rgb + (size_t)frame * pixels * 2u;
    const int w = c->packed_w, h = c->packed_h;
    const bool flip_x = (mode & 1) != 0;
    const bool flip_y = (mode & 2) != 0;
    const int step = flip_x ? -3 : 3;
    int x = 0, y = 0;
    uint8_t *out = dst->data;
    uint8_t *row = out + (flip_y ? (size_t)(h - 1) * w * 3u : 0);
    uint8_t *write = row + (flip_x ? (size_t)(w - 1) * 3u : 0);
    if (alpha == NULL || alpha_size == 0) return false;
    size_t ai = 0, p = 0;
    while (ai < alpha_size) {
        uint8_t ctrl = alpha[ai++];
        if (ctrl < 128) {
            size_t count = (size_t)ctrl + 1;
            if (ai + count > alpha_size || p + count > pixels) return false;
            size_t left = count;
            while (left > 0) {
                int chunk = w - x;
                if ((size_t)chunk > left) chunk = (int)left;
                const uint8_t *src = rgb + p * 2u;
                uint8_t *dp = write;
                for (int i = 0; i < chunk; i++, p++, src += 2) {
                    dp[0] = src[0];
                    dp[1] = src[1];
                    dp[2] = alpha[ai++];
                    if (i + 1 < chunk) dp += step;
                }
                left -= (size_t)chunk;
                x += chunk;
                if (x == w) {
                    x = 0;
                    if (++y < h) {
                        row += flip_y ? -(int)(w * 3u) : (int)(w * 3u);
                        write = row + (flip_x ? (size_t)(w - 1) * 3u : 0);
                    }
                } else {
                    write = row + (size_t)(flip_x ? w - 1 - x : x) * 3u;
                }
            }
        } else if (ctrl > 128) {
            if (ai >= alpha_size) return false;
            size_t count = (size_t)(257 - ctrl);
            uint8_t a = alpha[ai++];
            if (p + count > pixels) return false;
            size_t left = count;
            while (left > 0) {
                int chunk = w - x;
                if ((size_t)chunk > left) chunk = (int)left;
                const uint8_t *src = rgb + p * 2u;
                uint8_t *dp = write;
                for (int i = 0; i < chunk; i++, p++, src += 2) {
                    dp[0] = src[0];
                    dp[1] = src[1];
                    dp[2] = a;
                    if (i + 1 < chunk) dp += step;
                }
                left -= (size_t)chunk;
                x += chunk;
                if (x == w) {
                    x = 0;
                    if (++y < h) {
                        row += flip_y ? -(int)(w * 3u) : (int)(w * 3u);
                        write = row + (flip_x ? (size_t)(w - 1) * 3u : 0);
                    }
                } else {
                    write = row + (size_t)(flip_x ? w - 1 - x : x) * 3u;
                }
            }
        } else {
            return false;
        }
    }
    if (p != pixels) {
        return false;
    }
    return true;
}

/* 停止播放、切换模式或回收缓存前先收回解码任务，避免释放仍在写入的缓冲。 */
static void anim_packed_decode_wait(void)
{
    while (__atomic_load_n(&s_pdecode_state, __ATOMIC_ACQUIRE) == 1) {
        vTaskDelay(1);
    }
    __atomic_store_n(&s_pdecode_state, 0, __ATOMIC_RELEASE);
}

static bool anim_packed_decode_submit(const anim_cache_t *c, int frame,
                                      img_buf_t *dst, int mode, uint64_t cycle)
{
    if (s_pdecode_task == NULL ||
        __atomic_load_n(&s_pdecode_state, __ATOMIC_ACQUIRE) != 0) {
        return false;
    }
    s_pdecode_req = (anim_pdecode_req_t){
        .cache = c, .dst = dst, .frame = frame, .mode = mode, .cycle = cycle,
    };
    __atomic_store_n(&s_pdecode_state, 1, __ATOMIC_RELEASE);
    xTaskNotifyGive(s_pdecode_task);
    return true;
}

/* 返回 1=解码成功，0=尚未完成或当前无任务，-1=失败；完成结果只读取一次。 */
static int anim_packed_decode_poll(void)
{
    int state = __atomic_load_n(&s_pdecode_state, __ATOMIC_ACQUIRE);
    if (state == 2 || state == 3) {
        __atomic_store_n(&s_pdecode_state, 0, __ATOMIC_RELEASE);
        return state == 2 ? 1 : -1;
    }
    return 0;
}

static void anim_packed_decode_worker(void *arg)
{
    (void)arg;
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        if (__atomic_load_n(&s_pdecode_state, __ATOMIC_ACQUIRE) != 1) {
            continue;
        }
        anim_pdecode_req_t req = s_pdecode_req;
        bool ok = anim_packed_decode(req.cache, req.frame, req.dst, req.mode);
        __atomic_store_n(&s_pdecode_state, ok ? 2 : 3, __ATOMIC_RELEASE);
    }
}

static bool anim_cache_matches(const anim_cache_t *c, const anim_cfg_t *a)
{
    return c->valid &&
           c->cfg_w == a->w && c->cfg_h == a->h &&
           c->cfg_frames == a->frames && c->start == a->start &&
           strcmp(c->dir, a->dir) == 0 &&
           strcmp(c->prefix, a->prefix) == 0;
}

/* 释放某个镜像模式并修正字节统计（大动画切换镜像时用） */
static void anim_cache_drop_mirror(anim_cache_t *c, int mode)
{
    if (mode <= 0 || mode >= MIRROR_MODE_COUNT || c->mirror[mode] == NULL) {
        return;
    }
    size_t bytes = 0;
    for (int i = 0; i < c->mirror_count[mode]; i++) {
        bytes += (size_t)c->mirror[mode][i].w * c->mirror[mode][i].h *
                 (size_t)img_buf_bpp(&c->mirror[mode][i]);
    }
    anim_frames_drop(c->mirror[mode], c->mirror_count[mode]);
    c->mirror[mode] = NULL;
    c->mirror_count[mode] = 0;
    c->mirror_valid[mode] = false;
    c->bytes = c->bytes >= bytes ? c->bytes - bytes : 0;
    s_anim_cache_bytes = s_anim_cache_bytes >= bytes ? s_anim_cache_bytes - bytes : 0;
}

/* 从缓存的基础帧生成某个镜像模式的全部帧（PSRAM），失败返回 false */
static bool anim_cache_build_mirror(anim_cache_t *c, int mode)
{
    if (mode <= 0 || mode >= MIRROR_MODE_COUNT) {
        return true;
    }
    if (c->mirror_valid[mode] && c->mirror_count[mode] == c->count) {
        return true;
    }
    if (c->packed || c->base == NULL || c->count <= 0) {
        return false;
    }

    anim_frames_drop(c->mirror[mode], c->mirror_count[mode]);
    c->mirror[mode] = NULL;
    c->mirror_valid[mode] = false;
    c->mirror_count[mode] = 0;

    size_t frame_bytes = (size_t)c->base[0].w * c->base[0].h *
                         (size_t)img_buf_bpp(&c->base[0]);
    size_t need = frame_bytes * (size_t)c->count;
    int exclude = (int)(c - s_anim_cache);
    if (!anim_cache_make_room(need, exclude)) {
        /* 预算不够时先释放同一动画的其它镜像变体，再试一次 */
        bool freed = false;
        for (int m = 1; m < MIRROR_MODE_COUNT; m++) {
            if (m != mode && c->mirror[m] != NULL) {
                ESP_LOGI(TAG, "mirror %d: drop mirror %d to make room", mode, m);
                anim_cache_drop_mirror(c, m);
                freed = true;
            }
        }
        if (!freed || !anim_cache_make_room(need, exclude)) {
            return false;
        }
    }

    img_buf_t *frames = calloc((size_t)c->count, sizeof(img_buf_t));
    if (frames == NULL) {
        ESP_LOGE(TAG, "mirror %d: frame table alloc failed", mode);
        return false;
    }

    size_t added = 0;
    bool ok = true;
    for (int i = 0; i < c->count; i++) {
        img_buf_t *src = &c->base[i];
        img_buf_t *dst = &frames[i];
        size_t bytes = (size_t)src->w * src->h * (size_t)img_buf_bpp(src);
        dst->data = heap_caps_malloc(bytes, IMAGE_MEMORY_CAPS);
        if (dst->data == NULL) {
            dst->data = malloc(bytes);
        }
        if (dst->data == NULL) {
            ESP_LOGE(TAG, "mirror %d: malloc %u B failed", mode,
                     (unsigned)bytes);
            ok = false;
            break;
        }
        memcpy(dst->data, src->data, bytes);
        dst->cap = bytes;
        dst->w = src->w;
        dst->h = src->h;
        dst->bpp = src->bpp;
        dst->keyed = src->keyed;
        img_mirror_in_place(dst, (mode & 1) != 0, (mode & 2) != 0);
        added += bytes;
    }
    if (!ok) {
        anim_frames_drop(frames, c->count);
        return false;
    }

    c->mirror[mode] = frames;
    c->mirror_count[mode] = c->count;
    c->mirror_valid[mode] = true;
    c->bytes += added;
    s_anim_cache_bytes += added;
    return true;
}

/* ---------------- 后台预加载任务（pl:anim 分片执行，不阻塞播放） ---------------- */

/*
 * FatFS 遇到小簇卷（这里是 512 B 簇）时，一次 f_read 也只能按簇逐个发起
 * SD 读取，而且每帧 f_open 都要从头扫描长文件名目录。流式播放开始时
 * 顺序读一遍目录，记下每帧的起始簇和大小；之后直接沿 FAT 链生成连续
 * 簇范围，用内部 DMA 块批量读取物理扇区。任何一步失败都由调用方回退 VFS。
 */
static void anim_raw_close(anim_load_job_t *j)
{
    free(j->raw_clmt);
    j->raw_clmt = NULL;
    j->raw = false;
}

/*
 * f_readdir() 返回后，窗口通常还保留着刚返回的短目录项。目录跨簇时
 * dir_next() 会读取 FAT 覆盖窗口，这时由调用方用 f_open() 从文件对象
 * 取得起始簇，避免每帧因查找不到目录项而退回逐帧扫描整个目录。
 */
static bool anim_dir_read_entry(const FATFS *fs, const FILINFO *info,
                                uint32_t *cluster, uint32_t *size)
{
    const char *alt = info->altname[0] ? info->altname : info->fname;
    const char *dot = strrchr(alt, '.');
    size_t base_len = dot ? (size_t)(dot - alt) : strlen(alt);
    size_t ext_len = dot ? strlen(dot + 1) : 0;
    if (base_len == 0 || base_len > 8 || ext_len > 3) {
        return false;
    }
    char sfn[11];
    memset(sfn, ' ', sizeof(sfn));
    for (size_t i = 0; i < base_len; i++) {
        sfn[i] = (char)toupper((unsigned char)alt[i]);
    }
    for (size_t i = 0; i < ext_len; i++) {
        sfn[8 + i] = (char)toupper((unsigned char)dot[1 + i]);
    }
    for (uint32_t off = 0; off + 32 <= fs->ssize; off += 32) {
        const BYTE *de = fs->win + off;
        if (de[0] == 0 || de[0] == 0xE5 || (de[11] & 0x3F) == 0x0F ||
            rd_u32_le(de + 28) != (uint32_t)info->fsize) {
            continue;
        }
        bool match = true;
        for (int i = 0; i < 11; i++) {
            unsigned char c = de[i];
            if (c == 0x05) c = 0xE5;
            if (toupper(c) != (unsigned char)sfn[i]) {
                match = false;
                break;
            }
        }
        if (!match) {
            continue;
        }
        uint32_t hi = ((uint32_t)de[21] << 8) | de[20];
        uint32_t lo = ((uint32_t)de[27] << 8) | de[26];
        uint32_t clst = (hi << 16) | lo;
        if (clst < 2) {
            continue;
        }
        *cluster = clst;
        *size = rd_u32_le(de + 28);
        return true;
    }
    return false;
}

static bool anim_stream_index_ensure(int idx)
{
    if (s_stream_index.first != NULL && s_stream_index.anim == idx) {
        return true;
    }
    anim_stream_index_clear();
    if (idx < 0 || idx >= SYS_MAX_ANIMS || s_sd_card == NULL ||
        !s_sd_mounted) {
        return false;
    }
    const anim_cfg_t *a = &s_cfg.anims[idx];
    if (!a->valid || a->frames <= 0 || a->frames > 999) {
        return false;
    }
    BYTE drive = ff_diskio_get_pdrv_card(s_sd_card);
    char dir_path[SYS_PATH_MAX + 48];
    int path_len = snprintf(dir_path, sizeof(dir_path), "%u:/%s",
                            (unsigned)drive, a->dir);
    if (path_len <= 0 || path_len >= (int)sizeof(dir_path)) {
        return false;
    }
    uint32_t *first = calloc((size_t)a->frames, sizeof(*first));
    uint32_t *sizes = calloc((size_t)a->frames, sizeof(*sizes));
    FF_DIR *dir = calloc(1, sizeof(*dir));
    FILINFO *info = calloc(1, sizeof(*info));
    FIL *entry = calloc(1, sizeof(*entry));
    if (first == NULL || sizes == NULL || dir == NULL || info == NULL ||
        entry == NULL || f_opendir(dir, dir_path) != FR_OK) {
        free(first);
        free(sizes);
        free(dir);
        free(info);
        free(entry);
        return false;
    }
    FATFS *fs = dir->obj.fs;
    int found = 0;
    while (f_readdir(dir, info) == FR_OK && info->fname[0] != '\0') {
        if (info->fattrib & AM_DIR) {
            continue;
        }
        const char *name = info->fname;
        size_t plen = strlen(a->prefix);
        size_t nlen = strlen(name);
        const size_t tail = 7;  /* ".espimg" */
        if (nlen <= plen + tail + 1 || !ascii_ieq_n(name, a->prefix, plen) ||
            name[plen] != '_' || !ascii_ieq(name + nlen - tail, ".espimg")) {
            continue;
        }
        long number = 0;
        bool digits = true;
        for (size_t k = plen + 1; k < nlen - tail; k++) {
            if (!isdigit((unsigned char)name[k]) || number > 100000) {
                digits = false;
                break;
            }
            number = number * 10 + (name[k] - '0');
        }
        int frame = digits ? (int)number - a->start : -1;
        if (frame < 0 || frame >= a->frames || first[frame] != 0) {
            continue;
        }
        uint32_t cluster, size;
        if (!anim_dir_read_entry(fs, info, &cluster, &size)) {
            char file_path[sizeof(dir_path) + FF_LFN_BUF + 2];
            int file_len = snprintf(file_path, sizeof(file_path), "%s/%s",
                                    dir_path, info->fname);
            if (file_len <= 0 || file_len >= (int)sizeof(file_path) ||
                f_open(entry, file_path, FA_READ) != FR_OK) {
                continue;
            }
            cluster = entry->obj.sclust;
            size = (uint32_t)info->fsize;
            f_close(entry);
        }
        if (cluster < 2 || size <= IMG_HEADER_SIZE ||
            size > IMG_MAX_DATA_SIZE + IMG_HEADER_SIZE) {
            continue;
        }
        first[frame] = cluster;
        sizes[frame] = size;
        found++;
    }
    f_closedir(dir);
    free(dir);
    free(info);
    free(entry);
    if (fs == NULL || fs->fs_type != FS_FAT32 || found != a->frames) {
        ESP_LOGW(TAG, "stream index [%d]: found %d/%d frame file(s)",
                 idx, found, a->frames);
        free(first);
        free(sizes);
        return false;
    }
    s_stream_index.anim = idx;
    s_stream_index.count = a->frames;
    s_stream_index.first = first;
    s_stream_index.size = sizes;
    s_stream_index.fs = fs;
    ESP_LOGI(TAG, "stream index [%d]: %d frame file(s)", idx, found);
    return true;
}

static bool anim_raw_fat32_next(FATFS *fs, uint32_t cluster, uint8_t *io_buf,
                                size_t capacity, uint32_t *window_first,
                                uint32_t *window_count, uint32_t *next)
{
    uint32_t entry_sector = (cluster * 4u) / fs->ssize;
    if (entry_sector >= fs->fsize) {
        return false;
    }
    if (cluster < *window_first || cluster - *window_first >= *window_count) {
        uint32_t sectors = (uint32_t)(capacity / fs->ssize);
        if (sectors == 0) {
            return false;
        }
        uint32_t available = fs->fsize - entry_sector;
        if (sectors > available) {
            sectors = available;
        }
        uint64_t lba = (uint64_t)fs->fatbase + entry_sector;
        if (lba > UINT32_MAX) {
            return false;
        }
        esp_err_t err = sdmmc_read_sectors(s_sd_card, io_buf, (uint32_t)lba,
                                            sectors);
        if (err != ESP_OK) {
            return false;
        }
        *window_first = (uint32_t)(((uint64_t)entry_sector * fs->ssize) / 4u);
        *window_count = (uint32_t)(((uint64_t)sectors * fs->ssize) / 4u);
    }
    if (cluster < *window_first) {
        return false;
    }
    uint32_t offset = (cluster - *window_first) * 4u;
    if ((uint64_t)offset + 4u > (uint64_t)*window_count * 4u) {
        return false;
    }
    *next = rd_u32_le(io_buf + offset) & 0x0FFFFFFFu;
    return true;
}

static bool anim_raw_map(anim_load_job_t *j)
{
    if (j->raw_clmt != NULL) {
        return j->raw;
    }
    if (!anim_stream_index_ensure(j->idx) || j->frame < 0 ||
        j->frame >= s_stream_index.count) {
        return false;
    }
    FATFS *fs = s_stream_index.fs;
    if (fs == NULL || fs->fs_type != FS_FAT32 || fs->csize == 0 ||
        fs->ssize == 0) {
        return false;
    }
    uint32_t first = s_stream_index.first[j->frame];
    uint32_t file_size = s_stream_index.size[j->frame];
    uint32_t cluster_bytes = (uint32_t)fs->csize * fs->ssize;
    if (first < 2 || first >= fs->n_fatent || cluster_bytes == 0) {
        return false;
    }
    uint32_t clusters = (file_size + cluster_bytes - 1) / cluster_bytes;
    size_t words = 1u + 2u * (size_t)clusters;
    DWORD *table = clusters ? malloc(words * sizeof(*table)) : NULL;
    if (table == NULL) {
        return false;
    }
    uint8_t *io_buf = s_boot_dma ? s_boot_dma : s_anim_read_buf;
    size_t capacity = s_boot_dma ? BOOT_DMA_SIZE : ANIM_JOB_IO_CHUNK;
    uint32_t window_first = UINT32_MAX, window_count = 0;
    uint32_t run_start = first, run_len = 1, cluster = first;
    size_t used = 1;
    bool ok = true;
    for (uint32_t i = 1; i < clusters && ok; i++) {
        uint32_t next;
        if (!anim_raw_fat32_next(fs, cluster, io_buf, capacity, &window_first,
                                 &window_count, &next) ||
            next < 2 || next >= fs->n_fatent) {
            ok = false;
            break;
        }
        if (next == cluster + 1) {
            run_len++;
        } else {
            if (used + 2 > words) {
                ok = false;
                break;
            }
            table[used++] = (DWORD)run_len;
            table[used++] = (DWORD)run_start;
            run_start = next;
            run_len = 1;
        }
        cluster = next;
    }
    if (ok && used + 2 <= words) {
        table[used++] = (DWORD)run_len;
        table[used++] = (DWORD)run_start;
        table[0] = (DWORD)used;
    } else {
        ok = false;
    }
    if (!ok) {
        free(table);
        return false;
    }
    j->raw_clmt = table;
    j->raw = true;
    return true;
}

/*
 * 把文件偏移换算成 SD 物理扇区、连续簇剩余字节。只接受仍位于当前
 * 连续片段的读取；调用方用它约束单次 sdmmc_read_sectors 的范围。
 */
static bool anim_raw_slice(const anim_load_job_t *j, uint32_t offset,
                           uint32_t *lba, uint32_t *remaining)
{
    const FATFS *fs = s_stream_index.fs;
    uint32_t cluster_bytes = (uint32_t)fs->csize * fs->ssize;
    const DWORD *table = j->raw_clmt;
    uint64_t pos = 0;
    for (DWORD i = 1; i + 1 < table[0]; i += 2) {
        uint64_t bytes = (uint64_t)table[i] * cluster_bytes;
        if ((uint64_t)offset >= pos && (uint64_t)offset < pos + bytes) {
            DWORD first = table[i + 1];
            if (first < 2) {
                return false;
            }
            uint64_t delta = (uint64_t)offset - pos;
            uint64_t sector = (uint64_t)fs->database +
                              ((uint64_t)(first - 2) * fs->csize) +
                              delta / fs->ssize;
            if (sector > UINT32_MAX) {
                return false;
            }
            *lba = (uint32_t)sector;
            *remaining = (uint32_t)(pos + bytes - offset);
            return true;
        }
        pos += bytes;
    }
    return false;
}

/* 小段随机读取（用于文件头）：仍使用连续簇映射和内部 DMA 缓冲。 */
static ssize_t anim_raw_read(anim_load_job_t *j, uint32_t offset, uint8_t *dst,
                             size_t size)
{
    FATFS *fs = s_stream_index.fs;
    uint8_t *io_buf = s_boot_dma ? s_boot_dma : s_anim_read_buf;
    size_t capacity = s_boot_dma ? BOOT_DMA_SIZE : ANIM_JOB_IO_CHUNK;
    size_t done = 0;
    while (done < size) {
        uint32_t lba, fragment_left;
        if (!anim_raw_slice(j, offset, &lba, &fragment_left)) {
            return -1;
        }
        size_t lead = offset % fs->ssize;
        size_t n = size - done;
        if (n > fragment_left) n = fragment_left;
        if (n > capacity - lead) n = capacity - lead;
        uint32_t sectors = (uint32_t)((lead + n + fs->ssize - 1) / fs->ssize);
        int64_t before = esp_timer_get_time();
        esp_err_t err = sdmmc_read_sectors(s_sd_card, io_buf, lba, sectors);
        j->read_us += esp_timer_get_time() - before;
        if (err != ESP_OK) {
            return -1;
        }
        memcpy(dst + done, io_buf + lead, n);
        done += n;
        offset += (uint32_t)n;
    }
    return (ssize_t)done;
}

/* 取消/放弃当前任务；failed=true 表示读取失败（日志区分，行为一致） */
static void anim_job_abort(bool failed)
{
    anim_load_job_t *j = &s_anim_job;
    if (!j->active) {
        return;
    }
    int idx = j->idx;
    int frame = j->frame;
    boot_read_drain();
    if (j->fd >= 0) {
        close(j->fd);
    }
    free(j->scale_out);
    anim_raw_close(j);
    bool streaming = j->streaming;
    memset(j, 0, sizeof(*j));
    if (streaming) {
        s_stream.ready = -1;
        s_stream.ready_cycle = 0;
        if (failed) {
            ESP_LOGE(TAG, "anim [%d] stream frame %d failed, holding last frame",
                     idx, frame);
            s_anim_active = false;
        }
        return; // Keep the visible pixels and the cached first frame alive.
    }

    if (failed) {
        ESP_LOGE(TAG, "preload anim [%d]: failed, partial cache dropped", idx);
    } else {
        ESP_LOGI(TAG, "preload anim [%d]: cancelled", idx);
    }
    anim_cache_release(idx);
}

/* 基础帧全部就绪：写入缓存签名、标记有效，然后进入镜像生成阶段 */
static void anim_job_finish_frame(void)
{
    anim_load_job_t *j = &s_anim_job;
    anim_cache_t *c = &s_anim_cache[j->idx];
    img_buf_t *b = j->dst;

    if (j->streaming) {
        b->keyed = false;
        img_mirror_in_place(b, s_stream.mode & 1, s_stream.mode & 2);
        s_stream.ready = j->frame;
        s_stream.ready_cycle = j->playback_cycle;
        s_stream.ready_slot = j->dst == &s_stream.buf[2] ? 2 : 1;
        anim_raw_close(j);
        memset(j, 0, sizeof(*j));
        return;
    }
    if (j->raw) {
        anim_raw_close(j);
        j->raw_first = false;
    }
    if (j->packed) {
        if (!anim_packed_store(j, b)) {
            ESP_LOGW(TAG, "anim [%d]: compact cache allocation failed at frame %d; retry streaming",
                     j->idx, j->frame);
            s_anim_no_pack[j->idx] = true;
            anim_job_abort(true);
            return;
        }
        j->added = c->bytes;
    } else {
        b->keyed = false;
        size_t bytes = (size_t)b->w * b->h * (size_t)img_buf_bpp(b);
        j->added += bytes;
        c->bytes += bytes;
        s_anim_cache_bytes += bytes;
    }

    j->frame++;
    if (j->frame < j->count) {
        j->phase = ANIM_JOB_OPEN;
        return;
    }

    anim_cfg_t *a = &s_cfg.anims[j->idx];
    c->cfg_w = a->w;
    c->cfg_h = a->h;
    c->cfg_frames = a->frames;
    c->start = a->start;
    snprintf(c->dir, sizeof(c->dir), "%s", a->dir);
    snprintf(c->prefix, sizeof(c->prefix), "%s", a->prefix);
    c->valid = true;
    c->last_use_ms = anim_now_ms();

    if (s_boot_anim_pending && s_boot_play.index == j->idx) {
        s_boot_load_ms = (unsigned)((esp_timer_get_time() - j->started_us) / 1000);
        s_boot_read_ms = j->read_us / 1000;
    }
    ESP_LOGI(TAG, "profile [%d] ms: total=%u open=%u read=%u crc=%u copy=%u lcd=%u bytes=%u",
             j->idx, (unsigned)((esp_timer_get_time() - j->started_us) / 1000),
             (unsigned)(j->open_us / 1000), (unsigned)(j->read_us / 1000),
             (unsigned)(j->crc_us / 1000), (unsigned)(j->copy_us / 1000),
             (unsigned)(j->lcd_us / 1000),
             (unsigned)j->bytes_read);
    ESP_LOGI(TAG, "anim [%d] %s cached: %d frame(s) %ux%u, base %u KB (total %u KB)",
             j->idx, a->name, j->count,
             c->packed ? c->packed_w : c->base[0].w,
             c->packed ? c->packed_h : c->base[0].h,
             (unsigned)(c->bytes / 1024), (unsigned)(s_anim_cache_bytes / 1024));

    j->phase = ANIM_JOB_MIRROR;
    /* Startup uses the base frames. Leave room for resident resources
       and build other mirror modes on demand. */
    j->mirror_mode = (j->startup || c->packed || c->count < a->frames)
                         ? MIRROR_MODE_COUNT : 1;
    j->mirror_frame = 0;
    j->mirror_added = 0;
}

/* 逐帧生成当前镜像模式（x / y / xy） */
static void anim_job_mirror_step(void)
{
    anim_load_job_t *j = &s_anim_job;
    anim_cache_t *c = &s_anim_cache[j->idx];

    if (j->mirror_mode >= MIRROR_MODE_COUNT) {
        ESP_LOGI(TAG, "preload anim [%d] %s done: %u KB total",
                 j->idx, s_cfg.anims[j->idx].name,
                 (unsigned)(c->bytes / 1024));
        memset(j, 0, sizeof(*j));
        return;
    }
    int mode = j->mirror_mode;

    if (c->mirror[mode] == NULL) {
        /* 大动画（如 21 帧 anger，3B/px）4 份镜像放不下时逐模式尝试，放不下就跳过 */
        size_t frame_bytes = (size_t)c->base[0].w * c->base[0].h *
                             (size_t)img_buf_bpp(&c->base[0]);
        size_t mode_need = frame_bytes * (size_t)j->count;
        if (!anim_cache_make_room(mode_need, j->idx)) {
            ESP_LOGW(TAG, "mirror %d: no room for %u B (cap %u B); skip mode",
                     mode, (unsigned)mode_need, (unsigned)SYS_ANIM_CACHE_MAX);
            j->mirror_mode++;
            j->mirror_frame = 0;
            j->mirror_added = 0;
            return;
        }
        c->mirror[mode] = calloc((size_t)j->count, sizeof(img_buf_t));
        c->mirror_count[mode] = 0;
        c->mirror_valid[mode] = false;
        j->mirror_frame = 0;
        j->mirror_added = 0;
        if (c->mirror[mode] == NULL) {
            ESP_LOGW(TAG, "mirror %d: frame table alloc failed; skip mode", mode);
            j->mirror_mode++;
            return;
        }
    }
    if (j->mirror_frame >= j->count) {
        c->mirror_count[mode] = j->count;
        c->mirror_valid[mode] = true;
        ESP_LOGI(TAG, "  mirror %s variant ready (no SD)",
                 mode == 3 ? "xy" : (mode == 1 ? "x" : "y"));
        j->mirror_mode++;
        j->mirror_frame = 0;
        j->mirror_added = 0;
        return;
    }

    const img_buf_t *src = &c->base[j->mirror_frame];
    img_buf_t *dst = &c->mirror[mode][j->mirror_frame];
    size_t bytes = (size_t)src->w * src->h * (size_t)img_buf_bpp(src);
    dst->data = heap_caps_malloc(bytes, IMAGE_MEMORY_CAPS);
    if (dst->data == NULL) {
        dst->data = malloc(bytes);
    }
    if (dst->data == NULL) {
        ESP_LOGW(TAG, "mirror %d: malloc %u B failed; skip mode",
                 mode, (unsigned)bytes);
        anim_frames_drop(c->mirror[mode], j->mirror_frame);
        c->mirror[mode] = NULL;
        c->mirror_count[mode] = 0;
        if (s_anim_cache_bytes >= j->mirror_added) {
            s_anim_cache_bytes -= j->mirror_added;
        }
        if (c->bytes >= j->mirror_added) {
            c->bytes -= j->mirror_added;
        }
        j->mirror_mode++;
        j->mirror_frame = 0;
        j->mirror_added = 0;
        return;
    }
    memcpy(dst->data, src->data, bytes);
    dst->cap = bytes;
    dst->w = src->w;
    dst->h = src->h;
    dst->bpp = src->bpp;
    dst->keyed = src->keyed;
    img_mirror_in_place(dst, (mode & 1) != 0, (mode & 2) != 0);

    c->mirror_count[mode] = j->mirror_frame + 1;
    c->bytes += bytes;
    s_anim_cache_bytes += bytes;
    j->mirror_added += bytes;
    j->mirror_frame++;
}

/*
 * 推进一小步。返回 true 表示任务仍在进行；false 表示完成或失败。
 * 每步的工作量有上限（一次 fread/一次 CRC 块/若干行缩放/一帧镜像），
 * 渲染任务据此在动画帧之间穿插加载，避免整段 SD 读取卡住播放。
 */
static bool anim_job_step(void)
{
    anim_load_job_t *j = &s_anim_job;
    if (!j->active) {
        return false;
    }
    anim_cache_t *c = &s_anim_cache[j->idx];
    anim_cfg_t *a = &s_cfg.anims[j->idx];

    switch (j->phase) {
    case ANIM_JOB_OPEN: {
        anim_frame_path(a, j->frame, j->path, sizeof(j->path));
        if (!j->streaming) j->dst = &c->base[j->frame];
        if ((j->streaming || j->packed || j->raw_first) && anim_raw_map(j)) {
            j->fd = -1;
            ssize_t n = anim_raw_read(j, 0, j->hdr, sizeof(j->hdr));
            if (n != (ssize_t)sizeof(j->hdr)) {
                ESP_LOGE(TAG, "stream [%d] frame %d: raw header read failed",
                         j->idx, j->frame);
                anim_job_abort(true);
                return false;
            }
            j->bytes_read += n;
            j->hdr_read = (int)sizeof(j->hdr);
            j->phase = ANIM_JOB_HEADER;
            return true;
        }
        j->raw_first = false;
        int64_t before = esp_timer_get_time();
        j->fd = open(j->path, O_RDONLY);
        j->open_us += esp_timer_get_time() - before;
        if (j->fd < 0) {
            ESP_LOGE(TAG, "preload anim [%d]: open %s failed: %s",
                     j->idx, j->path, strerror(errno));
            anim_job_abort(true);
            return false;
        }
        j->hdr_read = 0;
        j->phase = ANIM_JOB_HEADER;
        return true;
    }

    case ANIM_JOB_HEADER: {
        if (j->hdr_read < (int)sizeof(j->hdr)) {
            int64_t before = esp_timer_get_time();
            ssize_t n = read(j->fd, j->hdr + j->hdr_read,
                             sizeof(j->hdr) - (size_t)j->hdr_read);
            if (n <= 0) {
                ESP_LOGE(TAG, "preload anim [%d]: %s header read failed",
                         j->idx, j->path);
                anim_job_abort(true);
                return false;
            }
            j->read_us += esp_timer_get_time() - before;
            j->bytes_read += n;
            j->hdr_read += n;
            if (j->hdr_read < (int)sizeof(j->hdr)) {
                return true;
            }
        }
        if (memcmp(j->hdr, "ESPI", 4) != 0 || j->hdr[4] != 1 ||
            (j->hdr[5] != 0 && j->hdr[5] != 1) || j->hdr[6] != 1) {
            ESP_LOGE(TAG, "preload anim [%d]: %s bad magic/version/format",
                     j->idx, j->path);
            anim_job_abort(true);
            return false;
        }
        j->bpp = j->hdr[5] == 1 ? 3 : 2;
        uint16_t w = rd_u16_le(j->hdr + 8);
        uint16_t h = rd_u16_le(j->hdr + 10);
        uint32_t size = rd_u32_le(j->hdr + 12);
        uint32_t pixels = (uint32_t)w * h;
        if (w == 0 || h == 0 ||
            pixels > IMG_MAX_DATA_SIZE / (uint32_t)j->bpp ||
            size != pixels * (uint32_t)j->bpp) {
            ESP_LOGE(TAG, "preload anim [%d]: %s bad size (%ux%u, %lu B)",
                     j->idx, j->path, w, h, (unsigned long)size);
            anim_job_abort(true);
            return false;
        }
        j->src_w = w;
        j->src_h = h;
        j->pixel_bytes = size;
        j->expected_crc = rd_u32_le(j->hdr + 16);
        j->scale_w = a->w > 0 ? a->w : w;
        j->scale_h = a->h > 0 ? a->h : h;
        if (j->scale_w > UINT16_MAX || j->scale_h > UINT16_MAX ||
            (uint64_t)j->scale_w * j->scale_h * j->bpp > IMG_MAX_DATA_SIZE) {
            anim_job_abort(true);
            return false;
        }
        if (j->streaming && anim_raw_map(j)) {
            if (j->fd >= 0) {
                close(j->fd);
                j->fd = -1;
            }
        }
        size_t frame = (size_t)j->scale_w * j->scale_h * j->bpp;
        if (j->streaming) {
            size_t *reserved = &s_stream.reserved[j->dst - s_stream.buf];
            size_t need = frame > size ? frame : size;
            if (need > *reserved) {
                size_t extra = need - *reserved;
                if (!anim_cache_make_room(extra, j->idx)) {
                    anim_job_abort(true);
                    return false;
                }
                s_anim_cache_bytes += extra;
                *reserved = need;
            }
        } else if (!j->room_reserved) {
            // Leave half the shared budget available for other actions.
            if (j->count > 1 && frame * j->count > SYS_ANIM_CACHE_MAX / 2) {
                if (anim_packed_reserve(j)) {
                    j->room_reserved = true;
                } else {
                    c->count = j->count = 1;
                }
            } else if (j->count > 1 &&
                       !anim_cache_make_room(frame * j->count, j->idx)) {
                c->count = j->count = 1;
            }
            if (!j->room_reserved &&
                !anim_cache_make_room(frame * j->count, j->idx)) {
                anim_job_abort(true);
                return false;
            }
            if (!j->room_reserved) j->room_reserved = true;
        }
        j->phase = ANIM_JOB_ALLOC;
        return true;
    }

    case ANIM_JOB_ALLOC: {
        img_buf_t *b = j->dst;
        if (b->cap < j->pixel_bytes) {
            free(b->data);
            b->data = heap_caps_malloc(j->pixel_bytes,
                                       IMAGE_MEMORY_CAPS);
            if (b->data == NULL) {
                b->data = malloc(j->pixel_bytes);
            }
            b->cap = 0;
            if (b->data == NULL) {
                ESP_LOGE(TAG, "preload anim [%d]: malloc %lu B failed",
                         j->idx, (unsigned long)j->pixel_bytes);
                anim_job_abort(true);
                return false;
            }
            b->cap = j->pixel_bytes;
        }
        b->bpp = j->bpp;
        j->read_off = 0;
        j->crc = 0;
        j->phase = ANIM_JOB_PIXELS;
        return true;
    }

    case ANIM_JOB_PIXELS: {
        img_buf_t *b = j->dst;
        size_t left = j->pixel_bytes - j->read_off;
        size_t offset = sizeof(j->hdr) + j->read_off;
        size_t capacity = s_boot_dma ? BOOT_DMA_SIZE : ANIM_JOB_IO_CHUNK;
        uint8_t *io_buf = s_boot_dma ? s_boot_dma : s_anim_read_buf;
        size_t want;
        uint8_t *read_buf;
        ssize_t n;
        int64_t before;
        if (j->raw) {
            uint32_t lba, fragment_left;
            if (!anim_raw_slice(j, (uint32_t)offset, &lba, &fragment_left)) {
                ESP_LOGE(TAG, "stream [%d] frame %d: raw map miss at %u",
                         j->idx, j->frame, (unsigned)offset);
                anim_job_abort(true);
                return false;
            }
            const FATFS *fs = s_stream_index.fs;
            size_t lead = offset % fs->ssize;
            want = left;
            if (want > fragment_left) want = fragment_left;
            if (want > capacity - lead) want = capacity - lead;
            uint32_t sectors = (uint32_t)((lead + want + fs->ssize - 1) /
                                          fs->ssize);
            before = esp_timer_get_time();
            esp_err_t err = sdmmc_read_sectors(s_sd_card, io_buf, lba, sectors);
            j->read_us += esp_timer_get_time() - before;
            if (err != ESP_OK) {
                ESP_LOGE(TAG, "stream [%d] frame %d: raw read failed (%s)",
                         j->idx, j->frame, esp_err_to_name(err));
                anim_job_abort(true);
                return false;
            }
            n = (ssize_t)want;
            read_buf = io_buf + lead;
        } else if (s_reader) {
            size_t skip = offset % capacity;
            want = left < capacity - skip ? left : capacity - skip;
            read_buf = io_buf + skip;
            if (!s_read_pending) {
                s_read = (anim_read_t){ .fd = j->fd, .dst = read_buf, .size = want };
                s_read_pending = true;
                xTaskNotifyGive(s_reader);
            }
            if (xSemaphoreTake(s_read_done, pdMS_TO_TICKS(4)) != pdTRUE) {
                return true;
            }
            s_read_pending = false;
            n = s_read.result;
            j->read_us += s_read.elapsed_us;
        } else {
            size_t skip = offset % capacity;
            want = left < capacity - skip ? left : capacity - skip;
            read_buf = io_buf + skip;
            before = esp_timer_get_time();
            n = read(j->fd, read_buf, want);
            j->read_us += esp_timer_get_time() - before;
        }
        if (n <= 0) {
            ESP_LOGE(TAG, "preload anim [%d]: %s pixel read failed",
                     j->idx, j->path);
            anim_job_abort(true);
            return false;
        }
        j->bytes_read += n;
        before = esp_timer_get_time();
        j->crc = esp_rom_crc32_le(j->crc, read_buf, (uint32_t)n);
        int64_t copied_at = esp_timer_get_time();
        j->crc_us += copied_at - before;
        memcpy(b->data + j->read_off, read_buf, n);
        j->copy_us += esp_timer_get_time() - copied_at;
        j->read_off += (uint32_t)n;
        if (j->read_off < j->pixel_bytes) {
            return true;
        }
        if (j->fd >= 0) {
            close(j->fd);
            j->fd = -1;
        }
        if (j->crc != j->expected_crc) {
            ESP_LOGE(TAG, "preload anim [%d]: %s CRC mismatch", j->idx, j->path);
            anim_job_abort(true);
            return false;
        }
        if (j->scale_w == j->src_w && j->scale_h == j->src_h) {
            b->w = j->src_w;
            b->h = j->src_h;
            b->bpp = j->bpp;
            anim_job_finish_frame();
            return j->active;
        }
        if (j->scale_out == NULL) {
            size_t bytes = (size_t)j->scale_w * j->scale_h * (size_t)j->bpp;
            j->scale_out = heap_caps_malloc(bytes,
                                            IMAGE_MEMORY_CAPS);
            if (j->scale_out == NULL) {
                j->scale_out = malloc(bytes);
            }
            if (j->scale_out == NULL) {
                ESP_LOGE(TAG, "preload anim [%d]: scale buffer %u B failed",
                         j->idx, (unsigned)bytes);
                anim_job_abort(true);
                return false;
            }
            j->scale_y = 0;
        }
        j->phase = ANIM_JOB_PREPARE;
        return true;
    }

    case ANIM_JOB_PREPARE: {
        img_buf_t *b = j->dst;
        int bpp = j->bpp;
        const uint8_t *src = b->data;
        uint8_t *dstp = j->scale_out;
        int sw = j->src_w, sh = j->src_h;
        int dw = j->scale_w, dh = j->scale_h;
        int y_end = j->scale_y + ANIM_JOB_PREP_ROWS;
        if (y_end > dh) {
            y_end = dh;
        }
        for (int y = j->scale_y; y < y_end; y++) {
            uint32_t sy = (uint32_t)((uint64_t)y * sh / dh);
            const uint8_t *srow = src + (size_t)sy * sw * bpp;
            uint8_t *drow = dstp + (size_t)y * dw * bpp;
            for (int x = 0; x < dw; x++) {
                uint32_t sx = (uint32_t)((uint64_t)x * sw / dw);
                img_copy_px(drow + (size_t)x * bpp,
                            srow + (size_t)sx * bpp, bpp);
            }
        }
        j->scale_y = y_end;
        if (j->scale_y < dh) {
            return true;
        }
        img_buf_release(b);
        b->data = j->scale_out;
        b->cap = (size_t)dw * dh * (size_t)bpp;
        b->w = (uint16_t)dw;
        b->h = (uint16_t)dh;
        b->bpp = (uint8_t)bpp;
        j->scale_out = NULL;
        anim_job_finish_frame();
        return j->active;
    }

    case ANIM_JOB_MIRROR:
        anim_job_mirror_step();
        return j->active;

    default:
        j->active = false;
        return false;
    }
}

/* 同步跑完当前任务（播放/常驻需要立即使用该缓存时调用） */
static void anim_job_finish_sync(void)
{
    while (s_anim_job.active) {
        splash_refresh();
        if (!anim_job_step()) {
            break;
        }
    }
}

/* 在渲染循环里推进任务，最多占用 budget_ms（单步可能略超） */
static void anim_load_pump(uint32_t budget_ms)
{
    if (!s_anim_job.active) {
        return;
    }
    uint32_t t0 = anim_now_ms();
    while (s_anim_job.active) {
        anim_job_step();
        if ((uint32_t)(anim_now_ms() - t0) >= budget_ms) {
            break;
        }
    }
}

/* 启动后台加载；已缓存/已在加载该索引时返回 false */
static bool anim_job_begin(int idx)
{
    if (idx < 0 || idx >= SYS_MAX_ANIMS) {
        return false;
    }
    anim_cfg_t *a = &s_cfg.anims[idx];
    anim_cache_t *c = &s_anim_cache[idx];
    if (!a->valid) {
        return false;
    }
    if (s_anim_job.active && s_anim_job.idx == idx) {
        return true;
    }
    if (anim_cache_matches(c, a)) {
        ESP_LOGI(TAG, "preload anim [%d] %s: already cached", idx, a->name);
        return false;
    }
    if (s_anim_job.active) {
        /* Do not disturb the in-flight read for a live streamed frame. */
        if (s_anim_job.streaming) {
            return false;
        }
        anim_job_abort(false);
    }
    if (c->valid) {
        ESP_LOGI(TAG, "anim [%d] config changed, dropping stale cache", idx);
        anim_cache_release(idx);
    }

    int count = a->frames;
    if (count > SYS_MAX_CACHED_FRAMES) count = 1;
    if (count <= 0) {
        return false;
    }

    c->base = calloc((size_t)count, sizeof(img_buf_t));
    if (c->base == NULL) {
        ESP_LOGE(TAG, "anim [%d]: %d frame descriptors alloc failed", idx, count);
        return false;
    }
    c->count = count;
    c->bytes = 0;
    c->last_use_ms = anim_now_ms();

    memset(&s_anim_job, 0, sizeof(s_anim_job));
    s_anim_job.started_us = esp_timer_get_time();
    s_anim_job.fd = -1;
    s_anim_job.active = true;
    s_anim_job.phase = ANIM_JOB_OPEN;
    s_anim_job.idx = idx;
    s_anim_job.count = count;
    s_anim_job.raw_first = count == 1 && count < a->frames;
    s_anim_job.no_pack = s_anim_no_pack[idx];

    ESP_LOGI(TAG, "loading anim [%d] %s: %d frame(s) from SD", idx, a->name,
             count);
    return true;
}

/* 确保动画 idx 的资源已缓存（需要时读 SD），返回缓存指针 */
static anim_cache_t *anim_cache_ensure(int idx)
{
    if (idx < 0 || idx >= SYS_MAX_ANIMS) {
        return NULL;
    }
    anim_cfg_t *a = &s_cfg.anims[idx];
    if (!a->valid) {
        return NULL;
    }
    anim_cache_t *c = &s_anim_cache[idx];

    /* 同一动画的后台加载：先同步补完剩余步骤，直接复用已完成的部分 */
    if (s_anim_job.active && s_anim_job.idx == idx) {
        anim_job_finish_sync();
    }
    if (anim_cache_matches(c, a)) {
        c->last_use_ms = anim_now_ms();
        return c;
    }
    if (c->valid) {
        ESP_LOGI(TAG, "anim [%d] config changed, dropping stale cache", idx);
        anim_cache_release(idx);
    }

    if (!anim_job_begin(idx)) {
        return c->valid ? c : NULL;
    }
    anim_job_finish_sync();
    if (!c->valid && s_anim_no_pack[idx] && !s_anim_job.active &&
        anim_job_begin(idx)) {
        anim_job_finish_sync();
    }
    return c->valid ? c : NULL;
}

static void fill_frame_dsc_from(const img_buf_t *frames, int i)
{
    const img_buf_t *b = &frames[i];
    int bpp = img_buf_bpp(b);
    s_frame_dsc[i].header.cf = b->keyed ? LV_IMG_CF_TRUE_COLOR_CHROMA_KEYED
                                        : bpp == 3 ? LV_IMG_CF_TRUE_COLOR_ALPHA
                                        : LV_IMG_CF_TRUE_COLOR;
    s_frame_dsc[i].header.always_zero = 0;
    s_frame_dsc[i].header.reserved = 0;
    s_frame_dsc[i].header.w = b->w;
    s_frame_dsc[i].header.h = b->h;
    s_frame_dsc[i].data_size = (uint32_t)b->w * b->h * (uint32_t)bpp;
    s_frame_dsc[i].data = b->data;
}

static void send_over(int index)
{
    char msg[32];
    int n = snprintf(msg, sizeof(msg), "sa:%d over\n", index);
    if (s_uart_ready && n > 0) {
        protocol_write(msg, n);
    }
    ESP_LOGI(TAG, "serial: %.*s", n > 0 ? n - 1 : 0, msg);
    event_on_back(index);
}

/* 紧凑缓存播放：两个 RGBA 解码缓冲与流式帧共用内存账本和防撕裂双缓冲。 */
static bool anim_packed_prepare_decode(anim_cache_t *c, int idx)
{
    size_t bytes = (size_t)c->packed_w * c->packed_h * 3u;
    for (int i = 1; i <= 2; i++) {
        if (!anim_cache_make_room(bytes, idx)) {
            return false;
        }
        img_buf_t *b = &s_stream.buf[i];
        uint8_t *pixels = heap_caps_malloc(bytes, IMAGE_MEMORY_CAPS);
        if (pixels == NULL) {
            return false;
        }
        b->data = pixels;
        b->cap = bytes;
        b->w = c->packed_w;
        b->h = c->packed_h;
        b->bpp = 3;
        b->keyed = false;
        s_stream.reserved[i] = bytes;
        s_anim_cache_bytes += bytes;
    }
    return true;
}

static void anim_start(const sys_cmd_t *cmd, bool startup)
{
    int idx = cmd->index;
    if (!s_cfg.loaded || idx < 0 || idx >= SYS_MAX_ANIMS ||
        !s_cfg.anims[idx].valid) {
        ESP_LOGW(TAG, "unknown anim index %d (send sa:list)", idx);
        return;
    }
    anim_cfg_t *a = &s_cfg.anims[idx];
    bool captured_overlay = false;
    if (cmd->overlay_set && cmd->overlay) {
        /* 在任何缓存替换前拍下当前画面；新动画就绪后才冻结并显示。 */
        captured_overlay = overlay_capture();
    }
    if (cmd->overlay_set && !cmd->overlay) {
        /*
         * 显式替换先隐藏旧层并停止旧播放。anim_stop_playing() 会释放流式/
         * 紧凑缓存的乒乓缓冲，必须在下面为新动画准备缓冲之前完成，否则会把
         * 刚解出的首帧一起释放，动画就停在第一帧。
         */
        composition_clear();
    } else {
        /* 叠加已拍下旧画面。先隐藏控件再回收旧帧，保留其它图层。 */
        anim_stop_playing(true);
    }

    /* 播放优先：放弃其它动画的后台预加载，避免内存/时间互相挤占 */
    if (s_anim_job.active && (s_anim_job.streaming || s_anim_job.idx != idx)) {
        ESP_LOGI(TAG, "cancel background preload [%d] for play [%d]",
                 s_anim_job.idx, idx);
        anim_job_abort(false);
    }
    bool was_cached = s_anim_cache[idx].valid;
    int mode = (cmd->mirror_x ? 1 : 0) | (cmd->mirror_y ? 2 : 0);
    anim_cache_t *c = anim_cache_ensure(idx);
    if (c == NULL && !was_cached && s_cur_anim >= 0 && s_cur_anim != idx &&
        !s_anim_cache[s_cur_anim].pinned) {
        /* 大动画（3B/px）切换时旧缓存可能占满预算且被“正在播放”保护：
         * 用户已请求新动画，可以释放旧的来腾空间 */
        int old = s_cur_anim;
        ESP_LOGI(TAG, "play [%d]: release previous anim [%d] (%u KB) to make room",
                 idx, old, (unsigned)(s_anim_cache[old].bytes / 1024));
        anim_cache_release(old);
        s_cur_anim = -1;
        c = anim_cache_ensure(idx);
    }
    if (c == NULL) {
        anim_stop_playing(true);
        s_cur_anim = -1;
        ui_refresh();
        ESP_LOGE(TAG, "cannot start anim %d", idx);
        return;
    }
    /* 基础帧就绪后立即保护新缓存。首次生成镜像或分配解码缓冲时，
     * LRU 才能按需淘汰已隐藏的旧动画，常驻资源仍由 pinned 保护。 */
    s_cur_anim = idx;
    int count = c->count;
    int total_frames = a->frames;
    const img_buf_t *active = c->base;
    int initial_slot = 0;

    if (c->packed) {
        s_stream.mode = mode;
        if (!anim_packed_prepare_decode(c, idx) ||
            !anim_packed_decode(c, 0, &s_stream.buf[1], mode)) {
            ESP_LOGE(TAG, "packed anim [%d]: decode buffer allocation failed", idx);
            anim_stream_reset();
            anim_stop_playing(true);
            s_cur_anim = -1;
            ui_refresh();
            return;
        }
        s_stream.visible = 1;
        s_stream.ready = -1;
        s_stream.ready_cycle = 0;
        s_stream.ready_slot = 0;
        fill_frame_dsc_from(s_stream.buf, 1);
        initial_slot = 1;
        ESP_LOGI(TAG, "anim [%d] packed %d frames: RGB565 %u KB + alpha %u KB, decode ping-pong ready",
                 idx, count, (unsigned)((size_t)c->packed_w * c->packed_h * 2u * (size_t)count / 1024),
                 (unsigned)(c->bytes / 1024));
    } else if (mode != 0) {
        bool had_variant = c->mirror_valid[mode] && c->mirror_count[mode] == count;
        if (!had_variant) {
            ESP_LOGI(TAG, "building mirror %s variant in memory (no SD read)",
                     mode == 3 ? "xy" : (mode == 1 ? "x" : "y"));
        }
        if (!anim_cache_build_mirror(c, mode)) {
            ESP_LOGW(TAG, "mirror variant alloc failed, fallback to no mirror");
            mode = 0;
        } else {
            active = c->mirror[mode];
            ESP_LOGI(TAG, "mirror %s variant %s",
                     mode == 3 ? "xy" : (mode == 1 ? "x" : "y"),
                     had_variant ? "reused" : "built");
        }
    }

    if (!c->packed) {
        for (int i = 0; i < count; i++) {
            fill_frame_dsc_from(active, i);
        }
    }
    s_anim_frame_count = total_frames;
    s_cur_frame = 0;
    s_anim_active = true;
    s_play_times = cmd->times;
    s_play_cycles = 0;
    s_play_stop_frame = cmd->stop_frame;
    s_play_clean_frame = cmd->clean_frame;
    /* clean 与 stop 同时出现时按规范只生效 clean */
    if (s_play_clean_frame >= 0) {
        if (s_play_stop_frame >= 0) {
            ESP_LOGW(TAG, "both stop and clean given; clean wins");
        }
        s_play_stop_frame = -1;
    }
    if (s_play_stop_frame >= total_frames) {
        ESP_LOGW(TAG, "stop frame %d >= %d, clamp", s_play_stop_frame, total_frames);
        s_play_stop_frame = total_frames - 1;
    }
    if (s_play_clean_frame >= total_frames) {
        ESP_LOGW(TAG, "clean frame %d >= %d, clamp", s_play_clean_frame, total_frames);
        s_play_clean_frame = total_frames - 1;
    }
    s_play_back = cmd->report_back;
    s_play_reported = false;

    int x = cmd->x != INT_MIN ? cmd->x : a->x;
    int y = cmd->y != INT_MIN ? cmd->y : a->y;
    int fw = c->packed ? c->packed_w : active[0].w;
    int fh = c->packed ? c->packed_h : active[0].h;
    if (x == INT_MIN) {
        x = (LCD_H_RES - fw) / 2;
    }
    if (y == INT_MIN) {
        y = (LCD_V_RES - fh) / 2;
    }

    if (cmd->overlay_set) {
        if (cmd->overlay && captured_overlay) {
            overlay_activate();
            /* 旧画面已在底图里；隐藏旧控件，让新动画完整盖在上面。
             * 实时时钟等信号仍继续更新隐藏控件，后续 su ov 可再次显示。 */
            for (int i = 0; i < SYS_MAX_UIS; i++) {
                if (s_cfg.uis[i].obj != NULL) {
                    lv_obj_add_flag(s_cfg.uis[i].obj, LV_OBJ_FLAG_HIDDEN);
                }
            }
            for (int i = 0; i < SYS_MAX_IMAGES; i++) {
                if (s_cfg.images[i].obj != NULL) {
                    lv_obj_add_flag(s_cfg.images[i].obj, LV_OBJ_FLAG_HIDDEN);
                }
            }
        }
    }

    lv_img_set_src(s_anim_img, &s_frame_dsc[initial_slot]);
    s_stream.mode = mode;
    if (count < a->frames) {
        ESP_LOGI(TAG, "anim [%d] streaming %d frames (%d cached, %s)",
                 idx, total_frames, count,
                 mode == 0 ? "no mirror" : (mode == 3 ? "xy" : (mode == 1 ? "x" : "y")));
    }
    lv_obj_set_pos(s_anim_img, x, y);
    lv_obj_clear_flag(s_anim_img, LV_OBJ_FLAG_HIDDEN);
    if (startup) {
        lv_refr_now(s_lv_disp);
        ui_flush_pending();
        s_boot_play_ms = esp_log_timestamp();
    } else {
        ui_refresh();
    }
    s_anim_started_us = esp_timer_get_time();

    ESP_LOGI(TAG, "play [%d] %s at (%d,%d): %d ms/frame, times=%d, stop=%d, clean=%d, "
             "back=%d, cache=%s%s mirror=%s mode=%s",
             idx, a->name, x, y, a->interval_ms,
             cmd->times, s_play_stop_frame, s_play_clean_frame,
             cmd->report_back,
             was_cached ? "reused" : "loaded",
             c->pinned ? ",pinned" : "",
             mode == 0 ? "none" : (mode == 3 ? "xy" : (mode == 1 ? "x" : "y")),
             !cmd->overlay_set ? "legacy" : cmd->overlay ? (captured_overlay ? "overlay" : "overlay-fallback") : "replace");
}

static void anim_finish_at_target(int frame)
{
    s_cur_frame = frame;
    s_anim_active = false;
    if (s_play_clean_frame >= 0) {
        lv_obj_add_flag(s_anim_img, LV_OBJ_FLAG_HIDDEN);
        ESP_LOGI(TAG, "anim [%d] cleared at frame %d", s_cur_anim, frame);
    } else {
        ESP_LOGI(TAG, "anim [%d] paused at frame %d", s_cur_anim, frame);
    }
    ui_refresh();
}

/*
 * 时间轴是唯一时钟：每轮按 frame_ms 的累计时长定位目标帧，渲染快慢只决定
 * 哪些帧被呈现，不改变下一轮/下一帧的原素材时刻。异步预取仍一次一帧，
 * 但附带其所属轮次；早到的帧等时刻，迟到但仍是当前轮的帧用来追赶，
 * 更旧轮次的帧丢弃，缺口直接跳到当前目标，绝不把迟到时间滚入下一帧。
 */
/* Start preparing the next frame before the blocking display refresh. */
static void anim_prefetch_frame(anim_cache_t *cache, int desired,
                                uint64_t desired_cycle, bool stop_due,
                                bool packed, bool streaming)
{
    /* 普通整段缓存直接切换描述符，不能发起读卡或覆盖后台预加载任务。 */
    if (!packed && !streaming) {
        return;
    }
    int want = -1;
    uint64_t want_cycle = desired_cycle;
    if (stop_due) {
        want = desired;
    } else if (s_cur_frame != desired) {
        /* 迟到帧已作为追赶展示；紧接着预取当前真正到期的目标。 */
        want = desired;
        want_cycle = desired_cycle;
    } else if (desired + 1 < s_anim_frame_count) {
        want = desired + 1;
        want_cycle = desired_cycle;
    } else {
        want = 0;
        want_cycle = desired_cycle + 1;
    }
    /* streaming 的下一轮回环首帧常驻 base[0]，不需读取。 */
    if (streaming && want == 0) {
        want = -1;
    }
    if (want < 0 || s_stream.ready >= 0) {
        return;
    }
    if (streaming && s_anim_job.active && !s_anim_job.streaming) {
        ESP_LOGI(TAG, "stream [%d]: cancel preload [%d] for frame %d",
                 s_cur_anim, s_anim_job.idx, want);
        anim_job_abort(false);
    }
    if (streaming && s_anim_job.active) {
        return;
    }
    int slot = s_stream.visible == 1 ? 2 : 1;
    if (packed) {
        if (__atomic_load_n(&s_pdecode_state, __ATOMIC_ACQUIRE) == 0) {
            if (!anim_packed_decode_submit(cache, want, &s_stream.buf[slot],
                                           s_stream.mode, want_cycle) &&
                !anim_packed_decode(cache, want, &s_stream.buf[slot],
                                    s_stream.mode)) {
                ESP_LOGE(TAG, "packed anim [%d]: decode frame %d failed",
                         s_cur_anim, want);
                s_anim_active = false;
                return;
            }
            if (__atomic_load_n(&s_pdecode_state, __ATOMIC_ACQUIRE) == 0) {
                s_stream.ready = want;
                s_stream.ready_cycle = want_cycle;
                s_stream.ready_slot = slot;
            }
        }
    } else {
        s_anim_job = (anim_load_job_t){
            .active = true, .streaming = true, .phase = ANIM_JOB_OPEN,
            .idx = s_cur_anim, .frame = want, .count = s_anim_frame_count,
            .fd = -1, .dst = &s_stream.buf[slot],
            .playback_cycle = want_cycle,
            .started_us = esp_timer_get_time(),
        };
    }
}

static void anim_tick(void)
{
    if (!s_anim_active || s_anim_frame_count <= 0 ||
        s_cur_anim < 0 || s_cur_anim >= SYS_MAX_ANIMS ||
        s_anim_img == NULL) {
        return;
    }
    anim_cache_t *cache = &s_anim_cache[s_cur_anim];
    anim_cfg_t *a = &s_cfg.anims[s_cur_anim];
    bool packed = cache->packed;
    bool streaming = !packed && cache->count < s_anim_frame_count;
    uint64_t elapsed_us = (uint64_t)(esp_timer_get_time() - (int64_t)s_anim_started_us);
    anim_timeline_pos_t pos;
    if (!anim_timeline_at(a->frame_ms, a->frame_ms_count, s_anim_frame_count,
                          a->interval_ms, elapsed_us, &pos)) {
        ESP_LOGE(TAG, "anim [%d]: invalid timeline", s_cur_anim);
        s_anim_active = false;
        return;
    }

    if (packed) {
        int done = anim_packed_decode_poll();
        if (done > 0) {
            s_stream.ready = s_pdecode_req.frame;
            s_stream.ready_cycle = s_pdecode_req.cycle;
            s_stream.ready_slot = s_pdecode_req.dst == &s_stream.buf[2] ? 2 : 1;
        } else if (done < 0) {
            ESP_LOGE(TAG, "packed anim [%d]: decode frame %d failed",
                     s_cur_anim, s_pdecode_req.frame);
            s_anim_active = false;
            return;
        }
    }

    if (s_play_times > 0 && !s_play_reported &&
        pos.cycle >= (uint64_t)s_play_times) {
        s_play_reported = true;
        if (s_play_back) {
            send_over(s_cur_anim);
        }
        if (s_play_stop_frame >= 0 || s_play_clean_frame >= 0) {
            ESP_LOGI(TAG, "anim [%d] finished %d cycle(s), next %s frame %d",
                     s_cur_anim, s_play_times,
                     s_play_clean_frame >= 0 ? "clean at" : "pause at",
                     s_play_clean_frame >= 0 ? s_play_clean_frame
                                             : s_play_stop_frame);
        } else {
            ESP_LOGI(TAG, "anim [%d] finished %d cycle(s), continue",
                     s_cur_anim, s_play_times);
        }
    }
    s_play_cycles = pos.cycle > (uint64_t)INT_MAX ? INT_MAX : (int)pos.cycle;

    int stop_target = s_play_clean_frame >= 0 ? s_play_clean_frame
                                              : s_play_stop_frame;
    bool stop_due = false;
    if (s_play_reported && s_play_times > 0 && stop_target >= 0) {
        uint64_t stop_at_us = (uint64_t)s_play_times *
                              anim_timeline_total_ms(a->frame_ms, a->frame_ms_count,
                                                     s_anim_frame_count, a->interval_ms) * 1000ULL;
        for (int i = 0; i < stop_target; i++) {
            stop_at_us += (uint64_t)anim_timeline_frame_ms(a->frame_ms, a->frame_ms_count,
                                                           s_anim_frame_count, a->interval_ms, i) * 1000ULL;
        }
        stop_due = elapsed_us >= stop_at_us;
    }

    int desired = stop_due ? stop_target : pos.frame;
    uint64_t desired_cycle = stop_due ? (uint64_t)s_play_times : pos.cycle;
    if (stop_due && s_cur_frame == desired) {
        anim_finish_at_target(desired);
        return;
    }
    if (!stop_due && s_stream.ready >= 0 && s_stream.ready_cycle < pos.cycle) {
        s_stream.ready = -1;
        s_stream.ready_cycle = 0;
        s_stream.ready_slot = 0;
    }
    if (stop_due && s_stream.ready >= 0 && s_stream.ready != desired) {
        s_stream.ready = -1;
        s_stream.ready_cycle = 0;
        s_stream.ready_slot = 0;
    }

    if (desired != s_cur_frame) {
        int shown = -1;
        int slot = desired;
        if (!packed && !streaming) {
            shown = desired;
        } else if (streaming && desired == 0) {
            /* 流式播放的首帧常驻 base[0]，不占用乒乓槽。 */
            s_stream.ready = -1;
            s_stream.ready_cycle = 0;
            s_stream.ready_slot = 0;
            shown = 0;
            slot = 0;
        } else if (s_stream.ready >= 0 &&
                   (stop_due || s_stream.ready_cycle == desired_cycle)) {
            bool due = s_stream.ready == desired;
            bool catch_up = !stop_due && s_stream.ready_cycle == desired_cycle &&
                            s_stream.ready < desired;
            if (due || catch_up) {
                shown = s_stream.ready;
                slot = s_stream.ready_slot;
            }
        }
        if (shown >= 0) {
            if (packed || (streaming && slot != 0)) {
                fill_frame_dsc_from(s_stream.buf, slot);
            }
            lv_img_set_src(s_anim_img, &s_frame_dsc[slot]);
            if (packed || streaming) {
                s_stream.visible = slot;
                s_stream.ready = -1;
                s_stream.ready_cycle = 0;
                s_stream.ready_slot = 0;
            }
            s_cur_frame = shown;
            /*
             * Start the next decode before refreshing: the lower-priority
             * worker then overlaps SPI transfer instead of running after it.
             * At a pause/clean boundary there is no following frame to fetch.
             */
            if (!(stop_due && shown == desired)) {
                anim_prefetch_frame(cache, desired, desired_cycle, stop_due,
                                    packed, streaming);
            }
            lv_timer_ready(_lv_disp_get_refr_timer(s_lv_disp));
            ui_refresh();
            if (stop_due && shown == desired) {
                anim_finish_at_target(desired);
                return;
            }
        }
    }

    if (packed || streaming) {
        anim_prefetch_frame(cache, desired, desired_cycle, stop_due, packed, streaming);
    }
}

/* ============================ 常驻 / 预加载 / 卸载 ============================ */

static const char *res_class_name(res_class_t cls)
{
    switch (cls) {
    case RES_CLASS_ANIM: return "anim";
    case RES_CLASS_IMG:  return "img";
    case RES_CLASS_UI:   return "ui";
    case RES_CLASS_ALL:  return "all";
    }
    return "?";
}

/* [always] 的资源：初始化即加载并 pin，ul 不可卸载 */
static void preload_always(void)
{
    if (!s_cfg.loaded) {
        return;
    }
    for (int i = 0; i < s_cfg.always_count; i++) {
        const always_item_t *it = &s_cfg.always[i];
        switch (it->cls) {
        case RES_CLASS_ANIM: {
            if (!s_cfg.anims[it->num].valid) {
                continue;
            }
            anim_cache_t *c = anim_cache_ensure(it->num);
            if (c != NULL) {
                c->pinned = true;
                ESP_LOGI(TAG, "[always] anim [%d] %s pinned: %d frame(s), %u B",
                         it->num, s_cfg.anims[it->num].name, c->count,
                         (unsigned)c->bytes);
            } else {
                ESP_LOGE(TAG, "[always] anim [%d] preload failed",
                         it->num);
            }
            break;
        }
        case RES_CLASS_IMG: {
            image_cfg_t *im = &s_cfg.images[it->num];
            im->pinned = true;
            if (im->obj == NULL) {
                image_build_one(it->num);
            }
            ESP_LOGI(TAG, "[always] img[%d] '%s' pinned (%s)",
                     it->num, im->name, im->obj != NULL ? "loaded" : "missing");
            break;
        }
        case RES_CLASS_UI: {
            ui_cfg_t *u = &s_cfg.uis[it->num];
            u->pinned = true;
            if (u->obj == NULL) {
                ui_build_one(it->num);
            }
            ESP_LOGI(TAG, "[always] ui[%d] '%s' pinned", it->num, u->lab);
            break;
        }
        default:
            break;
        }
    }
}

/* PSRAM 占用统计；reply=true 时串口返回 "bk:ram,<百分比>" */
static void report_ram(bool reply)
{
    size_t total = heap_caps_get_total_size(IMAGE_MEMORY_CAPS);
    size_t freeb = heap_caps_get_free_size(IMAGE_MEMORY_CAPS);
    size_t used = total > freeb ? total - freeb : 0;
    int pct = 0;
    if (total > 0) {
        pct = (int)((used * 100u + total / 2u) / total);
    }

    int loaded = 0;
    for (int i = 0; i < SYS_MAX_ANIMS; i++) {
        if (s_anim_cache[i].valid) {
            loaded++;
        }
    }
    ESP_LOGI(TAG, "Image heap used %d%%: %u/%u KB (free %u KB), "
             "anim cache %u KB in %d anim(s)",
             pct, (unsigned)(used / 1024), (unsigned)(total / 1024),
             (unsigned)(freeb / 1024), (unsigned)(s_anim_cache_bytes / 1024),
             loaded);
    for (int i = 0; i < SYS_MAX_ANIMS; i++) {
        anim_cache_t *c = &s_anim_cache[i];
        if (c->valid) {
            ESP_LOGI(TAG, "  cache anim[%d] %s: %d frame(s), %u KB%s",
                     i, c->prefix, c->count, (unsigned)(c->bytes / 1024),
                     c->pinned ? " pinned" : "");
        }
    }
    if (s_stream.reserved[1] || s_stream.reserved[2]) {
        ESP_LOGI(TAG, "  stream buffers: %u KB reserved, ready=%d visible=%d",
                 (unsigned)((s_stream.reserved[1] + s_stream.reserved[2]) / 1024),
                 s_stream.ready, s_stream.visible);
    }

    if (reply && s_uart_ready) {
        char msg[32];
        int n = snprintf(msg, sizeof(msg), "bk:ram,%d\n", pct);
        if (n > 0) {
            protocol_write(msg, n);
            ESP_LOGI(TAG, "serial: %.*s", n - 1, msg);
        }
    }
}

static void cmd_preload(const sys_cmd_t *cmd)
{
    int n = cmd->res_num;
    switch (cmd->res_cls) {
    case RES_CLASS_ANIM: {
        if (n < 0 || n >= SYS_MAX_ANIMS || !s_cfg.anims[n].valid) {
            ESP_LOGW(TAG, "pl:anim,%d: invalid index", n);
            return;
        }
        /* 关键：预加载放到后台分片执行，播放中的动画不会停住 */
        if (!anim_job_begin(n)) {
            if (s_anim_job.active && s_anim_job.streaming) {
                ESP_LOGW(TAG, "preload anim [%d]: busy while streaming anim [%d]",
                         n, s_cur_anim);
            } else if (!s_anim_job.active && !s_anim_cache[n].valid) {
                ESP_LOGE(TAG, "preload anim [%d] %s failed", n,
                         s_cfg.anims[n].name);
            }
            return;
        }
        ESP_LOGI(TAG, "preload anim [%d] %s: queued in background%s", n,
                 s_cfg.anims[n].name,
                 s_anim_active ? ", playback keeps running" : "");
        return;
    }
    case RES_CLASS_IMG: {
        if (cmd->show) {
            image_show_runtime(cmd);
            break;
        }
        if (n < 0 || n >= SYS_MAX_IMAGES || !s_cfg.images[n].valid) {
            ESP_LOGW(TAG, "pl:img,%d: invalid index", n);
            return;
        }
        bool was = s_cfg.images[n].obj != NULL;
        if (!was && image_build_one(n)) {
            lv_obj_move_to_index(s_cfg.images[n].obj, 0);  /* 保持在底层 */
        }
        ESP_LOGI(TAG, "preload img[%d] '%s': %s", n, s_cfg.images[n].name,
                 was ? "already loaded" :
                 (s_cfg.images[n].obj != NULL ? "loaded" : "failed"));
        break;
    }
    case RES_CLASS_UI: {
        if (n < 0 || n >= SYS_MAX_UIS || !s_cfg.uis[n].valid) {
            ESP_LOGW(TAG, "pl:ui,%d: invalid index", n);
            return;
        }
        bool was = s_cfg.uis[n].obj != NULL;
        if (!was) {
            ui_build_one(n);
        }
        ESP_LOGI(TAG, "preload ui[%d] '%s': %s", n,
                 s_cfg.uis[n].name[0] ? s_cfg.uis[n].name : s_cfg.uis[n].lab,
                 was ? "already loaded" : "loaded");
        break;
    }
    default:
        ESP_LOGW(TAG, "pl:%s is not supported", res_class_name(cmd->res_cls));
        return;
    }
    ui_refresh();
}

static void cmd_unload(const sys_cmd_t *cmd)
{
    /* 冻结底图只是屏幕副本，不属于任何可保留资源；卸载时一并隐藏。 */
    overlay_hide();
    /* ul:n,<class>,<num>：反选卸载——保留指定资源，卸载其它所有非常驻资源 */
    if (cmd->res_inverse) {
        bool keep_anim = cmd->res_cls == RES_CLASS_ANIM;
        bool keep_img = cmd->res_cls == RES_CLASS_IMG;
        bool keep_ui = cmd->res_cls == RES_CLASS_UI;
        int keep = cmd->res_num;
        if (s_anim_job.active &&
            !(keep_anim && s_anim_job.idx == keep)) {
            anim_job_abort(false);
        }
        int released = 0;
        for (int i = 0; i < SYS_MAX_ANIMS; i++) {
            anim_cache_t *c = &s_anim_cache[i];
            if (!c->valid || c->pinned) {
                continue;
            }
            if (keep_anim && i == keep) {
                ESP_LOGI(TAG, "ul:n: keep anim [%d] %s", i, c->prefix);
                continue;
            }
            anim_cache_release(i);
            released++;
        }
        for (int i = 0; i < SYS_MAX_IMAGES; i++) {
            image_cfg_t *im = &s_cfg.images[i];
            if (!im->valid || im->pinned) {
                continue;
            }
            if (keep_img && i == keep) {
                ESP_LOGI(TAG, "ul:n: keep img[%d] '%s'", i, im->name);
                continue;
            }
            if (im->obj != NULL) {
                lv_obj_del(im->obj);
                im->obj = NULL;
            }
            img_buf_release(&im->buf);
            released++;
        }
        for (int i = 0; i < SYS_MAX_UIS; i++) {
            ui_cfg_t *u = &s_cfg.uis[i];
            if (!u->valid || u->pinned) {
                continue;
            }
            if (keep_ui && i == keep) {
                ESP_LOGI(TAG, "ul:n: keep ui[%d] '%s'", i, u->name);
                continue;
            }
            ui_delete_parts(u);
            released++;
        }
        ui_signal_registry_rebuild();
        ESP_LOGI(TAG, "ul:n,%s,%d: released %d resource(s), kept %s,%d",
                 res_class_name(cmd->res_cls), keep, released,
                 res_class_name(cmd->res_cls), keep);
        ui_refresh();
        ui_log_mem("ul:n");
        return;
    }

    if (cmd->res_cls == RES_CLASS_ALL) {
        if (s_anim_job.active) {
            anim_job_abort(false);
        }
        int released = 0;
        for (int i = 0; i < SYS_MAX_ANIMS; i++) {
            anim_cache_t *c = &s_anim_cache[i];
            if (!c->valid) {
                continue;
            }
            if (c->pinned) {
                ESP_LOGI(TAG, "ul:all: keep anim [%d] %s (pinned by [always])",
                         i, c->prefix);
                continue;
            }
            anim_cache_release(i);
            released++;
        }
        for (int i = 0; i < SYS_MAX_IMAGES; i++) {
            image_cfg_t *im = &s_cfg.images[i];
            if (!im->valid) {
                continue;
            }
            if (im->pinned) {
                ESP_LOGI(TAG, "ul:all: keep img[%d] '%s' (pinned)", i, im->name);
                continue;
            }
            if (im->obj != NULL) {
                lv_obj_del(im->obj);
                im->obj = NULL;
            }
            img_buf_release(&im->buf);
        }
        for (int i = 0; i < SYS_MAX_UIS; i++) {
            ui_cfg_t *u = &s_cfg.uis[i];
            if (!u->valid) {
                continue;
            }
            if (u->pinned) {
                ESP_LOGI(TAG, "ul:all: keep ui[%d] '%s' (pinned)", i, u->name);
                continue;
            }
            ui_delete_parts(u);
        }
        ui_signal_registry_rebuild();
        /* ml 动态组件也属于“已加载资源”：ul:all 一并删除 */
        int ml_cleared = 0;
        for (int i = 0; i < SYS_ML_MAX; i++) {
            if (s_ml_comps[i].used) {
                ml_cleared++;
            }
        }
        ml_clear_all();
        ESP_LOGI(TAG, "ul:all: released %d anim cache(s), non-pinned img/ui, "
                 "%d ml component(s)", released, ml_cleared);
        ui_refresh();
        ui_log_mem("ul:all");
        return;
    }

    int n = cmd->res_num;
    switch (cmd->res_cls) {
    case RES_CLASS_ANIM: {
        if (n < 0 || n >= SYS_MAX_ANIMS) {
            return;
        }
        if (s_anim_job.active && s_anim_job.idx == n) {
            bool streaming = s_anim_job.streaming;
            anim_job_abort(false);
            if (!streaming) {
                ESP_LOGI(TAG, "ul:anim,%d: background preload cancelled", n);
                return;
            }
            /* A streaming read belongs to the live animation, not a preload. */
        }
        anim_cache_t *c = &s_anim_cache[n];
        if (!c->valid) {
            ESP_LOGI(TAG, "ul:anim,%d: not loaded", n);
            return;
        }
        if (c->pinned) {
            ESP_LOGW(TAG, "ul:anim,%d: pinned by [always], refused", n);
            return;
        }
        size_t before = s_anim_cache_bytes;
        anim_cache_release(n);
        ESP_LOGI(TAG, "ul:anim,%d: released %u KB (anim cache now %u KB)",
                 n, (unsigned)((before - s_anim_cache_bytes) / 1024),
                 (unsigned)(s_anim_cache_bytes / 1024));
        break;
    }
    case RES_CLASS_IMG: {
        if (n < 0 || n >= SYS_MAX_IMAGES || !s_cfg.images[n].valid) {
            return;
        }
        image_cfg_t *im = &s_cfg.images[n];
        if (im->pinned) {
            ESP_LOGW(TAG, "ul:img,%d: pinned by [always], refused", n);
            return;
        }
        if (im->obj != NULL) {
            lv_obj_del(im->obj);
            im->obj = NULL;
        }
        img_buf_release(&im->buf);
        ESP_LOGI(TAG, "ul:img,%d: released", n);
        break;
    }
    case RES_CLASS_UI: {
        if (n < 0 || n >= SYS_MAX_UIS || !s_cfg.uis[n].valid) {
            return;
        }
        ui_cfg_t *u = &s_cfg.uis[n];
        if (u->pinned) {
            ESP_LOGW(TAG, "ul:ui,%d: pinned by [always], refused", n);
            return;
        }
        ui_delete_parts(u);
        ui_signal_registry_rebuild();
        ESP_LOGI(TAG, "ul:ui,%d: released", n);
        break;
    }
    default:
        break;
    }
    ui_refresh();
    ui_log_mem("ul");
}

/* ============================ TF 卡配置写入与恢复 ============================ */

/* 串口应答（同时写日志），msg 自带换行 */
static void sd_reply(const char *msg)
{
    if (s_uart_ready) {
        protocol_write(msg, strlen(msg));
    }
    if (!strncmp(msg, "cfg:", 4)) return;  /* Never echo configuration bytes into logs. */
    size_t n = strlen(msg);
    if (n > 0 && msg[n - 1] == '\n') {
        n--;
    }
    ESP_LOGI(TAG, "serial: %.*s", (int)n, msg);
}

/* 恢复日志中的路径必须是 /sdcard 下的相对路径 */
static bool sd_update_rel_valid(const char *rel)
{
    if (rel[0] == '\0' || rel[0] == '/') {
        return false;
    }
    if (strlen(rel) >= SYS_PATH_MAX - 8) {
        return false;
    }
    if (strstr(rel, "..") != NULL) {
        return false;
    }
    const char *end = rel + strcspn(rel, "/");
    if (end - rel == 10 && ascii_ieq_n(rel, "ppsync.", 7) &&
        (ascii_ieq_n(rel + 7, "new", 3) || ascii_ieq_n(rel + 7, "bak", 3) ||
         ascii_ieq_n(rel + 7, "txn", 3))) {
        return false;
    }
    for (const char *p = rel; *p != '\0'; p++) {
        if (*p == '\\' || *p == ':' || *p == ',' || (unsigned char)*p < 0x20 ||
            ((*p == '.' || *p == ' ') && (p[1] == '/' || p[1] == '\0'))) {
            return false;
        }
    }
    return true;
}

/* Only one file is transferred at a time. Keep the journal and staging
 * files on the same FAT volume as the destination. */
#define SYNC_NEW SD_MOUNT_POINT "/ppsync.new"
#define SYNC_BAK SD_MOUNT_POINT "/ppsync.bak"
#define SYNC_TXN SD_MOUNT_POINT "/ppsync.txn"

static bool sd_update_remove(const char *path)
{
    return unlink(path) == 0 || errno == ENOENT;
}

static bool sd_update_close(FILE *fp)
{
    bool synced = fflush(fp) == 0 && fsync(fileno(fp)) == 0;
    return fclose(fp) == 0 && synced;
}

static bool sd_update_recover(void)
{
    struct stat st;
    bool has_backup = stat(SYNC_BAK, &st) == 0;
    if (!has_backup && errno != ENOENT) {
        return false;
    }
    if (has_backup) {
        char rel[SYS_PATH_MAX];
        FILE *fp = fopen(SYNC_TXN, "rb");
        size_t len = fp != NULL ? fread(rel, 1, sizeof(rel), fp) : 0;
        bool valid = fp != NULL && !ferror(fp) && len > 1 &&
                     len < sizeof(rel) && rel[len - 1] == '\n';
        if (fp != NULL) {
            fclose(fp);
        }
        if (valid) {
            rel[len - 1] = '\0';
            valid = strlen(rel) == len - 1 && sd_update_rel_valid(rel);
        }
        if (!valid) {
            ESP_LOGE(TAG, "Resource update recovery: invalid journal; backup retained");
            return false;
        }

        char path[SYS_PATH_MAX + 16];
        snprintf(path, sizeof(path), SD_MOUNT_POINT "/%s", rel);
        if (stat(path, &st) == 0) {
            if (!S_ISREG(st.st_mode) || !sd_update_remove(SYNC_BAK)) {
                return false;
            }
        } else if (errno != ENOENT || rename(SYNC_BAK, path) != 0) {
            ESP_LOGE(TAG, "Resource update recovery: could not restore %s", rel);
            return false;
        }
    }
    return sd_update_remove(SYNC_NEW) && sd_update_remove(SYNC_TXN);
}

static bool sd_update_commit(const char *path, const char *rel)
{
    struct stat st;
    if (stat(path, &st) != 0) {
        return errno == ENOENT && rename(SYNC_NEW, path) == 0;
    }
    if (!S_ISREG(st.st_mode)) {
        return false;
    }

    FILE *journal = fopen(SYNC_TXN, "wb");
    if (journal == NULL) {
        return false;
    }
    bool wrote_path = fprintf(journal, "%s\n", rel) > 0;
    if (!sd_update_close(journal) || !wrote_path || rename(path, SYNC_BAK) != 0) {
        return false;
    }
    return rename(SYNC_NEW, path) == 0;
}

/* ============================ 系统动作 ============================ */

static void system_read_config(void)
{
    if (!sys_config_load()) {
        touch_set_config(s_touch_defaults, s_default_pins);
        sys_config_free_timelines(&s_cfg);
        memset(&s_cfg, 0, sizeof(s_cfg));
    }
    network_default_mirror((s_cfg.mirror_x ? 1 : 0) | (s_cfg.mirror_y ? 2 : 0));
}

static bool system_apply_config(void);
static bool system_reload(void)
{
    anim_job_abort(false);
    if (s_boot_anim_pending) {
        splash_close();
    }
    anim_stop_playing(true);
    s_cur_anim = -1;
    s_anim_frame_count = 0;
    anim_cache_release_all();
    sys_config_free_timelines(&s_cfg);
    ui_delete_dynamic();

    system_read_config();
    return system_apply_config();
}

static bool system_apply_config(void)
{
    if (!s_cfg.loaded) {
        splash_close();
        ESP_LOGE(TAG, "config not loaded; showing background only");
        if (s_lv_disp != NULL) {
            ui_set_screen_style();
            lv_obj_invalidate(lv_scr_act());
            ui_refresh();
        }
        print_config_list();
        return false;
    }

    memset(s_btn_state, 0, sizeof(s_btn_state));
    ui_build_from_config();
    /* Run once after the first successful load, including a delayed mount. */
    static bool startup_done;
    const event_cfg_t *boot = &s_cfg.events[EVT_UPSD];
    if (!startup_done && boot->count == 1) {
        char action[EVT_ACTION_LEN];
        snprintf(action, sizeof(action), "%s", boot->actions[0]);
        event_normalize_cmd(action);
        if (ascii_ieq_n(action, "sa:", 3) && isdigit((unsigned char)action[3])) {
            startup_done = true;
            preload_always();
            lv_fs_selftest();
            handle_sa_fields(action + 3, true);
            if (!s_boot_anim_pending) {
                splash_close();
            }
            return true;
        }
    }
    preload_always();
    splash_close();
    lv_fs_selftest();
    ui_debug_stats();
    print_config_list();
    if (!startup_done) {
        startup_done = true;
        event_apply(EVT_UPSD);
    }
    return true;
}

/* Only the render task owns this transfer and changes the active config. */
static int cfg_ui = -1;
static unsigned cfg_base_crc, cfg_old_crc;
static bool cfg_replace;

static bool web_path(unsigned id, char *rel, size_t cap)
{
    if (id >= SYS_MAX_UIS) return false;
    snprintf(rel, cap, "ui/web%u.txt", id);
    return true;
}

static bool file_matches(const char *path, unsigned expected)
{
    FILE *fp = fopen(path, "rb");
    if (!fp) return false;
    uint8_t buf[512];
    uint32_t sum = 0xffffffffu;
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), fp)) > 0)
        sum = img_crc32_update(sum, buf, n);
    bool ok = !ferror(fp) && ftell(fp) > 0 && ~sum == expected;
    fclose(fp);
    return ok;
}

static void cfg_check_image(const char *arg)
{
    const char *rel = strchr(arg, ',');
    unsigned sum;
    if (!rel || !sd_update_rel_valid(++rel) || strlen(rel) < 8 ||
        !ascii_ieq(rel + strlen(rel) - 7, ".espimg")) {
        sd_reply("cfg:err,path\n");
        return;
    }
    char path[SYS_PATH_MAX + 16];
    snprintf(path, sizeof(path), SD_MOUNT_POINT "/%s", rel);
    struct stat st;
    bool present = stat(path, &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 0;
    bool ok = present && (!strncmp(arg, "-,", 2) ||
              (sscanf(arg, "%8x", &sum) == 1 && file_matches(path, sum)));
    sd_reply(ok ? "cfg:ok\n" : "cfg:err,image\n");
}

static uint8_t *cfg_text;
static bool cfg_reading;
static unsigned cfg_size, cfg_used, cfg_crc;
static TickType_t cfg_activity;

static void cfg_finish(const char *reply)
{
    free(cfg_text);
    cfg_text = NULL;
    cfg_ui = -1;
    cfg_reading = false;
    if (reply) sd_reply(reply);
}

static const char *cfg_install(void)
{
    if (cfg_used != cfg_size || img_crc32(cfg_text, cfg_size) != cfg_crc)
        return "cfg:err,crc\n";
    if (!sd_update_recover()) return "cfg:err,storage\n";
    FILE *out = fopen(SYNC_NEW, "wb");
    if (!out) return "cfg:err,storage\n";
    bool wrote = fwrite(cfg_text, 1, cfg_size, out) == cfg_size;
    if (!sd_update_close(out) || !wrote || !sd_update_commit(CFG_PATH, "config.txt")) {
        sd_update_recover();
        return "cfg:err,storage\n";
    }
    if (!system_reload()) {
        /* Removing the rejected replacement lets recovery restore the backup. */
        if (!sd_update_remove(CFG_PATH) || !sd_update_recover())
            return "cfg:err,storage\n";
        system_reload();
        return "cfg:err,invalid\n";
    }
    return sd_update_recover() ? "cfg:ok\n" : "cfg:err,cleanup\n";
}

/* A new descriptor is durable before its index is appended. Existing web
 * slots replace only their descriptor and never rewrite config.txt. */
static const char *cfg_install_ui(void)
{
    char rel[32], path[64];
    if (!web_path(cfg_ui, rel, sizeof(rel)) || cfg_used != cfg_size ||
        cfg_size < 5 || memcmp(cfg_text, "[ui]", 4) ||
        img_crc32(cfg_text, cfg_size) != cfg_crc) return "cfg:err,crc\n";
    if (!sd_update_recover()) return "cfg:err,storage\n";
    snprintf(path, sizeof(path), SD_MOUNT_POINT "/%s", rel);
    ui_cfg_t *slot = &s_cfg.uis[cfg_ui];
    struct stat st;
    if (cfg_replace) {
        if (!slot->valid || strcmp(slot->dir, rel) || !file_matches(path, cfg_old_crc))
            return "cfg:err,changed\n";
    } else if (slot->valid || stat(path, &st) == 0 || errno != ENOENT) {
        return "cfg:err,occupied\n";
    }
    FILE *fp = fopen(CFG_PATH, "rb");
    if (!fp) return "cfg:err,open\n";
    uint8_t *base = malloc(65537);
    size_t len = base ? fread(base, 1, 65537, fp) : 0;
    bool ok = len && len <= 65536 && !ferror(fp) && img_crc32(base, len) == cfg_base_crc;
    fclose(fp);
    if (!ok) {
        free(base);
        return "cfg:err,changed\n";
    }
    if (!cfg_replace) {
        base[len] = 0;
        const char *nl = strstr((char *)base, "\r\n") ? "\r\n" : "\n";
        int n = snprintf((char *)base + len, 65537 - len,
            "%s%s[ui:%d]%sname=web%d%sdir=%s%slv=1%s",
            nl, nl, cfg_ui, nl, cfg_ui, nl, rel, nl, nl);
        if (n <= 0 || (size_t)n > 65536 - len) {
            free(base);
            return "cfg:err,size\n";
        }
        len += n;
    }
    if (mkdir(SD_MOUNT_POINT "/ui", 0775) && errno != EEXIST) {
        free(base);
        return "cfg:err,storage\n";
    }
    fp = fopen(SYNC_NEW, "wb");
    bool wrote = fp && fwrite(cfg_text, 1, cfg_size, fp) == cfg_size;
    if (!fp || !sd_update_close(fp) || !wrote || !sd_update_commit(path, rel)) {
        free(base);
        sd_update_recover();
        return "cfg:err,storage\n";
    }
    if (cfg_replace) {
        free(base);
        if (!system_reload()) {
            if (!sd_update_remove(path) || !sd_update_recover()) return "cfg:err,storage\n";
            system_reload();
            return "cfg:err,invalid\n";
        }
        return sd_update_recover() ? "cfg:ok\n" : "cfg:err,cleanup\n";
    }
    free(cfg_text);
    cfg_text = base;
    cfg_used = cfg_size = len;
    cfg_crc = img_crc32(base, len);
    const char *result = cfg_install();
    if (strcmp(result, "cfg:ok\n") && file_matches(CFG_PATH, cfg_base_crc))
        sd_update_remove(path);
    return result;
}

static int cfg_digit(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

/* Snapshot the active resource file once. Read sessions cannot commit writes. */
// Separate TF snapshot for the Windows plugin manager. Never reload config.txt.
#define PLUGINS_SLOT (-2)
#define PLUGINS_FILE "plugins.txt"
#define PLUGINS_PATH SD_MOUNT_POINT "/" PLUGINS_FILE

static const char *cfg_install_plugins(void)
{
    static const char header[] = "PPPLUGIN1\n{";
    if (cfg_used != cfg_size || img_crc32(cfg_text, cfg_size) != cfg_crc)
        return "cfg:err,crc\n";
    if (cfg_size < sizeof(header) || memcmp(cfg_text, header, sizeof(header)-1)
        || cfg_text[cfg_size-1] != '}') return "cfg:err,invalid\n";
    if (!sd_update_recover()) return "cfg:err,storage\n";
    struct stat st;
    if (cfg_replace ? !file_matches(PLUGINS_PATH, cfg_base_crc)
                    : (stat(PLUGINS_PATH, &st) == 0 || errno != ENOENT))
        return "cfg:err,changed\n";
    FILE *fp = fopen(SYNC_NEW, "wb");
    if (!fp) return "cfg:err,storage\n";
    bool wrote = fwrite(cfg_text, 1, cfg_size, fp) == cfg_size;
    if (!sd_update_close(fp) || !wrote || !file_matches(SYNC_NEW, cfg_crc) ||
        !sd_update_commit(PLUGINS_PATH, PLUGINS_FILE)) {
        sd_update_recover();
        return "cfg:err,storage\n";
    }
    return sd_update_recover() ? "cfg:ok\n" : "cfg:err,cleanup\n";
}

static void cfg_read_chunk(unsigned offset, int ui)
{
    if (!offset) {
        if (cfg_text && !cfg_reading) {
            sd_reply("cfg:err,busy\n");
            return;
        }
        cfg_finish(NULL);
        char rel[32], path[64];
        if (ui >= 0) {
            if (!web_path(ui, rel, sizeof(rel)) || strcmp(s_cfg.uis[ui].dir, rel)) {
                sd_reply("cfg:err,occupied\n");
                return;
            }
            snprintf(path, sizeof(path), SD_MOUNT_POINT "/%s", rel);
        }
        cfg_ui = ui;
        if (ui == PLUGINS_SLOT && (!s_sd_mounted || !s_sd_card)) {
            sd_reply("cfg:err,card\n");
            return;
        }
        FILE *fp = s_sd_mounted ? fopen(ui == PLUGINS_SLOT ? PLUGINS_PATH :
                                       (ui >= 0 ? path : CFG_PATH), "rb") : NULL;
        if (!fp && ui == PLUGINS_SLOT && errno == ENOENT) {
            sd_reply("cfg:err,missing\n");
            return;
        }
        if (!fp) {
            sd_reply("cfg:err,open\n");
            return;
        }
        cfg_text = malloc(65537);
        cfg_size = cfg_text ? fread(cfg_text, 1, 65537, fp) : 0;
        bool failed = ferror(fp);
        fclose(fp);
        if (failed || !cfg_size || cfg_size > 65536 || memchr(cfg_text, 0, cfg_size)) {
            cfg_finish("cfg:err,read\n");
            return;
        }
        cfg_crc = img_crc32(cfg_text, cfg_size);
        cfg_used = 0;
        cfg_reading = true;
    }
    if (!cfg_reading || ui != cfg_ui || offset != cfg_used) {
        sd_reply("cfg:err,offset\n");
        return;
    }
    char reply[240];
    int n = snprintf(reply, sizeof(reply), "cfg:file,%u,%08x,%u,", cfg_size, cfg_crc, offset);
    const char *hex = "0123456789abcdef";
    while (cfg_used < cfg_size && cfg_used - offset < 96) {
        uint8_t c = cfg_text[cfg_used++];
        reply[n++] = hex[c >> 4];
        reply[n++] = hex[c & 15];
    }
    reply[n++] = '\n';
    reply[n] = 0;
    cfg_activity = xTaskGetTickCount();
    if (cfg_used == cfg_size) cfg_finish(NULL);
    sd_reply(reply);
}

static atomic_bool s_testing;
// Called only by the render task, like cfg_command. Binary blocks never
// enter the UART parser. The journal is shared with cfg only at commit.
#define LAN_TMP SD_MOUNT_POINT "/ppfile.tmp"
#define LAN_LIMIT (16u*1024u*1024u)
static bool asset_path(const char *rel) {
    const char *ext=strrchr(rel,'.');
    if (!ext || strchr(rel,'~') || strstr(rel,"//")) return false;
    if (!strncmp(rel,"ui/",3)) return ascii_ieq(ext,".txt");
    if (!strncmp(rel,"fonts/",6)) return ascii_ieq(ext,".bin") || ascii_ieq(ext,".txt");
    return (!strncmp(rel,"anim/",5) || !strncmp(rel,"images/",7) ||
            !strncmp(rel,"img/",4)) && ascii_ieq(ext,".espimg");
}

static size_t file_request(char *req, size_t len, char *out, size_t cap) {
    static char current[SYS_PATH_MAX];
    static unsigned cursor,total,expected,rolling;
    if (!s_sd_card || !s_sd_mounted) return snprintf(out,cap,"ERR TF");
    if (cfg_text || atomic_load(&s_testing)) return snprintf(out,cap,"ERR busy");
    char *body=memchr(req,'\n',len);
    if (!body || body==req || memchr(req,0,body-req)) return snprintf(out,cap,"ERR header");
    *body++=0;
    size_t count=len-(body-req);
    unsigned off,size,crc;
    int pos=0;
    if (sscanf(req+1," %u %u %x %n",&off,&size,&crc,&pos)!=3 || !pos)
        return snprintf(out,cap,"ERR fields");
    char *rel=req+1+pos;
    if (ascii_ieq(rel,"ppfile.tmp") || (*rel && !sd_update_rel_valid(rel)) || strpbrk(rel,"*?\"<>|") ||
        (*req!='L' && !*rel)) return snprintf(out,cap,"ERR path");
    char path[SYS_PATH_MAX+16];
    snprintf(path,sizeof(path),SD_MOUNT_POINT "/%s",rel);
    if (*req=='L') {
        DIR *dir=opendir(*rel ? path : SD_MOUNT_POINT);
        if (!dir) return snprintf(out,cap,"ERR directory");
        size_t n=0;
        unsigned i=0;
        struct dirent *e;
        while ((e=readdir(dir))) {
            if (!sd_update_rel_valid(e->d_name) || ascii_ieq(e->d_name,"ppfile.tmp")) continue;
            if (i++<off) continue;
            if (n+strlen(e->d_name)+8>=cap) {
                n+=snprintf(out+n,cap-n,"+\n");
                break;
            }
            n+=snprintf(out+n,cap-n,"%c%s\n",e->d_type==DT_DIR?'D':'F',e->d_name);
        }
        closedir(dir);
        return n;
    }
    if (*req=='G' || *req=='C') {
        FILE *fp=fopen(path,"rb");
        if (!fp) return snprintf(out,cap,errno==ENOENT?"MISS":"ERR open");
        bool ok=!fseek(fp,0,SEEK_END);
        long end=ftell(fp);
        ok=ok && end>=0 && end<=LAN_LIMIT && off<=end && !fseek(fp,off,SEEK_SET);
        size_t n=0;
        unsigned sum=~0u;
        while (ok && off+n<end) {
            size_t part=fread(out+32,1,cap-32,fp);
            if (!part) { ok=false; break; }
            n+=part;
            if (*req=='G') break;
            sum=img_crc32_update(sum,(uint8_t *)out+32,part);
            if (n%(16*(cap-32))==0) vTaskDelay(1);
        }
        ok=ok && !ferror(fp);
        fclose(fp);
        if (!ok) return snprintf(out,cap,"ERR read");
        if (*req=='C') return snprintf(out,cap,"%ld %08x",end,~sum);
        memset(out,0,32);
        snprintf(out,32,"OK %ld",end);
        return n+32;
    }
    if (*req!='P' || !asset_path(rel) || !count || size>LAN_LIMIT || off>size || count>size-off)
        return snprintf(out,cap,"ERR resource");
    if (!off) {
        for (char *p=path+strlen(SD_MOUNT_POINT)+1; *p; p++) {
            if (*p!='/') continue;
            *p=0;
            if (mkdir(path,0755) && errno!=EEXIST) return snprintf(out,cap,"ERR mkdir");
            *p='/';
        }
        strcpy(current,rel);
        total=size; expected=crc; cursor=0; rolling=~0u;
    }
    if (off!=cursor || total!=size || crc!=expected || strcmp(current,rel))
        return snprintf(out,cap,"ERR offset");
    FILE *fp=fopen(LAN_TMP,off?"ab":"wb");
    if (!fp) return snprintf(out,cap,"ERR create");
    bool ok=!fseek(fp,0,SEEK_END) && ftell(fp)==off && fwrite(body,1,count,fp)==count;
    if (!sd_update_close(fp) || !ok) return snprintf(out,cap,"ERR write");
    rolling=img_crc32_update(rolling,(const uint8_t *)body,count);
    cursor+=count;
    if (cursor==total) {
        current[0]=0;
        if (~rolling!=expected) return snprintf(out,cap,"ERR CRC");
        if (!sd_update_recover() || rename(LAN_TMP,SYNC_NEW) || !sd_update_commit(path,rel)) {
            sd_update_recover();
            return snprintf(out,cap,"ERR commit");
        }
        if (!sd_update_recover()) return snprintf(out,cap,"ERR cleanup");
    }
    return snprintf(out,cap,"OK %u",cursor);
}

static void cfg_command(const char *line)
{
    unsigned size, crc;
    char extra;
    unsigned read_offset;
    if (sscanf(line, "cfg:read,%u%c", &read_offset, &extra) == 1) {
        cfg_read_chunk(read_offset, -1);
        return;
    }
    unsigned ui, base, previous = 0;
    if (!strncmp(line, "cfg:image,", 10)) {
        cfg_check_image(line + 10);
        return;
    }
    if (sscanf(line, "cfg:webread,%u,%u%c", &read_offset, &ui, &extra) == 2 && ui < SYS_MAX_UIS) {
        cfg_read_chunk(read_offset, (int)ui);
        return;
    }
    if (sscanf(line, "cfg:pluginread,%u%c", &read_offset, &extra) == 1) {
        cfg_read_chunk(read_offset, PLUGINS_SLOT);
        return;
    }
    char expected[9];
    bool plugins = sscanf(line, "cfg:plugins,%u,%8x,%8[a-z0-9]%c", &size, &crc, expected, &extra) == 3;
    bool replace = sscanf(line, "cfg:web,%u,%8x,%u,%8x,%8x%c", &size, &crc, &ui, &base, &previous, &extra) == 5;
    bool web = replace || sscanf(line, "cfg:web,%u,%8x,%u,%8x%c", &size, &crc, &ui, &base, &extra) == 4;
    if (plugins || web || sscanf(line, "cfg:begin,%u,%8x%c", &size, &crc, &extra) == 2) {
        cfg_finish(NULL);
        if (plugins) {
            cfg_ui = PLUGINS_SLOT;
            cfg_replace = strcmp(expected, "new") != 0;
            if (cfg_replace && (strlen(expected) != 8 || sscanf(expected, "%8x%c", &cfg_base_crc, &extra) != 1)) {
                sd_reply("cfg:err,invalid\n");
                return;
            }
        } else if (web) {
            if (ui >= SYS_MAX_UIS) { sd_reply("cfg:err,slot\n"); return; }
            cfg_ui = (int)ui;
            cfg_replace = replace;
            cfg_base_crc = base;
            cfg_old_crc = previous;
        }
        if (!s_sd_mounted || !s_sd_card) {
            sd_reply("cfg:err,card\n");
            return;
        }
        if (!size || size > 65536 || !(cfg_text = malloc(size))) {
            sd_reply("cfg:err,size\n");
            return;
        }
        cfg_size = size;
        cfg_crc = crc;
        cfg_used = 0;
    } else if (!cfg_text || cfg_reading) {
        sd_reply("cfg:err,session\n");
        return;
    } else if (!strcmp(line, "cfg:end")) {
        cfg_finish(cfg_ui == PLUGINS_SLOT ? cfg_install_plugins() :
                   cfg_ui >= 0 ? cfg_install_ui() : cfg_install());
        return;
    } else {
        int pos = 0;
        unsigned offset;
        if (sscanf(line, "cfg:data,%u,%n", &offset, &pos) != 1 || !pos ||
            offset != cfg_used || !line[pos]) {
            cfg_finish("cfg:err,offset\n");
            return;
        }
        for (const char *p = line + pos; *p; p += 2) {
            int hi = cfg_digit(p[0]), lo = cfg_digit(p[1]);
            int c = hi * 16 + lo;
            if (hi < 0 || lo < 0 || cfg_used >= cfg_size ||
                (c < 32 && c != '\r' && c != '\n' && c != '\t')) {
                cfg_finish("cfg:err,text\n");
                return;
            }
            cfg_text[cfg_used++] = (uint8_t)c;
        }
    }
    cfg_activity = xTaskGetTickCount();
    char ack[40];
    snprintf(ack, sizeof(ack), "cfg:ack,%u\n", cfg_used);
    sd_reply(ack);
}

/* Snapshot the selected animation before leaving the render task. The worker
 * never accesses LVGL or the mutable configuration. */
typedef struct {
    anim_cfg_t anim;
    int index;
    bool deep;
} sd_test_t;



static void diag_line(const char *format, ...)
{
    char line[192];
    va_list args;
    va_start(args, format);
    int len = vsnprintf(line, sizeof(line) - 1, format, args);
    va_end(args);
    if (len > 0 && len < sizeof(line) - 1) {
        line[len++] = '\n';
        protocol_write(line, len);
    }
}

static void diag_volume(void)
{
    BYTE drive = ff_diskio_get_pdrv_card(s_sd_card);
    char path[] = "0:";
    FATFS *fs;
    DWORD clusters;
    if (drive >= FF_VOLUMES) {
        diag_line("sd:skip,volume");
        return;
    }
    path[0] += drive;
    if (f_getfree(path, &clusters, &fs) != FR_OK) {
        diag_line("sd:skip,volume");
        return;
    }
    const char *kind = fs->fs_type == FS_FAT32 ? "FAT32" :
                       fs->fs_type == FS_FAT16 ? "FAT16" :
                       fs->fs_type == FS_FAT12 ? "FAT12" : "other";
    uint64_t unit = (uint64_t)fs->csize * s_sd_card->csd.sector_size;
    diag_line("sd:volume,%s,%u,%u,%u,%u", kind, (unsigned)((fs->n_fatent - 2) * unit >> 20),
              (unsigned)(clusters * unit >> 20), (unsigned)unit,
              (unsigned)(((uint64_t)s_sd_card->csd.capacity * s_sd_card->csd.sector_size) >> 20));
}

static void diag_files(const sd_test_t *test, uint8_t *buf, bool multi)
{
    char path[SYS_PATH_MAX + 32];
    int count = multi ? MIN(test->anim.frames, 3) : 1;
    unsigned total = 0;
    int64_t start = esp_timer_get_time();
    for (int frame = 0; frame < count; frame++) {
        anim_frame_path(&test->anim, frame, path, sizeof(path));
        int fd = open(path, O_RDONLY);
        if (fd < 0) {
            diag_line("sd:skip,file");
            return;
        }
        ssize_t n;
        unsigned bytes = 0;
        do {
            n = read(fd, buf, 4096);
            if (n > 0) bytes += n;
        } while (n > 0 && bytes < 256 * 1024);
        close(fd);
        if (n < 0 || !bytes) {
            diag_line("sd:skip,file");
            return;
        }
        total += bytes;
    }
    diag_line("sd:sample,%s,%d,%u,%u", multi ? "anim" : "file", count, total,
              (unsigned)(esp_timer_get_time() - start));
}

static void diag_worker(void *arg)
{
    sd_test_t *test = arg;
    diag_volume();
    if (test) {
        unsigned sector = s_sd_card->csd.sector_size;
        unsigned limit = test->deep ? 256 * 1024 : 128 * 1024;
        for (unsigned chunk = 4096; chunk <= (test->deep ? 32768 : 4096); chunk *= 2) {
            uint8_t *buf = heap_caps_aligned_alloc(64, chunk, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
            if (!buf) {
                diag_line("sd:skip,dma,%u", chunk / 1024);
                continue;
            }
            bool ok = sector && chunk % sector == 0 && limit / sector <= s_sd_card->csd.capacity;
            int64_t start = esp_timer_get_time();
            for (unsigned pos = 0; ok && pos < limit; pos += chunk) {
                ok = sdmmc_read_sectors(s_sd_card, buf, pos / sector, chunk / sector) == ESP_OK;
            }
            if (ok) {
                diag_line("sd:sample,raw,%u,%u,%u", chunk / 1024, limit,
                          (unsigned)(esp_timer_get_time() - start));
            } else {
                diag_line("sd:skip,raw,%u", chunk / 1024);
            }
            if (chunk == 4096 && test->index >= 0 && ok) {
                diag_line("sd:target,%d,%d", test->index, test->anim.frames);
                diag_files(test, buf, false);
                if (test->deep) diag_files(test, buf, true);
            }
            free(buf);
            if (!ok) break;
        }
        if (test->index < 0) diag_line("sd:skip,target");
        free(test);
    }
    diag_line("sd:done");
    atomic_store(&s_testing, false);
    vTaskDelete(NULL);
}

static void diag_start(const char *command)
{
    diag_line("sd:boot,%u,%u,%u,%u", s_boot_logo_ms, s_boot_play_ms,
              s_boot_load_ms, s_boot_read_ms);
    if (!s_sd_card || !s_sd_mounted) {
        diag_line("sd:error,%s", s_sd_mounted ? "flash" : "card");
        return;
    }
    if (cfg_text || s_anim_job.active || atomic_load(&s_testing) ||
        (s_anim_active && s_cur_anim >= 0 && s_cur_anim < SYS_MAX_ANIMS &&
         s_anim_cache[s_cur_anim].count < s_anim_frame_count)) {
        diag_line("sd:error,busy");
        return;
    }
    char name[sizeof(s_sd_card->cid.name) + 1] = {0};
    memcpy(name, s_sd_card->cid.name, sizeof(s_sd_card->cid.name));
    for (char *p = name; *p; p++) {
        if (!isalnum((unsigned char)*p)) *p = '_';
    }
    diag_line("sd:card,%s,%u,%d,%u,%u", name[0] ? name : "SD",
              (unsigned)s_sd_card->host.get_bus_width(s_sd_card->host.slot),
              s_sd_card->real_freq_khz, (unsigned)heap_caps_get_free_size(MALLOC_CAP_DMA),
              (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_DMA));
    sd_test_t *test = NULL;
    if (strcmp(command, "sd:info")) {
        test = calloc(1, sizeof(*test));
        if (!test) {
            diag_line("sd:error,memory");
            return;
        }
        test->deep = !strcmp(command, "sd:bench,deep");
        test->index = -1;
        for (int i = 0; i < SYS_MAX_ANIMS; i++) {
            if (s_cfg.anims[i].valid && s_cfg.anims[i].frames > 0) {
                test->index = i;
                test->anim = s_cfg.anims[i];
                if (i == s_cur_anim || s_cur_anim < 0) break;
            }
        }
    }
    atomic_store(&s_testing, true);
    if (xTaskCreate(diag_worker, "sd_diag", 5120, test, 2, NULL) != pdPASS) {
        atomic_store(&s_testing, false);
        free(test);
        diag_line("sd:error,memory");
    }
}


static void sys_cmd_apply(const sys_cmd_t *cmd)
{
    if (cmd->type == SYS_CMD_SD_DIAG) {
        diag_start(cmd->ml_raw);
        return;
    }
    if (cmd->type == SYS_CMD_CONFIG) {
        cfg_command(cmd->ml_raw);
        return;
    }
    if (cmd->type == SYS_CMD_PREVIEW) {
        if (!s_lv_disp) {
            puts("tp:err,busy");
        } else {
            ram_preview_command(cmd->ml_raw);
        }
        return;
    }
    if (cmd->type == SYS_CMD_STOP || cmd->type == SYS_CMD_PLAY) {
        if (s_boot_anim_pending) {
            anim_job_abort(false);
            splash_close();
        }
        ram_preview_clear();
    }

    if (!s_cfg.loaded && cmd->type != SYS_CMD_RELOAD &&
        cmd->type != SYS_CMD_LIST && cmd->type != SYS_CMD_RAM) {
        ESP_LOGW(TAG, "config not loaded, trying reload...");
        system_reload();
    }

    switch (cmd->type) {
    case SYS_CMD_RELOAD:
        ESP_LOGI(TAG, "reloading config...");
        system_reload();
        break;

    case SYS_CMD_LIST:
        print_config_list();
        break;

    case SYS_CMD_STOP:
        if (s_cur_anim >= 0 && s_cur_anim < SYS_MAX_ANIMS &&
            s_anim_cache[s_cur_anim].valid) {
            int idx = s_cur_anim;
            if (s_anim_cache[idx].pinned) {
                anim_stop_playing(true);
                s_cur_anim = -1;
                s_anim_frame_count = 0;
                ESP_LOGI(TAG, "animation stopped; anim [%d] pinned, cache kept",
                         idx);
            } else {
                anim_cache_release(idx);
                ESP_LOGI(TAG, "animation stopped; anim [%d] cache released", idx);
            }
        } else {
            anim_stop_playing(true);
            s_cur_anim = -1;
            s_anim_frame_count = 0;
            ESP_LOGI(TAG, "animation stopped (no cached anim)");
        }
        ui_refresh();
        break;

    case SYS_CMD_CLEAR:
        composition_clear_mask(cmd->clear_mask);
        ui_refresh();
        ESP_LOGI(TAG, "clr: mask=0x%02x (layers hidden; caches kept)",
                 cmd->clear_mask);
        break;

    case SYS_CMD_PLAY:
        anim_start(cmd, false);
        break;

    case SYS_CMD_PRELOAD:
        cmd_preload(cmd);
        break;

    case SYS_CMD_UNLOAD:
        cmd_unload(cmd);
        break;

    case SYS_CMD_RAM:
        report_ram(true);
        break;

    case SYS_CMD_SHOW_UI:
        ui_show_index(cmd->index, cmd->lv_set, cmd->lv, cmd->x, cmd->y,
                      cmd->overlay, cmd->overlay_set);
        break;

    case SYS_CMD_EF:
        s_rtc_enabled = cmd->ef_on;
        s_signal_last_sec = -1;
        ESP_LOGI(TAG, "RTC clock %s", s_rtc_enabled ? "enabled" : "disabled");
        if (s_rtc_enabled) {
            ui_signal_refresh(true);
        }
        break;

    case SYS_CMD_RTC_SET: {
        if (network_time_valid()) {
            puts("net:time,sntp");
            break;
        }
        struct tm tmv = {0};
        tmv.tm_year = cmd->rtc[0] - 1900;
        tmv.tm_mon = cmd->rtc[1] - 1;
        tmv.tm_mday = cmd->rtc[2];
        tmv.tm_hour = cmd->rtc[3];
        tmv.tm_min = cmd->rtc[4];
        tmv.tm_sec = cmd->rtc[5];
        tmv.tm_isdst = -1;
        time_t t = mktime(&tmv);
        if (t <= 0) {
            ESP_LOGE(TAG, "cn:rtc: invalid time");
            break;
        }
        struct timeval tv = { .tv_sec = t, .tv_usec = 0 };
        if (settimeofday(&tv, NULL) != 0) {
            ESP_LOGE(TAG, "cn:rtc: settimeofday failed: %s", strerror(errno));
            break;
        }
        s_signal_last_sec = -1;
        ESP_LOGI(TAG, "RTC set: %04d-%02d-%02d %02d:%02d:%02d",
                 cmd->rtc[0], cmd->rtc[1], cmd->rtc[2],
                 cmd->rtc[3], cmd->rtc[4], cmd->rtc[5]);
        if (!s_rtc_enabled) {
            ESP_LOGW(TAG, "RTC not enabled yet (send ef:1,rtc)");
        } else {
            ui_signal_refresh(true);
        }
        break;
    }

    case SYS_CMD_EVENT:
        event_apply(cmd->event_id);
        break;

    case SYS_CMD_SD_DIAG:
    case SYS_CMD_CONFIG:
    case SYS_CMD_PREVIEW:
        break;
    case SYS_CMD_ML:
        ml_apply(cmd->ml_raw);
        break;
    }
}

/* ============================ 渲染任务 ============================ */

// Keep transient pairing credentials out of composition snapshots.
static void onboarding_screen(void)
{
    static char last[144];
    static int64_t next;
    int64_t now=esp_timer_get_time();
    if (!s_lv_disp || now<next) return;
    next=now+100000;
    char message[144];
    network_notice(message,sizeof(message));
    if (!strcmp(last,message)) return;
    if (!message[0]) {
        notice_visible=false;
        memset(last,0,sizeof(last));
        display_pixels(s_lcd_fb);
        return;
    }
    // Private temporary canvas, never put a credential in s_lcd_fb.
    lv_color_t *pixels=heap_caps_malloc(LCD_DRAW_PIXELS*sizeof(*pixels),IMAGE_MEMORY_CAPS);
    if (!pixels) return;
    lv_obj_t *canvas=lv_canvas_create(lv_layer_top());
    lv_obj_add_flag(canvas,LV_OBJ_FLAG_HIDDEN);
    lv_canvas_set_buffer(canvas,pixels,LCD_H_RES,LCD_V_RES,LV_IMG_CF_TRUE_COLOR);
    lv_canvas_fill_bg(canvas,lv_color_hex(0x101820),LV_OPA_COVER);
    lv_draw_label_dsc_t label;
    lv_draw_label_dsc_init(&label);
    label.font=&lv_font_montserrat_16;
    label.align=LV_TEXT_ALIGN_CENTER;
    label.color=lv_color_hex(0x89E8FF);
    label.line_space=6;
    char *pin=!strncmp(message,"PAIR ",5) ? strrchr(message,'\n') : NULL;
    if (pin) *pin=0;
    lv_canvas_draw_text(canvas,4,42,LCD_H_RES-8,&label,message);
    if (pin) {
        *pin='\n';
        label.font=&lv_font_montserrat_32;
        label.color=lv_color_white();
        lv_canvas_draw_text(canvas,4,134,LCD_H_RES-8,&label,pin+1);
    }
    notice_visible=false;
    if (lcd_present((uint16_t*)pixels,NULL)) {
        strlcpy(last,message,sizeof(last));
        notice_visible=true;
    }
    lv_obj_del(canvas);
    memset(pixels,0,LCD_DRAW_PIXELS*sizeof(*pixels));
    free(pixels);
}

static void render_task(void *arg)
{
    (void)arg;
    TickType_t last_retry = xTaskGetTickCount();

    splash_show();
    bool casting=false;
    boot_reader_start();
    system_apply_config();

    while (true) {
        onboarding_screen();
        if (network_cast(display_pixels)) {
            casting=true;
            render_alive=true;
            network_cast_wait(10);
            continue;
        }
        if (!casting && (displayed_level != network_brightness() || displayed_angle != network_rotation() || displayed_mirror != network_mirror())) display_pixels(s_lcd_fb);
        if (casting) {
            casting=false;
            lv_area_set(&dirty_area,0,0,LCD_H_RES-1,LCD_V_RES-1);
            s_ui_dirty=true;
            ui_flush_pending();
        }
        if (s_boot_anim_pending) {
            splash_refresh();
            if (!s_anim_job.active) {
                bool ready = s_anim_cache[s_boot_play.index].valid;
                splash_close();
                if (ready) {
                    anim_start(&s_boot_play, true);
                }
                ui_debug_stats();
            }
        }
        if (s_cmd_queue != NULL) {
            sys_cmd_t cmd;
            while (xQueueReceive(s_cmd_queue, &cmd, 0) == pdTRUE) {
                sys_cmd_apply(&cmd);
            }
        }

        if (cfg_text && xTaskGetTickCount() - cfg_activity > pdMS_TO_TICKS(10000))
            cfg_finish(NULL);
        network_files(file_request);
        ram_preview_tick();
        if (ram_preview_busy()) {
            ui_refresh();
            vTaskDelay(1);
            continue;
        }

        /* 时钟信号跨秒刷新，设备指标信号每秒采样。 */
        render_alive = true;
        ui_signal_tick();

        if (!s_cfg.loaded) {
            TickType_t now = xTaskGetTickCount();
            if ((now - last_retry) >= pdMS_TO_TICKS(3000)) {
                last_retry = now;
                system_reload();
            }
            ui_refresh();
            network_cast_wait(20);
            continue;
        }

        if (s_boot_anim_pending) {
            anim_load_pump(ANIM_JOB_PUMP_IDLE_MS);
            vTaskDelay(1);
            continue;
        }
        if (s_anim_active) {
            anim_tick();
            ml_tick();          /* ml 位移/自动销毁在动画播放时也继续 */
            /* 后台预加载分片：每轮只占用几毫秒，动画继续按 t 播放 */
            anim_load_pump(ANIM_JOB_PUMP_MS);
            vTaskDelay(pdMS_TO_TICKS(1));
        } else {
            ml_tick();
            anim_load_pump(ANIM_JOB_PUMP_IDLE_MS);
            ui_refresh();
            network_cast_wait(20);
        }
    }
}

/* =========================== 串口 / 命令 =========================== */

static bool uart_input_init(void)
{
    vTaskDelay(pdMS_TO_TICKS(30));

    uart_config_t uart_cfg = {
        .baud_rate = UART_BAUD_RATE,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    esp_err_t err = uart_param_config(UART_INPUT_PORT, &uart_cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "uart param config failed: %s", esp_err_to_name(err));
        return false;
    }
    err = uart_driver_install(UART_INPUT_PORT, UART_RX_BUF_SIZE, 0, 0, NULL, 0);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "uart driver install failed: %s", esp_err_to_name(err));
        return false;
    }
    uart_vfs_dev_use_driver(UART_INPUT_PORT);
    s_uart_ready = true;
    ESP_LOGI(TAG, "UART%d ready @%d (sa | pl | ul | cn:ram | sr)",
             UART_INPUT_PORT, UART_BAUD_RATE);
    return true;
}

static void queue_cmd(const sys_cmd_t *cmd)
{
    if (s_cmd_queue == NULL) {
        return;
    }
    if (xQueueSend(s_cmd_queue, cmd, 0) != pdTRUE) {
        ESP_LOGW(TAG, "command queue full, drop");
    }
}

/* ============================== 触摸输入 ============================== */
/*
 * 左/中/右默认引脚在 board_pins.h 中定义，可由 [touch] gpios 覆盖。
 * 用 legacy touch_pad 轮询 raw vs benchmark，滞回 + 去抖后向渲染任务投递
 * SYS_CMD_EVENT（U/D）；B/O 由 sa 的 back 在 event_on_back() 里推进。
 */
static int s_active_pins[EVT_BTN_COUNT] = TOUCH_DEFAULT_PINS;

typedef struct {
    uint32_t raw;
    uint32_t filtered;
    uint32_t baseline;
    bool pressed;
} touch_sample_t;

static touch_sample_t s_touch_snapshot[EVT_BTN_COUNT];

#define TOUCH_DIRECTION 1

/* One reply for all three electrodes. Serialize outside the critical section. */
static void touch_report(bool include_thresholds)
{
    touch_sample_t snapshot[EVT_BTN_COUNT];
    int gpios[EVT_BTN_COUNT];
    char reply[192];
    touch_threshold_t thresholds[EVT_BTN_COUNT];

    portENTER_CRITICAL(&s_touch_lock);
    memcpy(gpios, s_active_pins, sizeof(gpios));
    memcpy(snapshot, s_touch_snapshot, sizeof(snapshot));
    memcpy(thresholds, s_touch_thresholds, sizeof(thresholds));
    portEXIT_CRITICAL(&s_touch_lock);

    int used = snprintf(reply, sizeof(reply), "bk:touch,%d,%d,%d",
                        TOUCH_ACTIVE_PCT, TOUCH_RELEASE_PCT, TOUCH_DIRECTION);
    for (int i = 0; i < EVT_BTN_COUNT; i++) {
        const touch_sample_t *sample = &snapshot[i];
        int n = snprintf(reply + used, sizeof(reply) - used, ",%d,%lu,%lu,%lu,%d",
                         gpios[i], (unsigned long)sample->raw,
                         (unsigned long)sample->filtered,
                         (unsigned long)sample->baseline, sample->pressed ? 1 : 0);
        if (n < 0 || n >= (int)sizeof(reply) - used - 1) {
            return;
        }
        used += n;
    }
    if (include_thresholds) {
        for (int i = 0; i < EVT_BTN_COUNT; i++) {
            int n = snprintf(reply + used, sizeof(reply) - used, ",%u,%u",
                             thresholds[i].press, thresholds[i].release);
            if (n < 0 || n >= (int)sizeof(reply) - used - 1) {
                return;
            }
            used += n;
        }
    }
    reply[used++] = '\n';
    protocol_write(reply, used);
}

static esp_err_t touch_read(touch_pad_t pad, uint32_t *value)
{
    return touch_pad_read_raw_data(pad, value);
}

/* 5 点中值滤波：抑制单次采样尖峰，避免误判 UP */
static uint32_t touch_median5(const uint32_t *src)
{
    uint32_t v[TOUCH_MEDIAN];
    for (int i = 0; i < TOUCH_MEDIAN; i++) {
        v[i] = src[i];
    }
    for (int i = 1; i < TOUCH_MEDIAN; i++) {
        uint32_t key = v[i];
        int j = i - 1;
        while (j >= 0 && v[j] > key) {
            v[j + 1] = v[j];
            j--;
        }
        v[j + 1] = key;
    }
    return v[TOUCH_MEDIAN / 2];
}

static void touch_poll(const int *gpios)
{
    static const char *const names[EVT_BTN_COUNT] = {"L", "M", "R"};
    uint32_t bench[EVT_BTN_COUNT] = {0};
    uint32_t hist[EVT_BTN_COUNT][TOUCH_MEDIAN];
    int db[EVT_BTN_COUNT] = {0};
    bool pressed[EVT_BTN_COUNT] = {false};
    int64_t chord_start=0;
    int chord=0;
    bool fired=false;
    touch_sample_t samples[EVT_BTN_COUNT] = {0};

    vTaskDelay(pdMS_TO_TICKS(800));
    /* 基线用 5 次原始采样的中值，之后固定不再漂移；避免运行中
     * benchmark 变化导致“按住却判为松开”。 */
    for (int i = 0; i < EVT_BTN_COUNT; i++) {
        uint32_t s[TOUCH_MEDIAN];
        for (int j = 0; j < TOUCH_MEDIAN; j++) {
            s[j] = 0;
            touch_read((touch_pad_t)gpios[i], &s[j]);
            vTaskDelay(pdMS_TO_TICKS(TOUCH_POLL_MS));
        }
        bench[i] = touch_median5(s);
        samples[i] = (touch_sample_t) { s[TOUCH_MEDIAN - 1], bench[i], bench[i], false };
        for (int j = 0; j < TOUCH_MEDIAN; j++) {
            hist[i][j] = bench[i];
        }
        ESP_LOGI(TAG, "touch %s: GPIO%d baseline=%u", names[i],
                 gpios[i], (unsigned)bench[i]);
    }

    while (true) {
        touch_threshold_t thresholds[EVT_BTN_COUNT];
        portENTER_CRITICAL(&s_touch_lock);
        bool changed = memcmp(gpios, s_requested_pins, sizeof(s_requested_pins)) != 0;
        memcpy(thresholds, s_touch_thresholds, sizeof(thresholds));
        portEXIT_CRITICAL(&s_touch_lock);
        if (changed) return;
        for (int i = 0; i < EVT_BTN_COUNT; i++) {
            uint32_t raw = 0;
            uint32_t med;
            uint32_t b = bench[i];
            int64_t pct;

            if (touch_read((touch_pad_t)gpios[i], &raw) != ESP_OK) {
                continue;
            }
            for (int j = 1; j < TOUCH_MEDIAN; j++) {
                hist[i][j - 1] = hist[i][j];
            }
            hist[i][TOUCH_MEDIAN - 1] = raw;
            med = touch_median5(hist[i]);
            samples[i].raw = raw;
            samples[i].filtered = med;
            if (b == 0) {
                continue;
            }
            pct = ((int64_t)med - b) * TOUCH_DIRECTION * 100;
            if (pct >= (int64_t)b * thresholds[i].press) {
                if (db[i] < TOUCH_DEBOUNCE) db[i]++;
            } else if (pct < (int64_t)b * thresholds[i].release) {
                if (db[i] > -TOUCH_DEBOUNCE) db[i]--;
            }
            if (!pressed[i] && db[i] >= TOUCH_DEBOUNCE) {
                pressed[i] = true;
                db[i] = TOUCH_DEBOUNCE;
                ESP_LOGI(TAG,
                         "touch %s DOWN (med=%u raw=%u base=%u d=%d%%)",
                         names[i], (unsigned)med, (unsigned)raw,
                         (unsigned)b, (int)(pct / (int64_t)b));
                sys_cmd_t cmd = { .type = SYS_CMD_EVENT,
                                  .event_id = EVT_TOUCH_LD + i * 4 };
                queue_cmd(&cmd);
            } else if (pressed[i] && db[i] <= -TOUCH_DEBOUNCE) {
                pressed[i] = false;
                db[i] = -TOUCH_DEBOUNCE;
                ESP_LOGI(TAG, "touch %s UP (med=%u raw=%u base=%u d=%d%%)",
                         names[i], (unsigned)med, (unsigned)raw,
                         (unsigned)b, (int)(pct / (int64_t)b));
                sys_cmd_t cmd = { .type = SYS_CMD_EVENT,
                                  .event_id = EVT_TOUCH_LU + i * 4 };
                queue_cmd(&cmd);
            }
            samples[i].pressed = pressed[i];
        }
        portENTER_CRITICAL(&s_touch_lock);
        memcpy(s_touch_snapshot, samples, sizeof(samples));
        portEXIT_CRITICAL(&s_touch_lock);
        int mode=pressed[0] && pressed[2] ? (pressed[1]?2:1) : 0;
        if (!mode) fired=false;
        if (mode!=chord) {
            chord=mode;
            chord_start=esp_timer_get_time();
        }
        if (mode && !fired && esp_timer_get_time()-chord_start >= (mode==2?8000000:3000000)) {
            fired=true;
            network_gesture(mode==2);
        }
        vTaskDelay(pdMS_TO_TICKS(TOUCH_POLL_MS));
    }
}

// This task exclusively owns the peripheral. A threshold-only edit keeps the baseline.
static void touch_task(void *arg)
{
    (void)arg;
    int gpios[EVT_BTN_COUNT];
    for (;;) {
        portENTER_CRITICAL(&s_touch_lock);
        memcpy(gpios, s_requested_pins, sizeof(gpios));
        memset(s_touch_snapshot, 0, sizeof(s_touch_snapshot));
        portEXIT_CRITICAL(&s_touch_lock);

        esp_err_t err = touch_pad_clear_channel_mask(TOUCH_PAD_BIT_MASK_ALL);
        for (int i = 0; i < EVT_BTN_COUNT && err == ESP_OK; ++i)
            err = touch_pad_config((touch_pad_t)gpios[i]);
        if (err == ESP_OK) err = touch_pad_fsm_start();
        if (err == ESP_OK) {
            portENTER_CRITICAL(&s_touch_lock);
            memcpy(s_active_pins, gpios, sizeof(gpios));
            portEXIT_CRITICAL(&s_touch_lock);
            touch_poll(gpios);
            touch_pad_fsm_stop();
        } else {
            ESP_LOGW(TAG, "touch setup failed: %s", esp_err_to_name(err));
            vTaskDelay(pdMS_TO_TICKS(2000));
        }
    }
}

static int touch_input_init(void)
{
    if (touch_pad_init() != ESP_OK ||
        touch_pad_set_fsm_mode(TOUCH_FSM_MODE_TIMER) != ESP_OK) return -1;
    return xTaskCreate(touch_task, "sys_touch", 4096, NULL, 2, NULL) == pdPASS ? 0 : -1;
}

static void print_help(void)
{
    network_printf("\n----- sys commands -----\n");
    network_printf("sa:<idx>[,x,y,m,times,stop,clean[,back[,ov]]]\n");
    network_printf("   m=x|y|xy mirror, times=0 infinite,\n");
    network_printf("   stop=N pause at frame N / clean=N clear at frame N after times,\n");
    network_printf("   back=b -> reply \"sa:<idx> over\" after times\n");
    network_printf("   ov=1 keep current layers on top (anim freezes previous frame), 0 replace; omit=legacy\n");
    network_printf("pl:anim,<n> | pl:img,<n> | pl:ui,<n>       preload resource\n");
    network_printf("pl:img,<n>,<x>,<y>,<w>,<h>,<m>,<ov>       show image (empty x/y=config, w/h=0 original)\n");
    network_printf("ul:anim,<n> | ul:img,<n> | ul:ui,<n> | ul:all   unload (incl. ml)\n");
    network_printf("clr:ui | clr:anim | clr:img | clr:all    hide layers only (keep caches and ml)\n");
    network_printf("cn:lcd[,safe|fast] -> display stats | cn:ram -> bk:ram,<pct> | cn:esp -> bk:esp | cn:touch -> touch readings\n");
    puts("sd:info | sd:bench | sd:bench,deep");
    network_printf("cfg:read,<offset> | cfg:begin,<size>,<crc32> | cfg:data,<offset>,<hex> | cfg:end (TF text)\n");
    network_printf("su:<idx>[,<lv>[,<ov>[,<x>,<y>]]] show UI; ov=1 keep+front, 0 replace; omit=legacy\n");
    network_printf("ef:1,rtc / ef:0,rtc RTC refresh\n");
    network_printf("cn:rtc,<y>,<m>,<d>,<h>,<mi>[,<s>] set RTC time\n");
    network_printf("ml:c,<num>,<kind>,(k=v,...),(mov),<lv>,<ak>  create/modify widget\n");
    network_printf("ml:k,<num> | ml:k,all                       destroy widget(s)\n");
    network_printf("sa:stop | sa:list | sr | cn:esp\n");
    network_printf("------------------------\n\n");
}

static void handle_sa_fields(char *arg, bool startup)
{
    char *f[9];
    int nf = 0;
    f[nf++] = arg;
    for (char *p = arg; *p != '\0' && nf < (int)(sizeof(f) / sizeof(f[0])); p++) {
        if (*p == ',') {
            *p = '\0';
            f[nf++] = p + 1;
        }
    }
    for (int i = 0; i < nf; i++) {
        f[i] = trim_ws(f[i]);
    }

    long idx;
    if (!parse_long(f[0], &idx) || idx < 0 || idx >= SYS_MAX_ANIMS) {
        ESP_LOGW(TAG, "bad anim index '%s' (0..%d)", f[0], SYS_MAX_ANIMS - 1);
        print_help();
        return;
    }

    sys_cmd_t cmd = {
        .type = SYS_CMD_PLAY,
        .index = (int)idx,
        .x = INT_MIN,
        .y = INT_MIN,
        .times = 0,
        .stop_frame = -1,
        .clean_frame = -1,
    };

    if (nf > 1 && f[1][0] != '\0') {
        long v;
        if (parse_long(f[1], &v)) {
            cmd.x = (int)v;
        }
    }
    if (nf > 2 && f[2][0] != '\0') {
        long v;
        if (parse_long(f[2], &v)) {
            cmd.y = (int)v;
        }
    }
    if (nf > 3) {
        for (const char *p = f[3]; *p != '\0'; p++) {
            if (tolower((unsigned char)*p) == 'x') {
                cmd.mirror_x = true;
            } else if (tolower((unsigned char)*p) == 'y') {
                cmd.mirror_y = true;
            }
        }
    }
    if (nf > 4 && f[4][0] != '\0') {
        long v;
        if (!parse_long(f[4], &v) || v < 0 || v > 100000) {
            ESP_LOGW(TAG, "bad times '%s'", f[4]);
            return;
        }
        cmd.times = (int)v;
    }
    /* 规范（xlsx 2026-12）：sa:<idx>,x,y,m,times,stop,clean[,back]
     *   stop=N  播完 times 次后的下一轮在第 N 帧暂停（保留画面）
     *   clean=N 播完 times 次后的下一轮在第 N 帧清除（隐藏画面），优先于 stop
     * 兼容旧写法 sa:...,times,stop,back（第 7 个字段不是数字时按 back 处理）。*/
    if (nf > 5 && f[5][0] != '\0') {
        long v;
        if (!parse_long_dec(f[5], &v) || v < 0) {
            ESP_LOGW(TAG, "bad stop '%s' (frame index)", f[5]);
            return;
        }
        cmd.stop_frame = (int)v;
    }
    if (nf > 6 && f[6][0] != '\0') {
        long v;
        if (parse_long_dec(f[6], &v)) {
            if (v < 0) {
                ESP_LOGW(TAG, "bad clean '%s' (frame index)", f[6]);
                return;
            }
            cmd.clean_frame = (int)v;
        } else if (nf == 7) {
            /* 旧格式：第 7 个字段是 back */
            if (!(ascii_ieq(f[6], "0") || ascii_ieq(f[6], "n") ||
                  ascii_ieq(f[6], "no") || ascii_ieq(f[6], "false"))) {
                cmd.report_back = true;
            }
        } else {
            ESP_LOGW(TAG, "bad clean '%s' (frame index)", f[6]);
            return;
        }
    }
    if (nf > 7 && f[7][0] != '\0') {
        if (!(ascii_ieq(f[7], "0") || ascii_ieq(f[7], "n") ||
              ascii_ieq(f[7], "no") || ascii_ieq(f[7], "false"))) {
            cmd.report_back = true;
        }
    }
    if (nf > 8) {
        if (!parse_switch(f[8], &cmd.overlay)) {
            ESP_LOGW(TAG, "bad sa overlay '%s' (0|1|ov)", f[8]);
            return;
        }
        cmd.overlay_set = true;
    }
    if (cmd.clean_frame >= 0 && cmd.stop_frame >= 0) {
        ESP_LOGW(TAG, "sa: stop and clean both given; only clean takes effect");
        cmd.stop_frame = -1;
    }

    if (startup) {
        if (s_splash && anim_job_begin(cmd.index)) {
            s_boot_play = cmd;
            s_boot_anim_pending = true;
            s_anim_job.startup = !cmd.mirror_x && !cmd.mirror_y;
        } else {
            splash_close();
            anim_start(&cmd, true);
        }
    } else {
        queue_cmd(&cmd);
    }
    ESP_LOGI(TAG, "cmd: sa:%ld x=%d y=%d m=%s%s times=%d stop=%d clean=%d back=%d overlay=%s",
             idx, cmd.x, cmd.y,
             cmd.mirror_x ? "x" : "", cmd.mirror_y ? "y" : "",
             cmd.times, cmd.stop_frame, cmd.clean_frame, cmd.report_back,
             !cmd.overlay_set ? "legacy" : cmd.overlay ? "1" : "0");
}

/* pl:<class>,<num> / ul:<class>,<num> / ul:all */
static void handle_res_cmd(const char *arg, sys_cmd_type_t type)
{
    char tmp[96];
    snprintf(tmp, sizeof(tmp), "%s", arg);
    char *s = trim_ws(tmp);

    /* ul:n,<class>,<num>：反选卸载（保留指定资源，卸载其它非常驻资源） */
    bool inverse = false;
    if (type == SYS_CMD_UNLOAD && ascii_ieq_n(s, "n,", 2)) {
        inverse = true;
        s = trim_ws(s + 2);
    }

    char *comma = strchr(s, ',');
    char *cls_s = s;
    char *num_s = NULL;
    if (comma != NULL) {
        *comma = '\0';
        num_s = trim_ws(comma + 1);
    }
    cls_s = trim_ws(cls_s);

    sys_cmd_t cmd = {
        .type = type,
        .x = INT_MIN,
        .y = INT_MIN,
        .res_cls = RES_CLASS_ALL,
        .res_num = -1,
        .res_inverse = inverse,
    };

    if (ascii_ieq(cls_s, "all")) {
        if (inverse) {
            ESP_LOGW(TAG, "ul:n,all is not supported");
            return;
        }
        if (type != SYS_CMD_UNLOAD) {
            ESP_LOGW(TAG, "pl:all is not supported");
            return;
        }
        cmd.res_cls = RES_CLASS_ALL;
    } else if (ascii_ieq(cls_s, "anim") || ascii_ieq(cls_s, "animation")) {
        cmd.res_cls = RES_CLASS_ANIM;
    } else if (ascii_ieq(cls_s, "img") || ascii_ieq(cls_s, "image")) {
        cmd.res_cls = RES_CLASS_IMG;
    } else if (ascii_ieq(cls_s, "ui")) {
        cmd.res_cls = RES_CLASS_UI;
    } else {
        ESP_LOGW(TAG, "bad resource class '%s' (anim|img|ui|all)", cls_s);
        print_help();
        return;
    }

    if (cmd.res_cls != RES_CLASS_ALL) {
        char *rf[8];
        int rnf = num_s != NULL ? split_csv(num_s, rf, 8) : 0;
        long num;
        if (rnf == 0 || !parse_long(rf[0], &num) || num < 0) {
            ESP_LOGW(TAG, "missing/invalid num for '%s'", cls_s);
            print_help();
            return;
        }
        int max = cmd.res_cls == RES_CLASS_ANIM ? SYS_MAX_ANIMS :
                  (cmd.res_cls == RES_CLASS_IMG ? SYS_MAX_IMAGES : SYS_MAX_UIS);
        if (num >= max) {
            ESP_LOGW(TAG, "num %ld out of range 0..%d", num, max - 1);
            return;
        }
        cmd.res_num = (int)num;
        if (type == SYS_CMD_PRELOAD && cmd.res_cls == RES_CLASS_IMG && rnf > 1) {
            if (rnf != 7) {
                ESP_LOGW(TAG, "pl:img runtime wants idx,x,y,w,h,mirror,ov");
                print_help();
                return;
            }
            long v;
            cmd.show = true;
            if (rf[1][0] != '\0') {
                if (!parse_long(rf[1], &v) || v < -240 || v >= 240) {
                    ESP_LOGW(TAG, "bad image x '%s' (-240..239)", rf[1]);
                    return;
                }
                cmd.x = (int)v;
            }
            if (rf[2][0] != '\0') {
                if (!parse_long(rf[2], &v) || v < -240 || v >= 240) {
                    ESP_LOGW(TAG, "bad image y '%s' (-240..239)", rf[2]);
                    return;
                }
                cmd.y = (int)v;
            }
            bool ok_w = rf[3][0] == '\0', ok_h = rf[4][0] == '\0';
            if (!ok_w && parse_long(rf[3], &v) && v >= 0 && v <= 240) {
                cmd.w = (int)v;
                ok_w = true;
            }
            if (!ok_h && parse_long(rf[4], &v) && v >= 0 && v <= 240) {
                cmd.h = (int)v;
                ok_h = true;
            }
            if (!ok_w || !ok_h) {
                ESP_LOGW(TAG, "bad image w/h '%s,%s' (0=default, max 240)", rf[3], rf[4]);
                return;
            }
            for (const char *p = rf[5]; *p != '\0'; p++) {
                if (tolower((unsigned char)*p) == 'x') cmd.mirror_x = true;
                else if (tolower((unsigned char)*p) == 'y') cmd.mirror_y = true;
                else if (!ascii_ieq(rf[5], "none")) {
                    ESP_LOGW(TAG, "bad image mirror '%s' (x|y|xy)", rf[5]);
                    return;
                }
            }
            if (!parse_switch(rf[6], &cmd.overlay)) {
                ESP_LOGW(TAG, "bad image overlay '%s' (0|1)", rf[6]);
                return;
            }
            cmd.overlay_set = true;
        } else if (type == SYS_CMD_PRELOAD && rnf != 1) {
            ESP_LOGW(TAG, "pl:%s,%ld has unexpected extra fields", cls_s, num);
            return;
        }
    }

    queue_cmd(&cmd);
    if (cmd.res_cls == RES_CLASS_ALL) {
        ESP_LOGI(TAG, "cmd: ul all");
    } else {
        ESP_LOGI(TAG, "cmd: %s %s,%d%s", type == SYS_CMD_PRELOAD ? "pl" : "ul",
                 cls_s, cmd.res_num, cmd.show ? " (runtime show)" : "");
    }
}

static void handle_line(char *line)
{
    char *s = trim_ws(line);
    if (*s == '\0') {
        return;
    }

    if (!strcmp(s, "sd:info") || !strcmp(s, "sd:bench") || !strcmp(s, "sd:bench,deep")) {
        sys_cmd_t cmd = { .type = SYS_CMD_SD_DIAG };
        strcpy(cmd.ml_raw, s);
        queue_cmd(&cmd);
        return;
    }
    if (!strncmp(s, "cfg:", 4)) {
        sys_cmd_t cmd = { .type = SYS_CMD_CONFIG };
        if (strlen(s) >= sizeof(cmd.ml_raw)) {
            sd_reply("cfg:err,length\n");
            return;
        }
        strcpy(cmd.ml_raw, s);
        queue_cmd(&cmd);
        return;
    }

    if (ascii_ieq(s, "help") || ascii_ieq(s, "?")) {
        print_help();
        sys_cmd_t cmd = { .type = SYS_CMD_LIST };
        queue_cmd(&cmd);
        return;
    }

    if (ascii_ieq(s, "sr") || ascii_ieq(s, "reload")) {
        sys_cmd_t cmd = { .type = SYS_CMD_RELOAD };
        queue_cmd(&cmd);
        ESP_LOGI(TAG, "cmd: reload config");
        return;
    }

    if (ascii_ieq_n(s, "cn:", 3)) {
        const char *arg = trim_ws(s + 3);
        if (ascii_ieq(arg, "esp")) {
            if (s_uart_ready) {
                protocol_write("bk:esp\n", 7);
                ESP_LOGD(TAG, "serial: bk:esp");
            }
            return;
        }
        if (ascii_ieq(arg, "lcd") || ascii_ieq(arg, "lcd,safe") || ascii_ieq(arg, "lcd,fast")) {
            if (arg[3]) lcd_streaming = ascii_ieq(arg, "lcd,fast");
            network_printf("lcd:ms=%lu,frames=%u,pixels=%u,flush_us=%u,errors=%u,dma=%d,mode=%s,windows=%u,skipped=%u\n",
                (unsigned long)esp_log_timestamp(), (unsigned)lcd_frames, (unsigned)lcd_pixels,
                (unsigned)lcd_last_us, (unsigned)lcd_errors, s_lcd_alt ? 2 : 1,
                lcd_streaming ? "fast" : "safe", (unsigned)lcd_windows, network_cast_skipped());
            return;
        }
        if (ascii_ieq(arg, "ram")) {
            sys_cmd_t cmd = { .type = SYS_CMD_RAM };
            queue_cmd(&cmd);
            ESP_LOGI(TAG, "cmd: cn:ram");
            return;
        }
        if (ascii_ieq(arg, "touch") || ascii_ieq(arg, "touch,channels")) {
            touch_report(ascii_ieq(arg, "touch,channels"));
            return;
        }
        if (ascii_ieq(arg, "sdr") || ascii_ieq(arg, "sdd")) {
            puts("err:copy resources to TF card");
            return;
        }
        /* cn:rtc,YYYY,M,D,H,MI[,S]：设置系统时间（内部 RTC） */
        if (ascii_ieq_n(arg, "rtc", 3) &&
            (arg[3] == '\0' || arg[3] == ',')) {
            char tmp[96];
            snprintf(tmp, sizeof(tmp), "%s", arg + 3);
            long v[6] = {0, 0, 0, 0, 0, 0};
            int nv = 0;
            char *save = NULL;
            bool bad = false;
            for (char *tok = strtok_r(tmp, ",", &save);
                 tok != NULL && nv < 6;
                 tok = strtok_r(NULL, ",", &save)) {
                tok = trim_ws(tok);
                if (*tok == '\0') {
                    continue;
                }
                long x;
                if (!parse_long_dec(tok, &x)) {
                    bad = true;
                    break;
                }
                v[nv++] = x;
            }
            if (bad || nv < 5 ||
                v[0] < 2000 || v[0] > 2099 || v[1] < 1 || v[1] > 12 ||
                v[2] < 1 || v[2] > 31 || v[3] < 0 || v[3] > 23 ||
                v[4] < 0 || v[4] > 59 || v[5] < 0 || v[5] > 59) {
                ESP_LOGW(TAG, "bad cn:rtc (want y,m,d,h,mi[,s])");
                return;
            }
            sys_cmd_t cmd = { .type = SYS_CMD_RTC_SET };
            for (int i = 0; i < 6; i++) {
                cmd.rtc[i] = (int)v[i];
            }
            queue_cmd(&cmd);
            ESP_LOGI(TAG, "cmd: cn:rtc,%ld,%ld,%ld,%ld,%ld,%ld",
                     v[0], v[1], v[2], v[3], v[4], v[5]);
            return;
        }
        ESP_LOGW(TAG, "unknown cn command: '%s'", arg);
        print_help();
        return;
    }

    if (ascii_ieq(s, "cn esp")) {
        return;  /* input_task 的尾串匹配已即时应答 bk esp */
    }

    /* ev:<0..12>：调试/PC 触发用户事件（0..11 = L/M/R 的 U/D/B/O，12 = upSD） */
    if (ascii_ieq_n(s, "ev:", 3)) {
        long id;
        if (!parse_long(trim_ws(s + 3), &id) ||
            id < 0 || id >= EVT_COUNT) {
            ESP_LOGW(TAG, "bad ev id (0..%d)", EVT_COUNT - 1);
            print_help();
            return;
        }
        sys_cmd_t cmd = { .type = SYS_CMD_EVENT, .event_id = (int)id };
        queue_cmd(&cmd);
        ESP_LOGI(TAG, "cmd: ev:%ld", id);
        return;
    }

    /* su:<idx>[,<lv>[,<ov>[,<x>,<y>]]]：显示 UI；ov 显式叠加/替换并支持定位。 */
    if (ascii_ieq_n(s, "su:", 3)) {
        char tmp[96];
        snprintf(tmp, sizeof(tmp), "%s", s + 3);
        char *f[5];
        int nf = split_csv(tmp, f, 5);
        if (nf > 5) {
            ESP_LOGW(TAG, "su: too many fields (idx,lv,ov,x,y)");
            return;
        }
        long idx;
        if (!parse_long(f[0], &idx) || idx < 0 || idx >= SYS_MAX_UIS) {
            ESP_LOGW(TAG, "bad su index (0..%d)", SYS_MAX_UIS - 1);
            print_help();
            return;
        }
        bool lv_set = false;
        int lv = 0;
        bool overlay_set = false;
        bool overlay = false;
        int x = 0, y = 0;
        if (nf >= 2) {
            long v;
            if (!parse_long(f[1], &v) || (v != 0 && v != 1)) {
                ESP_LOGW(TAG, "bad su lv '%s' (0=below / 1=above animation)", f[1]);
                return;
            }
            lv = (int)v;
            lv_set = true;
        }
        if (nf >= 3) {
            if (!parse_switch(f[2], &overlay)) {
                ESP_LOGW(TAG, "bad su overlay '%s' (0|1|ov)", f[2]);
                return;
            }
            overlay_set = true;
        }
        if (nf >= 4 && f[3][0] != '\0') {
            long v;
            if (!parse_long(f[3], &v) || v < -240 || v >= 240) {
                ESP_LOGW(TAG, "bad su x '%s' (-240..239)", f[3]);
                return;
            }
            x = (int)v;
        }
        if (nf >= 5 && f[4][0] != '\0') {
            long v;
            if (!parse_long(f[4], &v) || v < -240 || v >= 240) {
                ESP_LOGW(TAG, "bad su y '%s' (-240..239)", f[4]);
                return;
            }
            y = (int)v;
        }
        sys_cmd_t cmd = { .type = SYS_CMD_SHOW_UI, .index = (int)idx,
                          .lv_set = lv_set, .lv = lv, .overlay_set = overlay_set,
                          .overlay = overlay, .x = x, .y = y };
        queue_cmd(&cmd);
        ESP_LOGI(TAG, "cmd: su:%ld,%d overlay=%s pos=(%d,%d)", idx, lv,
                 overlay_set ? (overlay ? "1" : "0") : "legacy", x, y);
        return;
    }

    /* clr:ui|anim|img|all：只隐藏当前显示层，不能用作资源卸载。 */
    if (ascii_ieq_n(s, "clr:", 4)) {
        char *arg = trim_ws(s + 4);
        uint8_t mask = 0;
        if (ascii_ieq(arg, "ui")) {
            mask = CLEAR_MASK_UI;
        } else if (ascii_ieq(arg, "anim")) {
            mask = CLEAR_MASK_ANIM;
        } else if (ascii_ieq(arg, "img")) {
            mask = CLEAR_MASK_IMG;
        } else if (ascii_ieq(arg, "all")) {
            mask = CLEAR_MASK_ANIM | CLEAR_MASK_IMG | CLEAR_MASK_UI;
        } else {
            ESP_LOGW(TAG, "clr: want clr:ui|anim|img|all");
            print_help();
            return;
        }
        sys_cmd_t cmd = { .type = SYS_CMD_CLEAR, .clear_mask = mask };
        queue_cmd(&cmd);
        ESP_LOGI(TAG, "cmd: clr:%s", arg);
        return;
    }

    /* ef:<0|1>,<feature>：当前支持 rtc */
    if (ascii_ieq_n(s, "ef:", 3)) {
        char tmp[64];
        snprintf(tmp, sizeof(tmp), "%s", s + 3);
        char *comma = strchr(tmp, ',');
        if (comma == NULL) {
            ESP_LOGW(TAG, "ef: want ef:<0|1>,rtc");
            print_help();
            return;
        }
        *comma = '\0';
        char *on_s = trim_ws(tmp);
        char *feat = trim_ws(comma + 1);
        long on;
        if (!parse_long(on_s, &on)) {
            ESP_LOGW(TAG, "ef: bad value '%s'", on_s);
            return;
        }
        if (ascii_ieq(feat, "rtc")) {
            sys_cmd_t cmd = { .type = SYS_CMD_EF, .ef_on = on != 0 };
            queue_cmd(&cmd);
            ESP_LOGI(TAG, "cmd: ef:%ld,rtc", on);
        } else {
            ESP_LOGW(TAG, "ef: feature '%s' not supported (rtc only)", feat);
        }
        return;
    }

    /* ml:c/k,...：动态 LVGL 组件（解析/建控件在 sys_render 里做） */
    if (ascii_ieq_n(s, "ml:", 3)) {
        char *arg = trim_ws(s + 3);
        if (*arg == '\0') {
            ESP_LOGW(TAG, "ml: missing arguments");
            print_help();
            return;
        }
        if (strlen(arg) >= SYS_ML_CMD_MAX) {
            ESP_LOGW(TAG, "ml: command too long (%u >= %d)",
                     (unsigned)strlen(arg), SYS_ML_CMD_MAX);
            return;
        }
        sys_cmd_t cmd = { .type = SYS_CMD_ML };
        snprintf(cmd.ml_raw, sizeof(cmd.ml_raw), "%s", arg);
        queue_cmd(&cmd);
        ESP_LOGD(TAG, "cmd: ml:%.*s", 64, arg);
        return;
    }

    if (ascii_ieq_n(s, "pl:", 3)) {
        handle_res_cmd(s + 3, SYS_CMD_PRELOAD);
        return;
    }
    if (ascii_ieq_n(s, "ul:", 3)) {
        handle_res_cmd(s + 3, SYS_CMD_UNLOAD);
        return;
    }

    if (!ascii_ieq_n(s, "sa:", 3)) {
        ESP_LOGW(TAG, "unknown command: '%s'", s);
        print_help();
        return;
    }

    char *arg = trim_ws(s + 3);
    if (ascii_ieq(arg, "stop")) {
        sys_cmd_t cmd = { .type = SYS_CMD_STOP };
        queue_cmd(&cmd);
        ESP_LOGI(TAG, "cmd: sa:stop");
        return;
    }
    if (ascii_ieq(arg, "list")) {
        sys_cmd_t cmd = { .type = SYS_CMD_LIST };
        queue_cmd(&cmd);
        ESP_LOGI(TAG, "cmd: sa:list");
        return;
    }
    if (*arg == '\0') {
        ESP_LOGW(TAG, "sa: missing index");
        print_help();
        return;
    }
    handle_sa_fields(arg, false);
}

/* ======================== 用户事件 [event]（U/D/B/O） ======================== */

/* 事件动作里是否有带 back 的 sa；返回其动画索引 */
/* 动作是否以 "<head>:" 或 "<head>," 开头（兼容 config 里的逗号写法） */
static bool event_cmd_is(const char *cmd, const char *head)
{
    size_t n = strlen(head);
    if (!ascii_ieq_n(cmd, head, n)) {
        return false;
    }
    return cmd[n] == ':' || cmd[n] == ',';
}

static bool event_find_back(int ev_id, int *anim_out)
{
    if (ev_id < 0 || ev_id >= EVT_COUNT) {
        return false;
    }
    const event_cfg_t *ev = &s_cfg.events[ev_id];
    for (int i = 0; i < ev->count; i++) {
        const char *cmd = ev->actions[i];
        if (!event_cmd_is(cmd, "sa")) {
            continue;
        }
        const char *p = cmd + 3;
        char *end = NULL;
        long idx = strtol(p, &end, 0);
        if (end == p) {
            continue;
        }
        int commas = 0;
        const char *last = NULL;
        for (const char *q = p; *q != '\0'; q++) {
            if (*q == ',') {
                commas++;
                last = q;
            }
        }
        if (commas < 6 || last == NULL) {
            continue;
        }
        const char *c = last + 1;
        while (*c == ' ' || *c == '\t') {
            c++;
        }
        if (*c != '\0') {
            if (anim_out != NULL) {
                *anim_out = (int)idx;
            }
            return true;
        }
    }
    return false;
}

/* 事件动作里是否含 sa:/ul:（会打断/释放正在播放的 D 动画） */
static bool event_interrupts_anim(int ev_id)
{
    if (ev_id < 0 || ev_id >= EVT_COUNT) {
        return false;
    }
    const event_cfg_t *ev = &s_cfg.events[ev_id];
    for (int i = 0; i < ev->count; i++) {
        if (event_cmd_is(ev->actions[i], "sa") ||
            event_cmd_is(ev->actions[i], "ul")) {
            return true;
        }
        if (event_cmd_is(ev->actions[i], "clr")) {
            const char *arg = ev->actions[i] + 4;
            while (*arg == ' ' || *arg == '\t') arg++;
            if (ascii_ieq(arg, "anim") || ascii_ieq(arg, "all")) return true;
        }
    }
    return false;
}

/* 依次执行事件的动作（动作就是串口指令，交给 handle_line 入队） */
static void event_run_actions(int ev_id)
{
    if (!s_cfg.loaded || ev_id < 0 || ev_id >= EVT_COUNT) {
        return;
    }
    const event_cfg_t *ev = &s_cfg.events[ev_id];
    if (ev->count == 0) {
        ESP_LOGI(TAG, "[event] %s: (no action)", s_event_keys[ev_id]);
        return;
    }
    ESP_LOGI(TAG, "[event] %s: %d action(s)", s_event_keys[ev_id], ev->count);
    for (int i = 0; i < ev->count; i++) {
        char cmd[EVT_ACTION_LEN];
        snprintf(cmd, sizeof(cmd), "%s", ev->actions[i]);
        event_normalize_cmd(cmd);
        ESP_LOGI(TAG, "  [event] -> %s", cmd);
        if (strncmp(cmd, "cfg:", 4) != 0) handle_line(cmd);
    }
}

static void event_fire_b(int btn);
static void event_fire_o(int btn);

/* D/U 阶段结束条件：已抬起、D back 完成、U back 完成，三者都满足才进 B */
static void event_try_b(int btn)
{
    btn_evt_state_t *st = &s_btn_state[btn];

    if (st->stage != EVT_STAGE_SEQ) {
        return;
    }
    if (!st->released) {
        ESP_LOGI(TAG, "[event] btn%d wait release before B", btn);
        return;
    }
    if (st->d_wait_back || st->u_wait_back) {
        ESP_LOGI(TAG, "[event] btn%d wait back before B (D=%d U=%d)", btn,
                 st->d_wait_back, st->u_wait_back);
        return;
    }
    ESP_LOGI(TAG, "[event] btn%d D/U complete -> B", btn);
    event_fire_b(btn);
}

/* 触发 B：B 里有带 back 的动画则等它的 over 再触发 O，否则立即 O */
static void event_fire_b(int btn)
{
    int id = EVT_TOUCH_LB + btn * 4;
    int anim = -1;
    bool back = event_find_back(id, &anim);
    btn_evt_state_t *st = &s_btn_state[btn];

    st->d_wait_back = false;
    st->u_wait_back = false;
    st->d_anim = -1;
    st->u_anim = -1;
    st->released = false;
    event_run_actions(id);
    if (back) {
        st->stage = EVT_STAGE_B_BACK;
        st->b_anim = anim;
        ESP_LOGI(TAG, "[event] btn%d B: wait anim [%d] back", btn, anim);
    } else {
        st->stage = EVT_STAGE_IDLE;
        st->b_anim = -1;
        event_fire_o(btn);
    }
}

static void event_fire_o(int btn)
{
    event_run_actions(EVT_TOUCH_LO + btn * 4);
    s_btn_state[btn].stage = EVT_STAGE_IDLE;
    s_btn_state[btn].d_wait_back = false;
    s_btn_state[btn].u_wait_back = false;
    s_btn_state[btn].d_anim = -1;
    s_btn_state[btn].u_anim = -1;
    s_btn_state[btn].b_anim = -1;
    s_btn_state[btn].released = false;
}

/* 渲染任务里处理一个触摸/事件状态（U/D 由触摸或 ev: 触发） */
/* Called on the render task. A toggled-off component keeps its key so it
 * can be shown again. Only the visible page receives input. */
static void ui_binding_fire(int ev_id)
{
    for (int i = 0; i < SYS_MAX_UIS; i++) {
        ui_cfg_t *u = &s_cfg.uis[i];
        if (!u->from_file || !u->obj || lv_obj_has_flag(u->obj, LV_OBJ_FLAG_HIDDEN))
            continue;
        bool changed = false;
        for (int j = 0; j < u->part_count; j++) {
            ui_part_t *part = &u->parts[j];
            ui_binding_t b = part->binding;
            if (!part->obj || !b.action || b.event != ev_id) continue;
            if (b.action == UI_BIND_TOGGLE) {
                changed = true;
                if (lv_obj_has_flag(part->obj, LV_OBJ_FLAG_HIDDEN))
                    lv_obj_clear_flag(part->obj, LV_OBJ_FLAG_HIDDEN);
                else
                    lv_obj_add_flag(part->obj, LV_OBJ_FLAG_HIDDEN);
            } else {
                /* Web canvases are opaque and normally sit above the animation. */
                if (b.action == UI_BIND_PLAY && s_cfg.anims[b.target].valid)
        ui_show_index(i, true, 0, 0, 0, false, false);
                char cmd[16] = "sa:stop";
                if (b.action == UI_BIND_PLAY || b.action == UI_BIND_SHOW)
                    snprintf(cmd, sizeof(cmd), "%s:%u",
                             b.action == UI_BIND_PLAY ? "sa" : "su", (unsigned)b.target);
                handle_line(cmd);
            }
        }
        if (changed) ui_refresh();
    }
}

static void event_apply(int ev_id)
{
    if (ev_id < 0 || ev_id >= EVT_COUNT) {
        return;
    }
    if (ev_id == EVT_UPSD) {
        event_run_actions(EVT_UPSD);
        return;
    }
    int btn = ev_id / 4;
    int kind = ev_id % 4;
    if (kind <= 1 && s_cfg.loaded) ui_binding_fire(ev_id);
    if (btn < 0 || btn >= EVT_BTN_COUNT) {
        return;
    }
    btn_evt_state_t *st = &s_btn_state[btn];

    if (kind == 1) {            /* D：按下，开始新序列；不执行 U/B/O */
        memset(st, 0, sizeof(*st));
        st->pressed = true;
        st->stage = EVT_STAGE_SEQ;
        st->d_anim = st->u_anim = st->b_anim = -1;
        int anim = -1;
        bool back = event_find_back(EVT_TOUCH_LD + btn * 4, &anim);
        event_run_actions(EVT_TOUCH_LD + btn * 4);
        st->d_wait_back = back;
        st->d_anim = back ? anim : -1;
        ESP_LOGI(TAG, "[event] btn%d D(down): %s", btn,
                 back ? "wait D back + release before B"
                      : "wait release before B");
        return;
    }

    if (kind == 0) {            /* U：抬起 */
        if (st->stage == EVT_STAGE_B_BACK) {
            /* B 已在执行，抬起只更新物理状态 */
            st->pressed = false;
            st->released = true;
            return;
        }
        if (st->stage != EVT_STAGE_SEQ) {
            /* 没有 D 序列（例如调试 ev:0）：按“只有 U”处理 */
            memset(st, 0, sizeof(*st));
            st->stage = EVT_STAGE_SEQ;
            st->d_anim = st->u_anim = st->b_anim = -1;
        }
        st->pressed = false;
        st->released = true;
        int anim = -1;
        bool back = event_find_back(EVT_TOUCH_LU + btn * 4, &anim);
        bool interrupts = event_interrupts_anim(EVT_TOUCH_LU + btn * 4);
        event_run_actions(EVT_TOUCH_LU + btn * 4);
        if (interrupts && st->d_wait_back) {
            /* U 的 sa/ul 会打断/释放 D 动画，D 的 over 不会再到来 */
            ESP_LOGI(TAG, "[event] btn%d U starts sa, D back interrupted", btn);
            st->d_wait_back = false;
            st->d_anim = -1;
        }
        st->u_wait_back = back;
        st->u_anim = back ? anim : -1;
        ESP_LOGI(TAG, "[event] btn%d U(up): %s", btn,
                 back ? "wait U back before B" : "U done, check D");
        event_try_b(btn);
        return;
    }

    if (kind == 2) {            /* 调试：直接触发 B */
        event_fire_b(btn);
    } else {                    /* 调试：直接触发 O */
        event_fire_o(btn);
    }
}

/* anim 播完带 back 的时候调用；推进 D/U -> B -> O */
static void event_on_back(int anim_idx)
{
    for (int b = 0; b < EVT_BTN_COUNT; b++) {
        btn_evt_state_t *st = &s_btn_state[b];
        bool progressed = false;

        if (st->d_wait_back &&
            (st->d_anim < 0 || st->d_anim == anim_idx)) {
            st->d_wait_back = false;
            st->d_anim = -1;
            progressed = true;
            ESP_LOGI(TAG, "[event] btn%d D anim [%d] back", b, anim_idx);
        }
        if (st->u_wait_back &&
            (st->u_anim < 0 || st->u_anim == anim_idx)) {
            st->u_wait_back = false;
            st->u_anim = -1;
            progressed = true;
            ESP_LOGI(TAG, "[event] btn%d U anim [%d] back", b, anim_idx);
        }
        if (st->stage == EVT_STAGE_B_BACK &&
            (st->b_anim < 0 || st->b_anim == anim_idx)) {
            ESP_LOGI(TAG, "[event] btn%d B anim [%d] back -> O", b, anim_idx);
            st->stage = EVT_STAGE_IDLE;
            st->b_anim = -1;
            event_fire_o(b);
            continue;
        }
        if (progressed) {
            event_try_b(b);
        }
    }
}

/* ---- 行缓冲：支持无回车、串口助手批量发送、全角输入 ---- */
#define LINE_IDLE_FAST_MS 50
#define LINE_IDLE_SLOW_MS 1000

typedef struct {
    char buf[SYS_LINE_BUF];
    int len;
} line_state_t;

static line_state_t s_line;
static uint8_t s_u8[4];
static int s_u8_len;

static bool line_fixed_complete(void)
{
    return ascii_ieq(s_line.buf, "sr") ||
           ascii_ieq(s_line.buf, "reload") ||
           ascii_ieq(s_line.buf, "sa:stop") ||
           ascii_ieq(s_line.buf, "sa:list") ||
           ascii_ieq(s_line.buf, "help") ||
           ascii_ieq(s_line.buf, "?") ||
           ascii_ieq(s_line.buf, "cn:ram") ||
           ascii_ieq(s_line.buf, "cn:esp") ||
           /* 带参数的 cn 命令不要放这里（会在参数到达前提前执行）；
            * cn:sdr 走 50ms 静默/换行提交。 */
           ascii_ieq(s_line.buf, "cn:sdd") ||
           ascii_ieq(s_line.buf, "cn esp") ||
           ascii_ieq(s_line.buf, "ul:all");
}

static void line_flush(void)
{
    if (s_line.len > 0) {
        s_line.buf[s_line.len] = '\0';
        if (!strncmp(s_line.buf, "net:", 4)) {
            network_command(s_line.buf+4);
            memset(s_line.buf, 0, sizeof(s_line.buf));
        } else handle_line(s_line.buf);
        s_line.len = 0;
    }
}

static void line_feed(char c)
{
    if (c == '\r' || c == '\n') {
        line_flush();
        return;
    }
    if (c < 0x20 || c >= 0x7f) {
        return;
    }
    if (s_line.len >= (int)sizeof(s_line.buf) - 2) {
        s_line.len = 0;
    }
    s_line.buf[s_line.len++] = c;
    s_line.buf[s_line.len] = '\0';

    /* 固定命令可立即执行；sa:<...> 等 50ms 静默后提交，避免截断数字参数 */
    if (line_fixed_complete()) {
        line_flush();
    }
}

/* 串口助手无回车：固定命令和 sa/pl/ul/cn 指令用 50ms 快速超时，其它 1s */
static bool line_ready_short(void)
{
    if (s_line.len <= 0) {
        return false;
    }
    if (line_fixed_complete()) {
        return true;
    }
    return ascii_ieq_n(s_line.buf, "sa:", 3) ||
           ascii_ieq_n(s_line.buf, "pl:", 3) ||
           ascii_ieq_n(s_line.buf, "ul:", 3) ||
           ascii_ieq_n(s_line.buf, "su:", 3) ||
           ascii_ieq_n(s_line.buf, "clr:", 4) ||
           ascii_ieq_n(s_line.buf, "ef:", 3) ||
           ascii_ieq_n(s_line.buf, "ev:", 3) ||
           ascii_ieq_n(s_line.buf, "ml:", 3) ||
           ascii_ieq_n(s_line.buf, "cn", 2);
}

static void utf8_feed(unsigned char b)
{
    if (b < 0x80) {
        s_u8_len = 0;
        line_feed((char)b);
        return;
    }
    if (s_u8_len >= (int)sizeof(s_u8)) {
        s_u8_len = 0;
        return;
    }
    s_u8[s_u8_len++] = b;

    int need;
    if ((s_u8[0] & 0xE0) == 0xC0) {
        need = 2;
    } else if ((s_u8[0] & 0xF0) == 0xE0) {
        need = 3;
    } else if ((s_u8[0] & 0xF8) == 0xF0) {
        need = 4;
    } else {
        s_u8_len = 0;
        return;
    }
    if (s_u8_len < need) {
        return;
    }

    uint32_t cp = 0;
    if (need == 2) {
        cp = ((uint32_t)(s_u8[0] & 0x1F) << 6) | (s_u8[1] & 0x3F);
    } else if (need == 3) {
        cp = ((uint32_t)(s_u8[0] & 0x0F) << 12) |
             ((uint32_t)(s_u8[1] & 0x3F) << 6) | (s_u8[2] & 0x3F);
    } else {
        cp = ((uint32_t)(s_u8[0] & 0x07) << 18) |
             ((uint32_t)(s_u8[1] & 0x3F) << 12) |
             ((uint32_t)(s_u8[2] & 0x3F) << 6) | (s_u8[3] & 0x3F);
    }
    s_u8_len = 0;

    if (cp == 0x3000) {
        line_feed(' ');
    } else if (cp >= 0xFF01 && cp <= 0xFF5E) {
        line_feed((char)(cp - 0xFEE0));
    }
}

static bool tail_matches(const char *buf, int len, const char *pat, int pat_len)
{
    if (len < pat_len) {
        return false;
    }
    for (int i = 0; i < pat_len; i++) {
        if (tolower((unsigned char)buf[len - pat_len + i]) != pat[i]) {
            return false;
        }
    }
    return true;
}

static void input_task(void *arg)
{
    (void)arg;
    uint8_t rx_buf[128];
    static const char hello[] = "cn esp";
    TickType_t last_rx = xTaskGetTickCount();

    while (true) {
        if (!s_uart_ready) {
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }
        static char wireless[512];
        if (network_read(wireless)) {
            if (!strncmp(wireless, "net:", 4)) network_command(wireless+4);
            else handle_line(wireless);
        }
        int n = uart_read_bytes(UART_INPUT_PORT, rx_buf, sizeof(rx_buf),
                                pdMS_TO_TICKS(20));
        for (int i = 0; i < n; i++) {
            char raw = (char)rx_buf[i];

            static char tail[8];
            static int tail_len;
            if (tail_len < (int)sizeof(tail)) {
                tail[tail_len++] = raw;
            } else {
                memmove(tail, tail + 1, sizeof(tail) - 1);
                tail[sizeof(tail) - 1] = raw;
            }
            if (tail_matches(tail, tail_len, hello, 6)) {
                static const char reply[] = "bk esp\n";
                protocol_write(reply, sizeof(reply) - 1);
                ESP_LOGI(TAG, "PC handshake: cn esp -> bk esp");
                tail_len = 0;
            }

            utf8_feed((unsigned char)raw);
        }

        if (n > 0) {
            last_rx = xTaskGetTickCount();
        }

        TickType_t now = xTaskGetTickCount();
        uint32_t idle_ms = line_ready_short() ? LINE_IDLE_FAST_MS : LINE_IDLE_SLOW_MS;
        if (s_line.len > 0 &&
            (now - last_rx) >= pdMS_TO_TICKS(idle_ms)) {
            line_flush();
        }
    }
}

/* ================================ main ================================ */

void app_main(void)
{
    s_app_start_us = esp_timer_get_time();
    esp_err_t bl_status = backlight_init_off();
    setvbuf(stdout, NULL, _IONBF, 0);
    img_crc32_init();

    s_sd_mutex = xSemaphoreCreateMutex();
    if (s_sd_mutex == NULL) {
        ESP_LOGW(TAG, "SD mutex create failed");
    }
    s_cmd_queue = xQueueCreate(SYS_CMD_QUEUE_LEN, sizeof(sys_cmd_t));
    if (s_cmd_queue == NULL) {
        ESP_LOGE(TAG, "command queue create failed");
    }

    bool uart_ok = uart_input_init();

    network_printf("\n\n===== " CONFIG_IDF_TARGET " PlugPet =====\n");
    network_printf("LCD  : ST7789 240x240 SCLK=%d MOSI=%d CS=%d DC=%d RST=%d BL=%d\n",
           LCD_PIN_SCLK, LCD_PIN_MOSI, LCD_PIN_CS, LCD_PIN_DC, LCD_PIN_RST, LCD_PIN_BL);
    network_printf("SD   : SDIO %d-bit CLK=%d CMD=%d D0=%d D1=%d D2=%d D3=%d @%d kHz\n",
           SD_SDIO_WIDTH, SD_PIN_CLK, SD_PIN_CMD, SD_PIN_D0, SD_PIN_D1,
           SD_PIN_D2, SD_PIN_D3, SD_SDIO_FREQ_KHZ);
    network_printf("CFG  : " CFG_PATH " (read at boot; send sr to reload)\n");
    network_printf("CMD  : sa | sa:stop | sa:list | pl | ul | su | ml | ef | cn:ram/rtc | sr\n");
    network_printf("       cfg:begin/data/end | cfg:web/webread/image | cfg:pluginread/plugins (TF text)\n");
    network_printf("==================================================\n\n");

    // Read TF defaults and saved overrides before LVGL can submit the splash.
    system_read_config();
    network_load_settings();
    if (bl_status == ESP_OK && display_init() == ESP_OK) {
        ui_init();
        xTaskCreatePinnedToCore(render_task, "sys_render", 8192, NULL, 3, NULL,
                                CONFIG_FREERTOS_NUMBER_OF_CORES - 1);
        if (xTaskCreatePinnedToCore(anim_packed_decode_worker, "anim_decode",
                                    4096, NULL, 2, &s_pdecode_task,
                                    CONFIG_FREERTOS_NUMBER_OF_CORES - 1) != pdPASS) {
            s_pdecode_task = NULL;
            ESP_LOGW(TAG, "packed animation decode task unavailable; using sync decode");
        }
    } else {
        ESP_LOGE(TAG, "display init FAILED");
    }

    network_start();
    if (uart_ok) {
        uart_ok = xTaskCreate(input_task, "sys_input", 8192, NULL, 4, NULL) == pdPASS;
    } else {
        ESP_LOGW(TAG, "uart init FAILED; no commands");
    }

    if (touch_input_init() != 0) {
        ESP_LOGW(TAG, "touch init failed; use ev:<0..12> to trigger events");
    }

    vTaskDelay(pdMS_TO_TICKS(12000));
    network_health(uart_ok && render_alive);
}
