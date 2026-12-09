/*
 * app/uipreview.h -- 把 sdcard/ui/xxx.txt 描述型 UI 渲染成预览 BMP
 */
#ifndef PCASSIST_UIPREVIEW_H
#define PCASSIST_UIPREVIEW_H

#include <stdbool.h>
#include <stddef.h>
#include <wchar.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * 渲染描述型 UI 到 24 位 BMP。
 *   desc_path  ui/xxx.txt 绝对路径；为空时用 lab 渲染旧写法文本框
 *   lab        旧写法 [ui:X] lab= 文本（desc_path 为空时使用）
 *   sdcard     sdcard 根目录，用于解析 [image] src
 *   pixel_size 输出 BMP 边长（像素）；UI 逻辑坐标固定 240x240
 * 成功返回 true，并按顺序生成 out_bmp。
 */
bool uipreview_render(const wchar_t *desc_path, const wchar_t *lab,
                      const wchar_t *sdcard, int pixel_size,
                      const wchar_t *out_bmp, char *err, size_t cap);

typedef struct uipreview_meter {
        int index, min, max, value;
} uipreview_meter_t;

/* Override one meter in memory for live preview. */
bool uipreview_render_meter(const wchar_t *desc_path, const wchar_t *sdcard,
                            int pixel_size, const wchar_t *out_bmp,
                            const uipreview_meter_t *meter, char *err, size_t cap);

#ifdef __cplusplus
}
#endif

#endif /* PCASSIST_UIPREVIEW_H */
