/*
 * app/animtools.h -- GIF/精灵切片 → .espimg 的转换工具
 */
#ifndef PCASSIST_ANIMTOOLS_H
#define PCASSIST_ANIMTOOLS_H

#include <stdbool.h>
#include <stddef.h>
#include <windows.h>

#define ANIMTOOLS_MAX_FRAMES 128

typedef struct anim_build {
        wchar_t esp_dir[MAX_PATH];   /* 临时目录，内含 input_<n>.espimg */
        char name[64];               /* 建议的 ASCII 动画名 */
        int frames;
        int w, h, t;
} anim_build_t;

bool animtools_init(const wchar_t *exe_dir, char *err, size_t cap);
void animtools_shutdown(void);

/* 打开文件对话框并转换为临时 .espimg。取消时 err 为空。 */
bool animtools_select_gif(anim_build_t *b, char *err, size_t cap);

/* 选择任意一张已切好的图片，自动索引同目录、同名、数字后缀的图片
 * （按数字升序，如 neco_dance_0.png .. neco_dance_21.png），整组转为帧。 */
bool animtools_select_sprite(anim_build_t *b, int interval,
                             char *err, size_t cap);

/* 将原始帧缩放并放在输出画幅中，裁去画幅之外的部分。 */
bool animtools_reframe(const anim_build_t *source, anim_build_t *result,
                       int x, int y, int zoom, int width, int height,
                       char *err, size_t cap);

/* 释放一次导入生成的临时文件。 */
void animtools_discard_build(const anim_build_t *b);

/* Load ESPIMG payloads for a single PSRAM preview. Caller owns the returned buffer. */
unsigned char *animtools_preview_payload(const anim_build_t *b, int *bpp,
                                         size_t *size, unsigned long *crc,
                                         char *err, size_t cap);

/* 读取 .espimg 头里的宽高。 */
bool animtools_esp_size(const wchar_t *esp, int *w, int *h);

/* 把临时帧转换为 BMP（供 LCUI background-image 预览），返回成功帧数。 */
int animtools_build_bmps(const anim_build_t *b,
                         wchar_t paths[][MAX_PATH], int max,
                         char *err, size_t cap);

/* 单个 .espimg → BMP；mirror: 0 无, 1 x, 2 y, 3 xy。 */
bool animtools_esp_to_bmp(const wchar_t *esp, const wchar_t *bmp,
                          char *err, size_t cap);
bool animtools_esp_to_bmp_mirror(const wchar_t *esp, const wchar_t *bmp,
                                 int mirror, char *err, size_t cap);

/* 把临时 .espimg 复制到 <sdcard>\anim\<final_name>\<final_name>_N.espimg。 */
bool animtools_export(const anim_build_t *b, const wchar_t *sdcard,
                      const wchar_t *final_name, char *err, size_t cap);

/* 回滚刚创建的导出目录。 */
void animtools_discard_export(const wchar_t *sdcard, const wchar_t *name);

/* 文件名 → 仅含 A-Z/a-z/0-9/_/- 的 UTF-8 名称。 */
void animtools_sanitize_name(const wchar_t *src, char *out, size_t cap);

#endif /* PCASSIST_ANIMTOOLS_H */
