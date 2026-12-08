/*
 * app/animtools.c -- GIF / 精灵切片 → PNG → .espimg
 *
 * 转换复用仓库 utils 下的 Python 工具（Pillow，项目 .venv）：
 *   gif2img.py    GIF → 逐帧 PNG + w/h/t txt
 *   sprite2img.py 精灵图 → 逐帧 PNG + w/h/t txt
 *   img2esp.py    PNG → .espimg
 * 临时文件放在 <exe>\preview，预览 BMP 也由本模块生成。
 */
#include "animtools.h"

#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <wctype.h>

#include "winframe.h"

static wchar_t g_exe_dir[MAX_PATH];
static wchar_t g_repo[MAX_PATH];
static wchar_t g_python[MAX_PATH];
static wchar_t g_gif2img[MAX_PATH];
static wchar_t g_img2esp[MAX_PATH];
static wchar_t g_preview[MAX_PATH];
static wchar_t g_work[MAX_PATH];
static wchar_t g_ini_path[MAX_PATH];
static wchar_t g_last_dir[MAX_PATH];
static unsigned g_seq;
static bool g_python_ok;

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

static int count_ext(const wchar_t *dir, const wchar_t *ext)
{
        wchar_t pattern[MAX_PATH];
        WIN32_FIND_DATAW fd;
        HANDLE h;
        int n = 0;

        swprintf(pattern, MAX_PATH, L"%ls\\*%ls", dir, ext);
        h = FindFirstFileW(pattern, &fd);
        if (h == INVALID_HANDLE_VALUE) {
                return 0;
        }
        do {
                if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
                        n++;
                }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
        return n;
}

static bool find_txt(const wchar_t *dir, wchar_t *out, size_t cap)
{
        wchar_t pattern[MAX_PATH];
        WIN32_FIND_DATAW fd;
        HANDLE h;

        swprintf(pattern, MAX_PATH, L"%ls\\w*.txt", dir);
        h = FindFirstFileW(pattern, &fd);
        if (h == INVALID_HANDLE_VALUE) {
                return false;
        }
        swprintf(out, cap, L"%ls\\%ls", dir, fd.cFileName);
        FindClose(h);
        return true;
}

static bool read_txt_ints(const wchar_t *path, int *w, int *h, int *t)
{
        FILE *fp = _wfopen(path, L"rb");
        char line[128];

        *w = *h = *t = 0;
        if (fp == NULL) {
                return false;
        }
        while (fgets(line, sizeof(line), fp) != NULL) {
                if (strncmp(line, "w=", 2) == 0) {
                        *w = atoi(line + 2);
                } else if (strncmp(line, "h=", 2) == 0) {
                        *h = atoi(line + 2);
                } else if (strncmp(line, "t=", 2) == 0) {
                        *t = atoi(line + 2);
                }
        }
        fclose(fp);
        return *w > 0 && *h > 0;
}

static void append_arg(wchar_t *buf, size_t cap, const wchar_t *arg)
{
        size_t len = wcslen(buf);
        swprintf(buf + len, cap - len, L" \"%ls\"", arg);
}

static void append_arg_n(wchar_t *buf, size_t cap, const wchar_t *arg)
{
        size_t len = wcslen(buf);
        swprintf(buf + len, cap - len, L" %ls", arg);
}

static void read_log_tail(const wchar_t *log, char *err, size_t cap)
{
        FILE *fp = _wfopen(log, L"rb");
        char buf[512];
        long size;
        size_t n;

        if (fp == NULL) {
                return;
        }
        fseek(fp, 0, SEEK_END);
        size = ftell(fp);
        if (size > 400) {
                fseek(fp, size - 400, SEEK_SET);
        } else {
                fseek(fp, 0, SEEK_SET);
        }
        n = fread(buf, 1, sizeof(buf) - 1, fp);
        fclose(fp);
        buf[n] = '\0';
        if (n > 0) {
                snprintf(err, cap, "%s", buf);
        }
}

static bool run_python(const wchar_t *script, const wchar_t *args,
                       char *err, size_t cap)
{
        wchar_t cmd[4096];
        wchar_t log[MAX_PATH];
        SECURITY_ATTRIBUTES sa;
        HANDLE hlog, hnull;
        STARTUPINFOW si;
        PROCESS_INFORMATION pi;
        DWORD code = 1;
        BOOL ok;

        swprintf(cmd, 4096, L"\"%ls\" \"%ls\"%ls -q", g_python, script, args);
        path_join(log, MAX_PATH, g_work, L"py.log");
        sa.nLength = sizeof(sa);
        sa.lpSecurityDescriptor = NULL;
        sa.bInheritHandle = TRUE;
        hlog = CreateFileW(log, GENERIC_WRITE | GENERIC_READ,
                           FILE_SHARE_READ, &sa, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, NULL);
        hnull = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ, &sa,
                            OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        memset(&si, 0, sizeof(si));
        si.cb = sizeof(si);
        si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
        si.wShowWindow = SW_HIDE;
        si.hStdOutput = hlog;
        si.hStdError = hlog;
        si.hStdInput = hnull;
        memset(&pi, 0, sizeof(pi));

        ok = CreateProcessW(NULL, cmd, NULL, NULL, TRUE, CREATE_NO_WINDOW,
                            NULL, NULL, &si, &pi);
        if (!ok) {
                snprintf(err, cap, "无法启动 Python（错误 %lu）。",
                         (unsigned long)GetLastError());
        } else {
                WaitForSingleObject(pi.hProcess, INFINITE);
                GetExitCodeProcess(pi.hProcess, &code);
                CloseHandle(pi.hProcess);
                CloseHandle(pi.hThread);
        }
        if (hlog != INVALID_HANDLE_VALUE) {
                CloseHandle(hlog);
        }
        if (hnull != INVALID_HANDLE_VALUE) {
                CloseHandle(hnull);
        }
        if (!ok) {
                return false;
        }
        if (code != 0) {
                err[0] = '\0';
                read_log_tail(log, err, cap);
                if (err[0] == '\0') {
                        snprintf(err, cap, "转换脚本退出码 %lu。",
                                 (unsigned long)code);
                }
                return false;
        }
        return true;
}

static bool open_dialog(const wchar_t *filter, wchar_t *out, size_t cap)
{
        OPENFILENAMEW ofn;

        memset(&ofn, 0, sizeof(ofn));
        out[0] = L'\0';
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner = app_window_hwnd();
        ofn.lpstrFilter = filter;
        ofn.lpstrFile = out;
        ofn.nMaxFile = (DWORD)cap;
        ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
        if (g_last_dir[0] != L'\0') {
                ofn.lpstrInitialDir = g_last_dir;
        }
        if (GetOpenFileNameW(&ofn) != TRUE) {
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

static void prepare_work(void)
{
        wchar_t p[MAX_PATH];

        delete_tree(g_work);
        ensure_dir(g_preview);
        ensure_dir(g_work);
        path_join(p, MAX_PATH, g_work, L"in");
        ensure_dir(p);
        path_join(p, MAX_PATH, g_work, L"png");
        ensure_dir(p);
        path_join(p, MAX_PATH, g_work, L"esp");
        ensure_dir(p);
}

static void fill_result(anim_build_t *b, const wchar_t *esp, int frames,
                        int w, int h, int t)
{
        wcsncpy(b->esp_dir, esp, MAX_PATH - 1);
        b->esp_dir[MAX_PATH - 1] = L'\0';
        b->frames = frames;
        b->w = w;
        b->h = h;
        b->t = t;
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

static void find_project_dir(const wchar_t *exe_dir)
{
        wchar_t dir[MAX_PATH];
        wchar_t script[MAX_PATH];
        wchar_t *separator;

        swprintf(dir, MAX_PATH, L"%ls", exe_dir);
        do {
                if (swprintf(script, MAX_PATH, L"%ls\\utils\\img2esp.py", dir) >= 0 &&
                    GetFileAttributesW(script) != INVALID_FILE_ATTRIBUTES) {
                        swprintf(g_repo, MAX_PATH, L"%ls", dir);
                        return;
                }
                separator = wcsrchr(dir, L'\\');
                if (separator) {
                        *separator = L'\0';
                }
        } while (separator && wcslen(dir) > 2);
        swprintf(g_repo, MAX_PATH, L"%ls", exe_dir);
}

bool animtools_init(const wchar_t *exe_dir, char *err, size_t cap)
{
        wchar_t p[MAX_PATH];

        wcsncpy(g_exe_dir, exe_dir, MAX_PATH - 1);
        g_exe_dir[MAX_PATH - 1] = L'\0';

        find_project_dir(exe_dir);
        swprintf(g_python, MAX_PATH, L"%ls\\.venv\\Scripts\\python.exe",
                 g_repo);
        swprintf(g_gif2img, MAX_PATH, L"%ls\\utils\\gif2img.py", g_repo);
        swprintf(g_img2esp, MAX_PATH, L"%ls\\utils\\img2esp.py", g_repo);
        swprintf(g_preview, MAX_PATH, L"%ls\\preview", g_exe_dir);
        swprintf(g_work, MAX_PATH, L"%ls\\work", g_preview);
        swprintf(g_ini_path, MAX_PATH, L"%ls\\pcassistant.ini", g_exe_dir);

        /* 上次选择的目录（持久化），没有则用项目的 GIF 目录 */
        GetPrivateProfileStringW(L"paths", L"last_dir", L"", g_last_dir,
                                 MAX_PATH, g_ini_path);
        if (g_last_dir[0] == L'\0' ||
            GetFileAttributesW(g_last_dir) == INVALID_FILE_ATTRIBUTES) {
                wchar_t def[MAX_PATH];
                swprintf(def, MAX_PATH, L"%ls\\anim_prj\\Neco_Arc\\gif",
                         g_repo);
                if (GetFileAttributesW(def) != INVALID_FILE_ATTRIBUTES) {
                        wcsncpy(g_last_dir, def, MAX_PATH - 1);
                } else {
                        wcsncpy(g_last_dir, g_exe_dir, MAX_PATH - 1);
                }
                g_last_dir[MAX_PATH - 1] = L'\0';
        }

        delete_tree(g_preview);
        if (!ensure_dir(g_preview)) {
                snprintf(err, cap, "无法创建 preview 目录。");
                return false;
        }
        p[0] = L'\0';
        (void)p;
        g_python_ok = GetFileAttributesW(g_python) != INVALID_FILE_ATTRIBUTES;
        if (!g_python_ok && err != NULL && cap > 0) {
                snprintf(err, cap,
                         "未找到 Python：%ls\n动画制作需项目 .venv 与 utils 目录。",
                         g_python);
        }
        return true;
}

void animtools_shutdown(void)
{
        delete_tree(g_preview);
}

bool animtools_select_gif(anim_build_t *b, char *err, size_t cap)
{
        wchar_t src[MAX_PATH];
        wchar_t dst[MAX_PATH];
        wchar_t png[MAX_PATH];
        wchar_t esp[MAX_PATH];
        wchar_t in[MAX_PATH];
        wchar_t txt[MAX_PATH];
        wchar_t args[2048];
        int w = 0, h = 0, t = 0;
        int frames;

        if (!g_python_ok) {
                snprintf(err, cap, "未找到项目 .venv Python，无法转换 GIF。");
                return false;
        }
        if (!open_dialog(L"GIF (*.gif)\0*.gif\0All files (*.*)\0*.*\0\0",
                         src, MAX_PATH)) {
                snprintf(err, cap, "已取消。");
                return false;
        }
        animtools_sanitize_name(src, b->name, sizeof(b->name));
        prepare_work();

        path_join(in, MAX_PATH, g_work, L"in");
        path_join(dst, MAX_PATH, in, L"input.gif");
        if (!CopyFileW(src, dst, FALSE)) {
                snprintf(err, cap, "复制 GIF 失败（%lu）。",
                         (unsigned long)GetLastError());
                return false;
        }
        path_join(png, MAX_PATH, g_work, L"png");
        path_join(esp, MAX_PATH, g_work, L"esp");

        args[0] = L'\0';
        append_arg(args, sizeof(args), in);
        append_arg(args, sizeof(args), png);
        if (!run_python(g_gif2img, args, err, cap)) {
                return false;
        }
        args[0] = L'\0';
        {
                wchar_t gif_dir[MAX_PATH];
                path_join(gif_dir, MAX_PATH, png, L"input");
                append_arg(args, sizeof(args), gif_dir);
        }
        append_arg(args, sizeof(args), esp);
        if (!run_python(g_img2esp, args, err, cap)) {
                return false;
        }
        {
                wchar_t gif_dir[MAX_PATH];
                path_join(gif_dir, MAX_PATH, png, L"input");
                if (!find_txt(gif_dir, txt, MAX_PATH) ||
                    !read_txt_ints(txt, &w, &h, &t)) {
                        snprintf(err, cap, "未找到 GIF 帧参数 txt。");
                        return false;
                }
        }
        frames = count_ext(esp, L".espimg");
        if (frames <= 0) {
                snprintf(err, cap, "未生成 .espimg 帧。");
                return false;
        }
        fill_result(b, esp, frames, w, h, t > 0 ? t : 100);
        return true;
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
        swprintf(pattern, MAX_PATH, L"%ls\\%ls*%ls", dir, prefix, ext);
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
                        break;
                }
                swprintf(out[count].path, MAX_PATH, L"%ls\\%ls", dir, cand);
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

bool animtools_select_sprite(anim_build_t *b, int interval,
                             char *err, size_t cap)
{
        wchar_t src[MAX_PATH];
        wchar_t dst[MAX_PATH];
        wchar_t png[MAX_PATH];
        wchar_t esp[MAX_PATH];
        wchar_t in[MAX_PATH];
        wchar_t first[MAX_PATH];
        wchar_t base[MAX_PATH];
        wchar_t args[2048];
        sprite_cand_t *cand;
        int count, i;
        int w = 0, h = 0;
        int frames;
        size_t bl;

        if (!g_python_ok) {
                snprintf(err, cap, "未找到项目 .venv Python，无法转换图片。");
                return false;
        }
        if (!open_dialog(
                L"图片 (*.png;*.bmp;*.jpg;*.jpeg;*.webp)\0*.png;*.bmp;*.jpg;*.jpeg;*.webp\0All files (*.*)\0*.*\0\0",
                src, MAX_PATH)) {
                snprintf(err, cap, "已取消。");
                return false;
        }
        cand = (sprite_cand_t *)malloc(sizeof(*cand) * ANIMTOOLS_MAX_FRAMES);
        if (cand == NULL) {
                snprintf(err, cap, "内存不足。");
                return false;
        }
        count = collect_sprite_frames(src, cand, ANIMTOOLS_MAX_FRAMES);
        if (count <= 0) {
                free(cand);
                snprintf(err, cap, "未找到同名数字后缀图片。");
                return false;
        }

        /* 动画名取去掉数字后缀的前缀（neco_dance_1 -> neco_dance）。 */
        {
                wchar_t e2[32];
                long n2;

                split_numbered_name(cand[0].name, base, MAX_PATH, e2, 32, &n2);
        }
        if (base[0] == L'\0') {
                wcsncpy(base, cand[0].name, MAX_PATH - 1);
                base[MAX_PATH - 1] = L'\0';
        }
        bl = wcslen(base);
        while (bl > 0 && (base[bl - 1] == L'_' || base[bl - 1] == L'-')) {
                base[--bl] = L'\0';
        }
        animtools_sanitize_name(base, b->name, sizeof(b->name));

        prepare_work();
        path_join(in, MAX_PATH, g_work, L"png");
        ensure_dir(in);
        path_join(png, MAX_PATH, in, L"input");
        ensure_dir(png);
        path_join(esp, MAX_PATH, g_work, L"esp");

        for (i = 0; i < count; i++) {
                const wchar_t *e = wcsrchr(cand[i].name, L'.');

                if (e == NULL) {
                        e = L".png";
                }
                swprintf(dst, MAX_PATH, L"%ls\\input_%d%ls", png, i, e);
                if (!CopyFileW(cand[i].path, dst, FALSE)) {
                        snprintf(err, cap, "复制图片失败：%ls（%lu）",
                                 cand[i].path, (unsigned long)GetLastError());
                        free(cand);
                        return false;
                }
        }
        free(cand);

        args[0] = L'\0';
        append_arg(args, sizeof(args), png);
        append_arg(args, sizeof(args), esp);
        if (!run_python(g_img2esp, args, err, cap)) {
                return false;
        }
        frames = count_ext(esp, L".espimg");
        if (frames <= 0) {
                snprintf(err, cap, "未生成 .espimg 帧。");
                return false;
        }
        swprintf(first, MAX_PATH, L"%ls\\input_0.espimg", esp);
        if (!animtools_esp_size(first, &w, &h)) {
                snprintf(err, cap, "读取帧尺寸失败。");
                return false;
        }
        fill_result(b, esp, frames, w, h, interval > 0 ? interval : 100);
        return true;
}

bool animtools_esp_to_bmp_mirror(const wchar_t *esp, const wchar_t *bmp,
                                 int mirror, char *err, size_t cap)
{
        FILE *fp;
        unsigned char hdr[32];
        unsigned char *data;
        int fmt, endian, w, h, bpp;
        uint32_t size;
        int row_size, image_size, file_size;
        unsigned char hdr54[54];
        unsigned char *row;
        int y, x;

        fp = _wfopen(esp, L"rb");
        if (fp == NULL) {
                snprintf(err, cap, "无法打开 %ls", esp);
                return false;
        }
        if (fread(hdr, 1, 32, fp) != 32 || memcmp(hdr, "ESPI", 4) != 0 ||
            hdr[4] != 1) {
                fclose(fp);
                snprintf(err, cap, "不是有效的 .espimg：%ls", esp);
                return false;
        }
        fmt = hdr[5];
        endian = hdr[6];
        w = hdr[8] | (hdr[9] << 8);
        h = hdr[10] | (hdr[11] << 8);
        size = (uint32_t)hdr[12] | ((uint32_t)hdr[13] << 8) |
               ((uint32_t)hdr[14] << 16) | ((uint32_t)hdr[15] << 24);
        bpp = fmt == 1 ? 3 : 2;
        if (w <= 0 || h <= 0 || size < (uint32_t)(w * h * bpp)) {
                fclose(fp);
                snprintf(err, cap, ".espimg 尺寸/数据无效：%ls", esp);
                return false;
        }
        data = (unsigned char *)malloc(size);
        if (data == NULL) {
                fclose(fp);
                snprintf(err, cap, "内存不足。");
                return false;
        }
        if (fread(data, 1, size, fp) != size) {
                free(data);
                fclose(fp);
                snprintf(err, cap, "读取 .espimg 像素失败：%ls", esp);
                return false;
        }
        fclose(fp);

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
                snprintf(err, cap, "无法写入 BMP：%ls", bmp);
                return false;
        }
        fwrite(hdr54, 1, 54, fp);
        row = (unsigned char *)malloc((size_t)row_size);
        if (row == NULL) {
                free(data);
                fclose(fp);
                snprintf(err, cap, "内存不足。");
                return false;
        }
        for (y = h - 1; y >= 0; y--) {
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
                        if (fmt == 1) {
                                a = p[2];
                                r = r * a / 255;
                                g = g * a / 255;
                                b = b * a / 255;
                        }
                        row[x * 3 + 0] = (unsigned char)b;
                        row[x * 3 + 1] = (unsigned char)g;
                        row[x * 3 + 2] = (unsigned char)r;
                }
                fwrite(row, 1, (size_t)row_size, fp);
        }
        free(row);
        free(data);
        fclose(fp);
        return true;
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
        unsigned seq = ++g_seq;

        for (i = 0; i < b->frames && i < max; i++) {
                wchar_t esp[MAX_PATH];
                wchar_t bmp[MAX_PATH];

                swprintf(esp, MAX_PATH, L"%ls\\input_%d.espimg",
                         b->esp_dir, i);
                swprintf(bmp, MAX_PATH, L"%ls\\b%u_%d.bmp", g_preview, seq, i);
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
        delete_tree(target);
        if (!ensure_dir(target)) {
                snprintf(err, cap, "无法创建 %ls", target);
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
                        snprintf(err, cap, "复制帧失败：%ls", dst);
                        return false;
                }
        }
        snprintf(err, cap, "已导出 %d 帧到 %ls", b->frames, target);
        return true;
}
