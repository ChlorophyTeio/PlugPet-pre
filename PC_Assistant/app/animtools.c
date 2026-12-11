/* GIF 与图片序列导入、ESPIMG 帧转换和预览。 */
#define COBJMACROS
#include "animtools.h"

#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <wctype.h>
#include <wincodec.h>

#include "miniz.h"

#include "winframe.h"

/* 对应 ESP32-S3 固件的 4 MiB 帧数据上限及 LVGL 11 位尺寸。 */
#define MAX_FRAME_PIXELS ((4u * 1024 * 1024) / 3)
#define MAX_FRAME_SIDE 2047u
#define MAX_IMPORT_PIXELS (32u * 1024 * 1024)

static wchar_t g_preview[MAX_PATH];
static wchar_t g_ini_path[MAX_PATH];
static wchar_t g_last_dir[MAX_PATH];
static unsigned g_seq;

static void path_join(wchar_t *out, size_t cap, const wchar_t *a,
                      const wchar_t *b)
{
        swprintf(out, cap, L"%ls\\%ls", a, b);
}

static bool ensure_dir(const wchar_t *path)
{
        if (CreateDirectoryW(path, NULL)) {
                return true;
        }
        return GetLastError() == ERROR_ALREADY_EXISTS;
}

static bool delete_tree(const wchar_t *path)
{
        wchar_t pattern[MAX_PATH];
        WIN32_FIND_DATAW fd;
        HANDLE h;

        swprintf(pattern, MAX_PATH, L"%ls\\*", path);
        h = FindFirstFileW(pattern, &fd);
        if (h == INVALID_HANDLE_VALUE) {
                return GetLastError() == ERROR_FILE_NOT_FOUND ||
                       GetLastError() == ERROR_PATH_NOT_FOUND;
        }
        do {
                wchar_t child[MAX_PATH];

                if (wcscmp(fd.cFileName, L".") == 0 ||
                    wcscmp(fd.cFileName, L"..") == 0) {
                        continue;
                }
                swprintf(child, MAX_PATH, L"%ls\\%ls", path, fd.cFileName);
                if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                        delete_tree(child);
                } else {
                        SetFileAttributesW(child, FILE_ATTRIBUTE_NORMAL);
                        DeleteFileW(child);
                }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
        return RemoveDirectoryW(path) != 0;
}

static bool open_dialog(const wchar_t *filter, wchar_t *out, DWORD size,
                        char *err, size_t cap)
{
        OPENFILENAMEW ofn;

        memset(&ofn, 0, sizeof(ofn));
        out[0] = L'\0';
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner = app_window_hwnd();
        ofn.lpstrFilter = filter;
        ofn.lpstrFile = out;
        ofn.nMaxFile = size;
        ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
        if (g_last_dir[0] != L'\0') {
                ofn.lpstrInitialDir = g_last_dir;
        }
        if (GetOpenFileNameW(&ofn) != TRUE) {
                DWORD code = CommDlgExtendedError();
                if (code == FNERR_BUFFERTOOSMALL) {
                        snprintf(err, cap, "文件路径过长，请将素材移动到较短的路径。");
                } else if (code) {
                        snprintf(err, cap, "无法选择文件（错误 %lu）。", (unsigned long)code);
                }
                return false;
        }
        /* 记住本次文件所在目录，下次对话框从这里开始 */
        {
                wchar_t dir[MAX_PATH];
                wchar_t *slash;

                wcsncpy(dir, out, MAX_PATH - 1);
                dir[MAX_PATH - 1] = L'\0';
                slash = wcsrchr(dir, L'\\');
                if (slash != NULL && slash != dir) {
                        *slash = L'\0';
                        wcsncpy(g_last_dir, dir, MAX_PATH - 1);
                        g_last_dir[MAX_PATH - 1] = L'\0';
                        if (g_ini_path[0] != L'\0') {
                                WritePrivateProfileStringW(
                                    L"paths", L"last_dir", g_last_dir,
                                    g_ini_path);
                        }
                }
        }
        return true;
}

static bool prepare_work(anim_build_t *b, char *err, size_t cap)
{
        if (!g_preview[0] || !ensure_dir(g_preview) ||
            swprintf(b->esp_dir, MAX_PATH, L"%ls\\import_%u", g_preview, ++g_seq) < 0 ||
            !CreateDirectoryW(b->esp_dir, NULL)) {
                b->esp_dir[0] = L'\0';
                snprintf(err, cap, "无法创建动画临时目录，请检查上位机目录的写入权限。");
                return false;
        }
        return true;
}

void animtools_discard_build(const anim_build_t *b)
{
        if (b->esp_dir[0]) delete_tree(b->esp_dir);
}

void animtools_sanitize_name(const wchar_t *src, char *out, size_t cap)
{
        const wchar_t *base = src;
        const wchar_t *p;
        size_t n = 0;

        if (src == NULL) {
                snprintf(out, cap, "anim");
                return;
        }
        for (p = src; *p; p++) {
                if (*p == L'\\' || *p == L'/' || *p == L':') {
                        base = p + 1;
                }
        }
        for (p = base; *p && *p != L'.'; p++) {
                wchar_t c = *p;
                if (c < 128 && (isalnum((int)c) || c == L'_' || c == L'-')) {
                        if (n + 1 < cap) {
                                out[n++] = (char)c;
                        }
                } else if (n + 1 < cap) {
                        out[n++] = '_';
                }
        }
        out[n] = '\0';
        if (n == 0) {
                snprintf(out, cap, "anim");
        }
}

bool animtools_init(const wchar_t *exe_dir, char *err, size_t cap)
{
        if (swprintf(g_preview, MAX_PATH, L"%ls\\preview", exe_dir) < 0 ||
            swprintf(g_ini_path, MAX_PATH, L"%ls\\pcassistant.ini", exe_dir) < 0) {
                g_preview[0] = L'\0';
                snprintf(err, cap, "上位机路径过长，无法创建动画临时目录。");
                return false;
        }
        GetPrivateProfileStringW(L"paths", L"last_dir", exe_dir, g_last_dir,
                                 MAX_PATH, g_ini_path);
        DWORD attrs = GetFileAttributesW(g_last_dir);
        if (attrs == INVALID_FILE_ATTRIBUTES || !(attrs & FILE_ATTRIBUTE_DIRECTORY)) {
                swprintf(g_last_dir, MAX_PATH, L"%ls", exe_dir);
        }
        delete_tree(g_preview);
        if (!ensure_dir(g_preview)) {
                snprintf(err, cap, "无法创建 preview 目录。");
                return false;
        }
        return true;
}

void animtools_shutdown(void)
{
        if (g_preview[0]) delete_tree(g_preview);
}

typedef struct sprite_cand {
        wchar_t path[MAX_PATH];
        wchar_t name[MAX_PATH];
        long num;
} sprite_cand_t;

static int sprite_cand_cmp(const void *pa, const void *pb)
{
        const sprite_cand_t *a = (const sprite_cand_t *)pa;
        const sprite_cand_t *b = (const sprite_cand_t *)pb;

        if (a->num < b->num) {
                return -1;
        }
        if (a->num > b->num) {
                return 1;
        }
        return _wcsicmp(a->name, b->name);
}

static bool all_digits(const wchar_t *s)
{
        if (*s == L'\0') {
                return false;
        }
        for (; *s; s++) {
                if (!iswdigit((wint_t)*s)) {
                        return false;
                }
        }
        return true;
}

/* neco_dance_12.png -> prefix="neco_dance_", ext=".png", num=12 */
static bool split_numbered_name(const wchar_t *name, wchar_t *prefix,
                                size_t pcap, wchar_t *ext, size_t ecap,
                                long *num)
{
        const wchar_t *dot = wcsrchr(name, L'.');
        const wchar_t *stem_end = dot != NULL ? dot : name + wcslen(name);
        const wchar_t *p = stem_end;
        size_t n;

        ext[0] = L'\0';
        if (dot != NULL) {
                wcsncpy(ext, dot, ecap - 1);
                ext[ecap - 1] = L'\0';
        }
        while (p > name && iswdigit((wint_t)p[-1])) {
                p--;
        }
        n = (size_t)(p - name);
        if (n >= pcap) {
                n = pcap - 1;
        }
        wcsncpy(prefix, name, n);
        prefix[n] = L'\0';
        /* p 到 stem_end 之间全是数字（扩展名已排除）。 */
        if (p == stem_end) {
                *num = -1;
                return false;
        }
        *num = wcstol(p, NULL, 10);
        return true;
}

static int single_candidate(sprite_cand_t *out, const wchar_t *src,
                            const wchar_t *name, long num)
{
        wcsncpy(out[0].path, src, MAX_PATH - 1);
        out[0].path[MAX_PATH - 1] = L'\0';
        wcsncpy(out[0].name, name, MAX_PATH - 1);
        out[0].name[MAX_PATH - 1] = L'\0';
        out[0].num = num > 0 ? num : 0;
        return 1;
}

/* 扫描与 src 同目录、同前缀、同扩展名且后缀为数字的图片，按数字升序。 */
static int collect_sprite_frames(const wchar_t *src, sprite_cand_t *out,
                                 int max)
{
        wchar_t dir[MAX_PATH];
        wchar_t name[MAX_PATH];
        wchar_t prefix[MAX_PATH];
        wchar_t ext[32];
        wchar_t pattern[MAX_PATH];
        const wchar_t *slash = wcsrchr(src, L'\\');
        WIN32_FIND_DATAW fd;
        HANDLE h;
        long num = -1;
        int count = 0;

        if (slash == NULL) {
                wcscpy(dir, L".");
                wcsncpy(name, src, MAX_PATH - 1);
                name[MAX_PATH - 1] = L'\0';
        } else {
                size_t dl = (size_t)(slash - src);
                if (dl >= MAX_PATH) {
                        dl = MAX_PATH - 1;
                }
                wcsncpy(dir, src, dl);
                dir[dl] = L'\0';
                wcsncpy(name, slash + 1, MAX_PATH - 1);
                name[MAX_PATH - 1] = L'\0';
        }
        if (!split_numbered_name(name, prefix, MAX_PATH, ext, 32, &num)) {
                return single_candidate(out, src, name, num);
        }
        if (swprintf(pattern, MAX_PATH, L"%ls\\%ls*%ls", dir, prefix, ext) < 0) return -2;
        h = FindFirstFileW(pattern, &fd);
        if (h == INVALID_HANDLE_VALUE) {
                return single_candidate(out, src, name, num);
        }
        do {
                wchar_t cand[MAX_PATH];
                const wchar_t *stem_end;
                size_t plen, clen, middle;

                if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                        continue;
                }
                wcsncpy(cand, fd.cFileName, MAX_PATH - 1);
                cand[MAX_PATH - 1] = L'\0';
                plen = wcslen(prefix);
                if (_wcsnicmp(cand, prefix, plen) != 0) {
                        continue;
                }
                clen = wcslen(cand);
                if (ext[0] != L'\0') {
                        size_t el = wcslen(ext);
                        if (clen <= el ||
                            _wcsicmp(cand + clen - el, ext) != 0) {
                                continue;
                        }
                        stem_end = cand + clen - el;
                } else {
                        stem_end = cand + clen;
                }
                if (stem_end <= cand + plen) continue;
                middle = (size_t)(stem_end - (cand + plen));
                if (middle == 0) {
                        continue;
                }
                {
                        wchar_t mid[32];
                        if (middle >= sizeof(mid) / sizeof(mid[0])) {
                                continue;
                        }
                        wcsncpy(mid, cand + plen, middle);
                        mid[middle] = L'\0';
                        if (!all_digits(mid)) {
                                continue;
                        }
                }
                if (count >= max) {
                        FindClose(h);
                        return -1;
                }
                if (swprintf(out[count].path, MAX_PATH, L"%ls\\%ls", dir, cand) < 0) {
                        FindClose(h);
                        return -2;
                }
                wcsncpy(out[count].name, cand, MAX_PATH - 1);
                out[count].name[MAX_PATH - 1] = L'\0';
                out[count].num = wcstol(cand + plen, NULL, 10);
                count++;
        } while (FindNextFileW(h, &fd));
        FindClose(h);
        if (count == 0) {
                return single_candidate(out, src, name, num);
        }
        qsort(out, (size_t)count, sizeof(out[0]), sprite_cand_cmp);
        return count;
}

bool animtools_esp_size(const wchar_t *esp, int *w, int *h)
{
        FILE *fp = _wfopen(esp, L"rb");
        unsigned char hdr[32];
        bool ok = false;

        if (fp == NULL) {
                return false;
        }
        if (fread(hdr, 1, sizeof(hdr), fp) == sizeof(hdr) &&
            memcmp(hdr, "ESPI", 4) == 0 && hdr[4] == 1) {
                *w = hdr[8] | (hdr[9] << 8);
                *h = hdr[10] | (hdr[11] << 8);
                ok = *w > 0 && *h > 0;
        }
        fclose(fp);
        return ok;
}

unsigned char *animtools_preview_payload(const anim_build_t *b, int *bpp,
                                         size_t *size, unsigned long *crc,
                                         char *err, size_t cap)
{
        size_t pixels = (size_t)b->w * b->h;
        unsigned char *data = NULL, *frame = NULL;
        int formats[ANIMTOOLS_MAX_FRAMES];
        wchar_t path[MAX_PATH];
        *bpp = 2;
        if (b->frames < 1 || b->frames > ANIMTOOLS_MAX_FRAMES ||
            b->w < 1 || b->w > 240 || b->h < 1 || b->h > 240) {
                snprintf(err, cap, "临时播放画幅须在 240×240 以内。");
                return NULL;
        }
        for (int i = 0; i < b->frames; ++i) {
                unsigned char header[32];
                if (swprintf(path, MAX_PATH, L"%ls\\input_%d.espimg", b->esp_dir, i) < 0) goto bad_frame;
                FILE *file = _wfopen(path, L"rb");
                if (!file) goto bad_frame;
                bool ok = fread(header, 1, sizeof(header), file) == sizeof(header);
                fclose(file);
                if (!ok || memcmp(header, "ESPI", 4) || header[4] != 1 ||
                    header[5] > 1 || header[6] != 1 ||
                    (header[8] | header[9] << 8) != b->w ||
                    (header[10] | header[11] << 8) != b->h) goto bad_frame;
                formats[i] = header[5] + 2;
                if (formats[i] == 3) *bpp = 3;
        }
        *size = pixels * *bpp * b->frames;
        if (*size > 6 * 1024 * 1024) {
                snprintf(err, cap, "动画超过 6 MiB，请缩小输出画幅后重试。");
                return NULL;
        }
        data = malloc(*size);
        frame = malloc(pixels * 3);
        if (!data || !frame) {
                snprintf(err, cap, "上位机内存不足。");
                goto fail;
        }
        unsigned char *out = data;
        for (int i = 0; i < b->frames; ++i) {
                swprintf(path, MAX_PATH, L"%ls\\input_%d.espimg", b->esp_dir, i);
                FILE *file = _wfopen(path, L"rb");
                if (!file) goto bad_frame;
                size_t bytes = pixels * formats[i];
                bool ok = !fseek(file, 32, SEEK_SET) &&
                          fread(frame, 1, bytes, file) == bytes && fgetc(file) == EOF;
                fclose(file);
                if (!ok) goto bad_frame;
                if (formats[i] == *bpp) {
                        memcpy(out, frame, bytes);
                        out += bytes;
                } else {
                        for (size_t j = 0; j < bytes; j += 2) {
                                *out++ = frame[j];
                                *out++ = frame[j + 1];
                                *out++ = 255;
                        }
                }
        }
        *crc = mz_crc32(0, data, *size);
        free(frame);
        return data;

bad_frame:
        snprintf(err, cap, "无法读取临时动画帧，请重新导入素材。");
fail:
        free(frame);
        free(data);
        return NULL;
}

static void set_le32(unsigned char *buf, uint32_t value)
{
        for (int i = 0; i < 4; i++) buf[i] = (unsigned char)(value >> (8 * i));
}

static bool save_frame(const anim_build_t *b, unsigned index, const uint32_t *bgra,
                       char *err, size_t cap)
{
        size_t count = (size_t)b->w * b->h;
        bool alpha = false;
        for (size_t i = 0; i < count && !alpha; i++) alpha = (bgra[i] >> 24) != 255;
        size_t bytes = count * (alpha ? 3 : 2);
        unsigned char *data = malloc(bytes);
        if (!data) {
                snprintf(err, cap, "生成第 %u 帧时内存不足。", index + 1);
                return false;
        }
        unsigned char *dst = data;
        for (size_t i = 0; i < count; i++) {
                uint32_t px = bgra[i];
                uint16_t rgb565 = (uint16_t)(((px >> 8) & 0xf800) |
                                           ((px >> 5) & 0x07e0) | ((px >> 3) & 0x001f));
                *dst++ = (unsigned char)(rgb565 >> 8);
                *dst++ = (unsigned char)rgb565;
                if (alpha) *dst++ = (unsigned char)(px >> 24);
        }

        unsigned char hdr[32] = {'E', 'S', 'P', 'I', 1, alpha, 1, 0};
        hdr[8] = (unsigned char)b->w;
        hdr[9] = (unsigned char)(b->w >> 8);
        hdr[10] = (unsigned char)b->h;
        hdr[11] = (unsigned char)(b->h >> 8);
        set_le32(hdr + 12, (uint32_t)bytes);
        set_le32(hdr + 16, (uint32_t)mz_crc32(0, data, bytes));

        wchar_t path[MAX_PATH];
        FILE *file = NULL;
        if (swprintf(path, MAX_PATH, L"%ls\\input_%u.espimg", b->esp_dir, index) >= 0) {
                file = _wfopen(path, L"wb");
        }
        bool ok = file && fwrite(hdr, 1, sizeof(hdr), file) == sizeof(hdr) &&
                  fwrite(data, 1, bytes, file) == bytes;
        if (file && fclose(file) != 0) ok = false;
        free(data);
        if (!ok) {
                snprintf(err, cap, "无法写入第 %u 帧，请检查路径、权限和磁盘空间。", index + 1);
        }
        return ok;
}

static bool set_dimensions(anim_build_t *b, UINT w, UINT h, UINT count,
                           char *err, size_t cap)
{
        uint64_t pixels = (uint64_t)w * h;
        if (!w || !h || w > MAX_FRAME_SIDE || h > MAX_FRAME_SIDE || pixels > MAX_FRAME_PIXELS) {
                snprintf(err, cap, "帧尺寸 %u×%u 超出可导入范围，请缩小图片后重试。", w, h);
                return false;
        }
        if (pixels * count > MAX_IMPORT_PIXELS) {
                snprintf(err, cap, "%u 帧 %u×%u 的素材过大，请缩小图片或拆成几段。", count, w, h);
                return false;
        }
        b->w = (int)w;
        b->h = (int)h;
        b->frames = (int)count;
        return true;
}

static HRESULT copy_pixels(IWICImagingFactory *factory, IWICBitmapFrameDecode *frame,
                           UINT w, UINT h, uint32_t **pixels)
{
        IWICFormatConverter *converter = NULL;
        HRESULT hr = IWICImagingFactory_CreateFormatConverter(factory, &converter);
        if (FAILED(hr)) return hr;

        hr = IWICFormatConverter_Initialize(converter, (IWICBitmapSource *)frame,
                                            &GUID_WICPixelFormat32bppBGRA,
                                            WICBitmapDitherTypeNone, NULL, 0,
                                            WICBitmapPaletteTypeCustom);
        if (SUCCEEDED(hr)) {
                UINT bytes = w * h * 4;
                *pixels = malloc(bytes);
                hr = *pixels ? IWICFormatConverter_CopyPixels(converter, NULL, w * 4,
                                                               bytes, (BYTE *)*pixels)
                             : E_OUTOFMEMORY;
        }
        IWICFormatConverter_Release(converter);
        return hr;
}

static const wchar_t *file_name(const wchar_t *path)
{
        const wchar_t *slash = wcsrchr(path, L'\\');
        return slash ? slash + 1 : path;
}

static void file_name_utf8(const wchar_t *path, char *name, int cap)
{
        if (!WideCharToMultiByte(CP_UTF8, 0, file_name(path), -1, name, cap, NULL, NULL)) {
                snprintf(name, (size_t)cap, "图片文件");
        }
}

static bool open_bitmap(IWICImagingFactory *factory, const wchar_t *path,
                        IWICBitmapDecoder **decoder, char *err, size_t cap)
{
        HRESULT hr = IWICImagingFactory_CreateDecoderFromFilename(factory, path, NULL,
                                GENERIC_READ, WICDecodeMetadataCacheOnDemand, decoder);
        if (SUCCEEDED(hr)) return true;
        char name[MAX_PATH * 3];
        file_name_utf8(path, name, sizeof(name));
        const wchar_t *ext = wcsrchr(file_name(path), L'.');
        if (hr == WINCODEC_ERR_COMPONENTNOTFOUND && ext && _wcsicmp(ext, L".webp") == 0) {
                snprintf(err, cap, "无法解码 %s。请确认 Windows 可打开此 WebP，或转成 PNG/GIF。", name);
        } else {
                snprintf(err, cap, "无法读取 %s，文件可能已损坏、格式不受支持或无法访问（%08lX）。",
                         name, (unsigned long)hr);
        }
        return false;
}

static UINT gif_meta(IWICMetadataQueryReader *reader, const wchar_t *key, UINT fallback)
{
        PROPVARIANT value = {0};
        UINT result = fallback;

        if (reader && SUCCEEDED(IWICMetadataQueryReader_GetMetadataByName(reader, key, &value))) {
                switch (value.vt) {
                case VT_UI1: result = value.bVal; break;
                case VT_UI2: result = value.uiVal; break;
                case VT_BOOL: result = value.boolVal != VARIANT_FALSE; break;
                }
        }
        PropVariantClear(&value);
        return result;
}

static uint32_t gif_background(IWICImagingFactory *factory, IWICBitmapDecoder *decoder,
                               IWICMetadataQueryReader *meta)
{
        if (!gif_meta(meta, L"/logscrdesc/GlobalColorTableFlag", 0)) return 0;
        IWICPalette *palette = NULL;
        uint32_t color = 0;
        if (SUCCEEDED(IWICImagingFactory_CreatePalette(factory, &palette))) {
                WICColor colors[256];
                UINT count;
                UINT index = gif_meta(meta, L"/logscrdesc/BackgroundColorIndex", 0);
                if (SUCCEEDED(IWICBitmapDecoder_CopyPalette(decoder, palette)) &&
                    SUCCEEDED(IWICPalette_GetColors(palette, 256, colors, &count)) &&
                    index < count) {
                        color = colors[index] | 0xff000000u;
                }
                IWICPalette_Release(palette);
        }
        return color;
}

static bool decode_gif(IWICImagingFactory *factory, IWICBitmapDecoder *decoder,
                       anim_build_t *b, char *err, size_t cap)
{
        IWICMetadataQueryReader *meta = NULL;
        UINT count = 0;
        GUID format;
        if (FAILED(IWICBitmapDecoder_GetContainerFormat(decoder, &format)) ||
            memcmp(&format, &GUID_ContainerFormatGif, sizeof(format)) != 0) {
                snprintf(err, cap, "文件内容不是 GIF。静态图片请使用「导入图片序列」。");
                return false;
        }
        if (FAILED(IWICBitmapDecoder_GetFrameCount(decoder, &count)) || !count) {
                snprintf(err, cap, "GIF 没有可读取的帧。");
                return false;
        }
        if (count > ANIMTOOLS_MAX_FRAMES) {
                snprintf(err, cap, "GIF 有 %u 帧，最多支持 %d 帧。请截短或拆分后导入。",
                         count, ANIMTOOLS_MAX_FRAMES);
                return false;
        }

        IWICBitmapDecoder_GetMetadataQueryReader(decoder, &meta);
        UINT width = gif_meta(meta, L"/logscrdesc/Width", 0);
        UINT height = gif_meta(meta, L"/logscrdesc/Height", 0);
        uint32_t background = gif_background(factory, decoder, meta);
        if (meta) IWICMetadataQueryReader_Release(meta);
        if (!set_dimensions(b, width, height, count, err, cap)) return false;

        size_t canvas_bytes = (size_t)width * height * sizeof(uint32_t);
        uint32_t *canvas = malloc(canvas_bytes);
        uint32_t *previous = NULL;
        unsigned duration_sum = 0, timed_frames = 0;
        bool ok = canvas != NULL;
        if (!ok) snprintf(err, cap, "解码 GIF 时内存不足。");

        for (UINT i = 0; ok && i < count; i++) {
                IWICBitmapFrameDecode *frame = NULL;
                IWICMetadataQueryReader *frame_meta = NULL;
                uint32_t *pixels = NULL;
                UINT w = 0, h = 0;
                HRESULT hr = IWICBitmapDecoder_GetFrame(decoder, i, &frame);
                if (SUCCEEDED(hr)) hr = IWICBitmapFrameDecode_GetSize(frame, &w, &h);

                if (SUCCEEDED(hr) && w && h && (uint64_t)w * h <= MAX_FRAME_PIXELS) {
                        IWICBitmapFrameDecode_GetMetadataQueryReader(frame, &frame_meta);
                        hr = copy_pixels(factory, frame, w, h, &pixels);
                } else if (SUCCEEDED(hr)) {
                        hr = WINCODEC_ERR_BADIMAGE;
                }
                UINT x = gif_meta(frame_meta, L"/imgdesc/Left", 0);
                UINT y = gif_meta(frame_meta, L"/imgdesc/Top", 0);
                UINT delay = gif_meta(frame_meta, L"/grctlext/Delay", 0);
                UINT disposal = gif_meta(frame_meta, L"/grctlext/Disposal", 0);
                bool transparent = gif_meta(frame_meta, L"/grctlext/TransparencyFlag", 0);
                if (frame_meta) IWICMetadataQueryReader_Release(frame_meta);
                if (frame) IWICBitmapFrameDecode_Release(frame);
                if (SUCCEEDED(hr) && disposal == 3 && !previous) {
                        previous = malloc(canvas_bytes);
                        if (!previous) hr = E_OUTOFMEMORY;
                }
                if (FAILED(hr)) {
                        snprintf(err, cap, "无法解码 GIF 第 %u 帧（%08lX）。", i + 1, (unsigned long)hr);
                        free(pixels);
                        ok = false;
                        break;
                }

                if (i == 0) {
                        if (transparent) background = 0;
                        for (size_t k = 0; k < (size_t)width * height; k++) canvas[k] = background;
                }
                if (delay) {
                        duration_sum += delay * 10;
                        timed_frames++;
                }

                if (disposal == 3) memcpy(previous, canvas, canvas_bytes);
                UINT draw_w = x >= width ? 0 : (w > width - x ? width - x : w);
                UINT draw_h = y >= height ? 0 : (h > height - y ? height - y : h);
                for (UINT row = 0; row < draw_h; row++) {
                        for (UINT col = 0; col < draw_w; col++) {
                                uint32_t px = pixels[(size_t)row * w + col];
                                if (px >> 24) canvas[(size_t)(row + y) * width + x + col] = px;
                        }
                }
                free(pixels);
                ok = save_frame(b, i, canvas, err, cap);

                if (disposal == 2) {
                        uint32_t fill = transparent ? 0 : background;
                        for (UINT row = 0; row < draw_h; row++) {
                                for (UINT col = 0; col < draw_w; col++) {
                                        canvas[(size_t)(row + y) * width + x + col] = fill;
                                }
                        }
                } else if (disposal == 3) {
                        memcpy(canvas, previous, canvas_bytes);
                }
        }
        free(previous);
        free(canvas);
        unsigned interval = timed_frames ? (duration_sum + timed_frames / 2) / timed_frames : 100;
        b->t = interval > 60000 ? 60000 : (int)interval;
        return ok;
}

static bool decode_sprite_frame(IWICImagingFactory *factory, IWICBitmapDecoder *decoder,
                                const wchar_t *path, anim_build_t *b, int count, int index,
                                char *err, size_t cap)
{
        IWICBitmapFrameDecode *frame = NULL;
        uint32_t *pixels = NULL;
        UINT w, h;
        GUID format;

        if (SUCCEEDED(IWICBitmapDecoder_GetContainerFormat(decoder, &format)) &&
            memcmp(&format, &GUID_ContainerFormatGif, sizeof(format)) == 0) {
                snprintf(err, cap, "GIF 请使用「导入 GIF」自动拆帧。");
                return false;
        }

        char name[MAX_PATH * 3];
        file_name_utf8(path, name, sizeof(name));
        HRESULT hr = IWICBitmapDecoder_GetFrame(decoder, 0, &frame);
        if (SUCCEEDED(hr)) hr = IWICBitmapFrameDecode_GetSize(frame, &w, &h);
        bool ok = false;
        if (FAILED(hr)) {
                snprintf(err, cap, "无法读取图片帧 %s（%08lX）。", name, (unsigned long)hr);
        } else if (index == 0 ? set_dimensions(b, w, h, count, err, cap)
                              : w == (UINT)b->w && h == (UINT)b->h) {
                hr = copy_pixels(factory, frame, w, h, &pixels);
                if (SUCCEEDED(hr)) ok = save_frame(b, index, pixels, err, cap);
                else snprintf(err, cap, "无法解码 %s（%08lX）。", name, (unsigned long)hr);
        } else if (index != 0) {
                snprintf(err, cap, "%s 为 %u×%u，序列要求每帧为 %d×%d。",
                         name, w, h, b->w, b->h);
        }
        free(pixels);
        if (frame) IWICBitmapFrameDecode_Release(frame);
        return ok;
}

static bool import_frames(anim_build_t *b, const wchar_t *gif, const sprite_cand_t *sprites,
                          int count, char *err, size_t cap)
{
        if (!prepare_work(b, err, cap)) return false;
        IWICImagingFactory *factory = NULL;
        HRESULT com = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
        HRESULT hr = FAILED(com) && com != RPC_E_CHANGED_MODE ? com :
                     CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER,
                                      &IID_IWICImagingFactory, (void **)&factory);
        bool ok = SUCCEEDED(hr);
        if (!ok) {
                snprintf(err, cap, "无法初始化 Windows 图片解码器（%08lX）。", (unsigned long)hr);
        }
        for (int i = 0; ok && i < count; i++) {
                const wchar_t *path = gif ? gif : sprites[i].path;
                IWICBitmapDecoder *decoder = NULL;
                ok = open_bitmap(factory, path, &decoder, err, cap);
                if (!ok) break;
                ok = gif ? decode_gif(factory, decoder, b, err, cap)
                         : decode_sprite_frame(factory, decoder, path, b, count, i, err, cap);
                IWICBitmapDecoder_Release(decoder);
        }

        if (factory) IWICImagingFactory_Release(factory);
        if (SUCCEEDED(com)) CoUninitialize();
        if (!ok) animtools_discard_build(b);
        return ok;
}

bool animtools_select_gif(anim_build_t *b, char *err, size_t cap)
{
        wchar_t src[MAX_PATH];
        err[0] = '\0';
        if (!open_dialog(L"GIF (*.gif)\0*.gif\0所有文件\0*.*\0",
                         src, MAX_PATH, err, cap)) return false;

        animtools_sanitize_name(src, b->name, sizeof(b->name));
        return import_frames(b, src, NULL, 1, err, cap);
}

bool animtools_select_sprite(anim_build_t *b, int interval, char *err, size_t cap)
{
        wchar_t src[MAX_PATH], base[MAX_PATH], ext[32];
        long num;
        err[0] = '\0';
        if (!open_dialog(L"图片 (PNG, JPEG, BMP, WebP, TIFF)\0*.png;*.jpg;*.jpeg;*.bmp;*.webp;*.tif;*.tiff\0所有文件\0*.*\0",
                         src, MAX_PATH, err, cap)) return false;

        sprite_cand_t *cand = malloc(sizeof(*cand) * ANIMTOOLS_MAX_FRAMES);
        if (!cand) {
                snprintf(err, cap, "索引图片序列时内存不足。");
                return false;
        }
        int count = collect_sprite_frames(src, cand, ANIMTOOLS_MAX_FRAMES);
        bool ok = false;
        if (count == -1) {
                snprintf(err, cap, "图片序列超过 %d 帧，请拆分后导入。", ANIMTOOLS_MAX_FRAMES);
        } else if (count <= 0) {
                snprintf(err, cap, "无法索引图片序列，请检查文件路径。");
        } else {
                split_numbered_name(cand[0].name, base, MAX_PATH, ext, 32, &num);
                size_t len = wcslen(base);
                while (len && (base[len - 1] == L'_' || base[len - 1] == L'-')) {
                        base[--len] = L'\0';
                }
                animtools_sanitize_name(len ? base : cand[0].name, b->name, sizeof(b->name));
                b->t = interval >= 5 && interval <= 60000 ? interval : 100;
                ok = import_frames(b, NULL, cand, count, err, cap);
        }
        free(cand);
        return ok;
}

static unsigned char *read_frame(const wchar_t *esp, int *width, int *height,
                                 int *stride, int *big_endian, char *err, size_t cap)
{
        FILE *fp;
        unsigned char hdr[32], *data;
        int fmt, endian, w, h, bpp;
        uint32_t size;

        char name[MAX_PATH * 3];
        file_name_utf8(esp, name, sizeof(name));
        fp = _wfopen(esp, L"rb");
        if (fp == NULL) {
                snprintf(err, cap, "无法打开 %s", name);
                return NULL;
        }
        if (fread(hdr, 1, 32, fp) != 32 || memcmp(hdr, "ESPI", 4) != 0 ||
            hdr[4] != 1) {
                fclose(fp);
                snprintf(err, cap, "不是有效的 .espimg：%s", name);
                return NULL;
        }
        fmt = hdr[5];
        endian = hdr[6];
        w = hdr[8] | (hdr[9] << 8);
        h = hdr[10] | (hdr[11] << 8);
        size = (uint32_t)hdr[12] | ((uint32_t)hdr[13] << 8) |
               ((uint32_t)hdr[14] << 16) | ((uint32_t)hdr[15] << 24);
        bpp = fmt == 1 ? 3 : 2;
        if (!w || !h || w > MAX_FRAME_SIDE || h > MAX_FRAME_SIDE ||
            (fmt != 0 && fmt != 1) || endian > 1 ||
            size != (uint32_t)((size_t)w * h * bpp)) {
                fclose(fp);
                snprintf(err, cap, ".espimg 尺寸/数据无效：%s", name);
                return NULL;
        }
        data = (unsigned char *)malloc(size);
        if (data == NULL) {
                fclose(fp);
                snprintf(err, cap, "内存不足。");
                return NULL;
        }
        if (fread(data, 1, size, fp) != size) {
                free(data);
                fclose(fp);
                snprintf(err, cap, "读取 .espimg 像素失败：%s", name);
                return NULL;
        }
        fclose(fp);
        *width = w;
        *height = h;
        *stride = bpp;
        *big_endian = endian;
        return data;
}

bool animtools_reframe(const anim_build_t *source, anim_build_t *result,
                       int x, int y, int zoom, int width, int height,
                       char *err, size_t cap)
{
        if (width < 1 || width > 240 || height < 1 || height > 240 ||
            zoom < 1 || zoom > 400 || x < -8192 || x > 8192 || y < -8192 || y > 8192) {
                snprintf(err, cap, "画幅或缩放超出范围。");
                return false;
        }

        *result = *source;
        result->w = width;
        result->h = height;
        if (!prepare_work(result, err, cap)) return false;

        uint32_t *pixels = calloc((size_t)width * height, sizeof(*pixels));
        if (!pixels) snprintf(err, cap, "编辑动画时内存不足。");
        bool ok = pixels != NULL;
        int scaled_w = (source->w * zoom + 50) / 100;
        int scaled_h = (source->h * zoom + 50) / 100;
        if (scaled_w < 1) scaled_w = 1;
        if (scaled_h < 1) scaled_h = 1;
        for (int i = 0; ok && i < source->frames; ++i) {
                wchar_t path[MAX_PATH];
                int w, h, stride, big_endian;
                if (swprintf(path, MAX_PATH, L"%ls\\input_%d.espimg", source->esp_dir, i) < 0) {
                        snprintf(err, cap, "动画源路径过长。");
                        ok = false;
                        break;
                }
                unsigned char *data = read_frame(path, &w, &h, &stride, &big_endian, err, cap);
                if (!data) {
                        ok = false;
                        break;
                }
                memset(pixels, 0, (size_t)width * height * sizeof(*pixels));
                for (int dy = 0; dy < height; ++dy) {
                        int v = dy - y;
                        if (v < 0 || v >= scaled_h) continue;
                        for (int dx = 0; dx < width; ++dx) {
                                int u = dx - x;
                                if (u < 0 || u >= scaled_w) continue;
                                const unsigned char *p = data +
                                    ((size_t)(v * h / scaled_h) * w + u * w / scaled_w) * stride;
                                uint16_t rgb = big_endian ? (uint16_t)(p[0] << 8 | p[1]) :
                                                          (uint16_t)(p[1] << 8 | p[0]);
                                uint32_t alpha = stride == 3 ? p[2] : 255u;
                                pixels[(size_t)dy * width + dx] =
                                    (alpha << 24) | ((uint32_t)(rgb & 0xf800) << 8) |
                                    ((uint32_t)(rgb & 0x07e0) << 5) | ((uint32_t)(rgb & 0x001f) << 3);
                        }
                }
                free(data);
                ok = save_frame(result, (unsigned)i, pixels, err, cap);
        }
        free(pixels);
        if (!ok) animtools_discard_build(result);
        return ok;
}

bool animtools_esp_to_bmp_mirror(const wchar_t *esp, const wchar_t *bmp,
                                 int mirror, char *err, size_t cap)
{
        int endian, w, h, bpp;
        unsigned char *data = read_frame(esp, &w, &h, &bpp, &endian, err, cap);
        if (!data) return false;
        FILE *fp;
        int row_size, image_size, file_size;
        unsigned char hdr54[54];
        unsigned char *row;
        int y, x;

        row_size = (w * 3 + 3) & ~3;
        image_size = row_size * h;
        file_size = 54 + image_size;
        memset(hdr54, 0, sizeof(hdr54));
        hdr54[0] = 'B';
        hdr54[1] = 'M';
        hdr54[2] = (unsigned char)(file_size);
        hdr54[3] = (unsigned char)(file_size >> 8);
        hdr54[4] = (unsigned char)(file_size >> 16);
        hdr54[5] = (unsigned char)(file_size >> 24);
        hdr54[10] = 54;
        hdr54[14] = 40;
        hdr54[18] = (unsigned char)(w);
        hdr54[19] = (unsigned char)(w >> 8);
        hdr54[20] = (unsigned char)(w >> 16);
        hdr54[21] = (unsigned char)(w >> 24);
        hdr54[22] = (unsigned char)(h);
        hdr54[23] = (unsigned char)(h >> 8);
        hdr54[24] = (unsigned char)(h >> 16);
        hdr54[25] = (unsigned char)(h >> 24);
        hdr54[26] = 1;
        hdr54[28] = 24;
        hdr54[34] = (unsigned char)(image_size);
        hdr54[35] = (unsigned char)(image_size >> 8);
        hdr54[36] = (unsigned char)(image_size >> 16);
        hdr54[37] = (unsigned char)(image_size >> 24);

        fp = _wfopen(bmp, L"wb");
        if (fp == NULL) {
                free(data);
                snprintf(err, cap, "无法写入动画预览 BMP。");
                return false;
        }
        bool ok = fwrite(hdr54, 1, sizeof(hdr54), fp) == sizeof(hdr54);
        row = (unsigned char *)malloc((size_t)row_size);
        if (row == NULL) {
                free(data);
                fclose(fp);
                snprintf(err, cap, "内存不足。");
                return false;
        }
        for (y = h - 1; ok && y >= 0; y--) {
                memset(row, 0, (size_t)row_size);
                for (x = 0; x < w; x++) {
                        int sx = (mirror & 1) ? w - 1 - x : x;
                        int sy = (mirror & 2) ? h - 1 - y : y;
                        const unsigned char *p = data +
                            ((size_t)sy * w + sx) * bpp;
                        uint16_t v;
                        int r, g, b, a = 255;

                        if (endian) {
                                v = (uint16_t)((p[0] << 8) | p[1]);
                        } else {
                                v = (uint16_t)((p[1] << 8) | p[0]);
                        }
                        r = (v >> 11) & 31;
                        g = (v >> 5) & 63;
                        b = v & 31;
                        r = r * 255 / 31;
                        g = g * 255 / 63;
                        b = b * 255 / 31;
                        if (bpp == 3) {
                                a = p[2];
                                r = r * a / 255;
                                g = g * a / 255;
                                b = b * a / 255;
                        }
                        row[x * 3 + 0] = (unsigned char)b;
                        row[x * 3 + 1] = (unsigned char)g;
                        row[x * 3 + 2] = (unsigned char)r;
                }
                ok = fwrite(row, 1, (size_t)row_size, fp) == (size_t)row_size;
        }
        free(row);
        free(data);
        if (fclose(fp) != 0) ok = false;
        if (!ok) {
                DeleteFileW(bmp);
                snprintf(err, cap, "无法写入动画预览，请检查磁盘空间和目录权限。");
        }
        return ok;
}

bool animtools_esp_to_bmp(const wchar_t *esp, const wchar_t *bmp,
                          char *err, size_t cap)
{
        return animtools_esp_to_bmp_mirror(esp, bmp, 0, err, cap);
}

int animtools_build_bmps(const anim_build_t *b,
                         wchar_t paths[][MAX_PATH], int max,
                         char *err, size_t cap)
{
        int i;
        int made = 0;
        for (i = 0; i < b->frames && i < max; i++) {
                wchar_t esp[MAX_PATH];
                wchar_t bmp[MAX_PATH];

                if (swprintf(esp, MAX_PATH, L"%ls\\input_%d.espimg", b->esp_dir, i) < 0 ||
                    swprintf(bmp, MAX_PATH, L"%ls\\preview_%d.bmp", b->esp_dir, i) < 0) {
                        snprintf(err, cap, "预览文件路径过长。");
                        return made;
                }
                if (!animtools_esp_to_bmp(esp, bmp, err, cap)) {
                        return made;
                }
                wcsncpy(paths[i], bmp, MAX_PATH - 1);
                paths[i][MAX_PATH - 1] = L'\0';
                made++;
        }
        return made;
}

bool animtools_export(const anim_build_t *b, const wchar_t *sdcard,
                      const wchar_t *final_name, char *err, size_t cap)
{
        wchar_t anim_root[MAX_PATH];
        wchar_t target[MAX_PATH];
        int i;

        path_join(anim_root, MAX_PATH, sdcard, L"anim");
        ensure_dir(anim_root);
        path_join(target, MAX_PATH, anim_root, final_name);
        if (!CreateDirectoryW(target, NULL)) {
                if (GetLastError() == ERROR_ALREADY_EXISTS) {
                        snprintf(err, cap, "已有同名动画目录，请更换标签。");
                } else {
                        snprintf(err, cap, "无法创建 %ls", target);
                }
                return false;
        }
        for (i = 0; i < b->frames; i++) {
                wchar_t src[MAX_PATH];
                wchar_t dst[MAX_PATH];

                swprintf(src, MAX_PATH, L"%ls\\input_%d.espimg",
                         b->esp_dir, i);
                swprintf(dst, MAX_PATH, L"%ls\\%ls_%d.espimg", target,
                         final_name, i);
                if (!CopyFileW(src, dst, FALSE)) {
                        delete_tree(target);
                        snprintf(err, cap, "复制帧失败：%ls", dst);
                        return false;
                }
        }
        snprintf(err, cap, "已导出 %d 帧到 %ls", b->frames, target);
        return true;
}

void animtools_discard_export(const wchar_t *sdcard, const wchar_t *name)
{
        wchar_t anim_root[MAX_PATH], target[MAX_PATH];
        path_join(anim_root, MAX_PATH, sdcard, L"anim");
        path_join(target, MAX_PATH, anim_root, name);
        delete_tree(target);
}
