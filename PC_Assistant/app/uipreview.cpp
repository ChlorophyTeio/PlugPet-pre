/*
 * app/uipreview.cpp -- 把 sdcard/ui/xxx.txt 描述型 UI 渲染成 24 位 BMP
 *
 * 支持 [ui] [rect] [label] [image] [bar] [arc] [line] [button]，
 * 逻辑坐标固定 240x240，输出边长 pixel_size（按 DPI 缩放）。
 * 图片 src 指向 .espimg，按 RGB565(+alpha8) 解码后用 GDI+ 合成。
 */
#define NOMINMAX
#include <windows.h>
#include <gdiplus.h>

#include <cctype>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>
#include <vector>

#include "uipreview.h"
#include <cmath>

using namespace Gdiplus;

namespace {

struct Comp {
        std::string kind;
        int x = 0, y = 0, w = 0, h = 0;
        int radius = 0, pad = 0, border_w = 0;
        int opa = 255, bg_opa = 255;
        bool has_bg = false, has_border = false, hidden = false;
        Color bg = Color(255, 0, 0, 0);
        Color border = Color(255, 255, 255, 255);
        Color color = Color(255, 255, 255, 255);
        Color ind = Color(255, 74, 163, 255);
        std::string text, src, align = "left", valign = "top", longmode;
        int font = 14, zoom = 100, rtc = 0;
        int minv = 0, maxv = 100, value = 0;
        int start_angle = 135, end_angle = 45, stroke = 0;
        std::vector<PointF> points;
};

static bool g_gdiplus_ready = false;

static std::string trim_str(const std::string &s)
{
        size_t a = 0, b = s.size();

        while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' ||
                         s[a] == '\n')) {
                a++;
        }
        while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' ||
                         s[b - 1] == '\r' || s[b - 1] == '\n')) {
                b--;
        }
        return s.substr(a, b - a);
}

static std::string lower_str(std::string s)
{
        for (size_t i = 0; i < s.size(); i++) {
                s[i] = (char)tolower((unsigned char)s[i]);
        }
        return s;
}

static std::wstring u8_to_w(const std::string &s)
{
        if (s.empty()) {
                return std::wstring();
        }
        UINT codepage = CP_UTF8;
        const DWORD flags = MB_ERR_INVALID_CHARS;
        int n = MultiByteToWideChar(codepage, flags, s.data(), (int)s.size(), NULL, 0);
        if (n <= 0) {
                codepage = 54936;  // GB18030 for older Chinese UI descriptions.
                n = MultiByteToWideChar(codepage, flags, s.data(), (int)s.size(), NULL, 0);
        }
        if (n <= 0) {
                codepage = 936;
                n = MultiByteToWideChar(codepage, flags, s.data(), (int)s.size(), NULL, 0);
        }
        if (n <= 0) {
                return L"\ufffd";
        }
        std::wstring out((size_t)n, L'\0');
        MultiByteToWideChar(codepage, flags, s.data(), (int)s.size(), &out[0], n);
        return out;
}

static void set_err(char *err, size_t cap, const char *text)
{
        if (err && cap > 0) {
                snprintf(err, cap, "%s", text);
        }
}

static bool parse_color(const std::string &raw, Color *out)
{
        std::string s = trim_str(raw);

        if (s.empty()) {
                return false;
        }
        if (lower_str(s) == "transp" || lower_str(s) == "transparent") {
                *out = Color(0, 0, 0, 0);
                return true;
        }
        if (s[0] == '#') {
                s.erase(0, 1);
        }
        if (s.size() != 6) {
                return false;
        }
        for (size_t i = 0; i < s.size(); i++) {
                if (!isxdigit((unsigned char)s[i])) {
                        return false;
                }
        }
        unsigned long v = strtoul(s.c_str(), NULL, 16);
        *out = Color(255, (BYTE)((v >> 16) & 0xFF), (BYTE)((v >> 8) & 0xFF),
                     (BYTE)(v & 0xFF));
        return true;
}

static int parse_opa(const std::string &raw, int def)
{
        std::string s = lower_str(trim_str(raw));

        if (s == "transp" || s == "transparent") {
                return 0;
        }
        if (s.empty()) {
                return def;
        }
        int v = atoi(s.c_str());
        if (v < 0) {
                v = 0;
        }
        if (v > 255) {
                v = 255;
        }
        return v;
}

static bool parse_points(const std::string &raw, std::vector<PointF> *pts)
{
        size_t pos = 0;

        while (pos < raw.size()) {
                size_t semi = raw.find(';', pos);
                std::string item = raw.substr(
                    pos, semi == std::string::npos ? std::string::npos
                                                   : semi - pos);
                item = trim_str(item);
                if (!item.empty()) {
                        size_t comma = item.find(',');
                        if (comma != std::string::npos) {
                                float px = (float)atof(item.substr(0, comma).c_str());
                                float py = (float)atof(item.substr(comma + 1).c_str());
                                pts->push_back(PointF(px, py));
                        }
                }
                if (semi == std::string::npos) {
                        break;
                }
                pos = semi + 1;
        }
        return !pts->empty();
}

static bool parse_file(const wchar_t *path, std::vector<Comp> *comps,
                       char *err, size_t cap)
{
        FILE *fp = _wfopen(path, L"rb");
        char line[1024];
        Comp *cur = NULL;

        if (fp == NULL) {
                char u8[MAX_PATH * 3];
                WideCharToMultiByte(CP_UTF8, 0, path, -1, u8, sizeof(u8), NULL,
                                    NULL);
                if (err && cap > 0) {
                        snprintf(err, cap, "无法打开 UI 描述文件：%s", u8);
                }
                return false;
        }
        while (fgets(line, sizeof(line), fp) != NULL) {
                std::string s = trim_str(line);

                if (s.empty() || s[0] == '#' || s[0] == ';') {
                        continue;
                }
                if (s.compare(0, 3, "\xef\xbb\xbf") == 0) {
                        s = trim_str(s.substr(3));
                }
                if (s.empty()) continue;
                if (s[0] == '[') {
                        size_t end = s.find(']');
                        if (end == std::string::npos) continue;
                        std::string kind = lower_str(trim_str(s.substr(1, end - 1)));
                        if (kind != "ui" && kind != "rect" && kind != "label" &&
                            kind != "image" && kind != "bar" && kind != "arc" &&
                            kind != "line" && kind != "button") continue;
                        comps->push_back(Comp());
                        cur = &comps->back();
                        cur->kind = kind;
                        continue;
                }
                if (cur == NULL) {
                        continue;
                }
                size_t eq = s.find('=');
                if (eq == std::string::npos) {
                        continue;
                }
                std::string key = lower_str(trim_str(s.substr(0, eq)));
                std::string val = trim_str(s.substr(eq + 1));
                if (val.size() >= 2 && (val.front() == '"' || val.front() == '\'') &&
                    val.front() == val.back()) {
                        val = val.substr(1, val.size() - 2);
                }

                if (key == "x") {
                        cur->x = atoi(val.c_str());
                } else if (key == "y") {
                        cur->y = atoi(val.c_str());
                } else if (key == "w") {
                        cur->w = atoi(val.c_str());
                } else if (key == "h") {
                        cur->h = atoi(val.c_str());
                } else if (key == "radius") {
                        cur->radius = atoi(val.c_str());
                } else if (key == "pad") {
                        cur->pad = atoi(val.c_str());
                } else if (key == "border_w") {
                        cur->border_w = atoi(val.c_str());
                } else if (key == "opa") {
                        cur->opa = parse_opa(val, 255);
                } else if (key == "bg_opa") {
                        cur->bg_opa = parse_opa(val, 255);
                } else if (key == "hidden") {
                        cur->hidden = atoi(val.c_str()) != 0;
                } else if (key == "bg") {
                        cur->has_bg = parse_color(val, &cur->bg);
                } else if (key == "border") {
                        cur->has_border = parse_color(val, &cur->border);
                } else if (key == "color") {
                        parse_color(val, &cur->color);
                } else if (key == "ind") {
                        parse_color(val, &cur->ind);
                } else if (key == "text") {
                        cur->text = val;
                } else if (key == "src") {
                        cur->src = val;
                } else if (key == "align") {
                        cur->align = lower_str(val);
                } else if (key == "valign") {
                        cur->valign = lower_str(val);
                } else if (key == "long") {
                        cur->longmode = lower_str(val);
                } else if (key == "font") {
                        cur->font = atoi(val.c_str());
                } else if (key == "zoom") {
                        cur->zoom = atoi(val.c_str());
                } else if (key == "rtc") {
                        cur->rtc = atoi(val.c_str());
                } else if (key == "min") {
                        cur->minv = (int)strtol(val.c_str(), NULL, 0);
                } else if (key == "max") {
                        cur->maxv = (int)strtol(val.c_str(), NULL, 0);
                } else if (key == "value") {
                        cur->value = (int)strtol(val.c_str(), NULL, 0);
                } else if (key == "start_angle" || key == "bg_start_angle") {
                        cur->start_angle = (int)strtol(val.c_str(), NULL, 0);
                } else if (key == "end_angle" || key == "bg_end_angle") {
                        cur->end_angle = (int)strtol(val.c_str(), NULL, 0);
                } else if (key == "width") {
                        cur->stroke = atoi(val.c_str());
                } else if (key == "rounded") {
                        /* 折线圆角，本实现固定用圆头，无需额外字段 */
                } else if (key == "points") {
                        parse_points(val, &cur->points);
                }
        }
        fclose(fp);
        return true;
}

static void add_round_rect(GraphicsPath *p, RectF r, float rad)
{
        if (r.Width <= 0 || r.Height <= 0) {
                return;
        }
        if (rad <= 0.5f) {
                p->AddRectangle(r);
                return;
        }
        float d = rad * 2.0f;
        if (d > r.Width) {
                d = r.Width;
        }
        if (d > r.Height) {
                d = r.Height;
        }
        p->AddArc(r.X, r.Y, d, d, 180.0f, 90.0f);
        p->AddArc(r.X + r.Width - d, r.Y, d, d, 270.0f, 90.0f);
        p->AddArc(r.X + r.Width - d, r.Y + r.Height - d, d, d, 0.0f, 90.0f);
        p->AddArc(r.X, r.Y + r.Height - d, d, d, 90.0f, 90.0f);
        p->CloseFigure();
}

static void fill_round(Graphics *g, RectF r, float rad, Color c)
{
        if (c.GetA() == 0 || r.Width <= 0 || r.Height <= 0) {
                return;
        }
        GraphicsPath p;
        add_round_rect(&p, r, rad);
        SolidBrush b(c);
        g->FillPath(&b, &p);
}

static void stroke_round(Graphics *g, RectF r, float rad, Color c, float w)
{
        if (c.GetA() == 0 || w <= 0 || r.Width <= 0 || r.Height <= 0) {
                return;
        }
        GraphicsPath p;
        add_round_rect(&p, r, rad);
        Pen pen(c, w);
        g->DrawPath(&pen, &p);
}

static Color alpha_color(Color c, int opa)
{
        int a = c.GetA();
        if (opa < 255) {
                a = a * opa / 255;
        }
        return Color((BYTE)a, c.GetR(), c.GetG(), c.GetB());
}

static Color bg_color(const Comp &c, int opa)
{
        int a = c.bg.GetA() * c.bg_opa / 255;

        return alpha_color(Color((BYTE)a, c.bg.GetR(), c.bg.GetG(), c.bg.GetB()),
                           opa);
}

static StringAlignment align_of(const std::string &s)
{
        if (s == "center") {
                return StringAlignmentCenter;
        }
        if (s == "right") {
                return StringAlignmentFar;
        }
        return StringAlignmentNear;
}

static StringAlignment valign_of(const std::string &s)
{
        if (s == "center") {
                return StringAlignmentCenter;
        }
        if (s == "bottom") {
                return StringAlignmentFar;
        }
        return StringAlignmentNear;
}

static std::wstring label_text(const Comp &c)
{
        if (!c.rtc || c.text.empty()) {
                return u8_to_w(c.text);
        }
        {
                time_t now = time(NULL);
                struct tm *lt = localtime(&now);
                struct tm tmv;
                char buf[512];

                if (lt != NULL) {
                        tmv = *lt;
                        if (strftime(buf, sizeof(buf), c.text.c_str(), &tmv) >
                            0) {
                                return u8_to_w(buf);
                        }
                }
        }
        return u8_to_w(c.text);
}

static Bitmap *load_espimg(const std::wstring &path)
{
        FILE *fp = _wfopen(path.c_str(), L"rb");
        unsigned char hdr[32];
        unsigned char *data;
        int fmt, endian, w, h, bpp;
        unsigned int size;
        Bitmap *bmp = NULL;
        BitmapData bd;

        if (fp == NULL) {
                return NULL;
        }
        if (fread(hdr, 1, sizeof(hdr), fp) != sizeof(hdr) ||
            memcmp(hdr, "ESPI", 4) != 0 || hdr[4] != 1) {
                fclose(fp);
                return NULL;
        }
        fmt = hdr[5];
        endian = hdr[6];
        w = hdr[8] | (hdr[9] << 8);
        h = hdr[10] | (hdr[11] << 8);
        size = (unsigned int)hdr[12] | ((unsigned int)hdr[13] << 8) |
               ((unsigned int)hdr[14] << 16) | ((unsigned int)hdr[15] << 24);
        bpp = fmt == 1 ? 3 : 2;
        if (w <= 0 || h <= 0 || w > 4096 || h > 4096 ||
            size < (unsigned int)(w * h * bpp)) {
                fclose(fp);
                return NULL;
        }
        data = (unsigned char *)malloc(size);
        if (data == NULL) {
                fclose(fp);
                return NULL;
        }
        if (fread(data, 1, size, fp) != size) {
                free(data);
                fclose(fp);
                return NULL;
        }
        fclose(fp);

        bmp = new Bitmap(w, h, PixelFormat32bppPARGB);
        if (bmp == NULL || bmp->GetLastStatus() != Ok) {
                delete bmp;
                free(data);
                return NULL;
        }
        Rect lock_rect(0, 0, w, h);
        if (bmp->LockBits(&lock_rect, ImageLockModeWrite,
                          PixelFormat32bppPARGB, &bd) != Ok) {
                delete bmp;
                free(data);
                return NULL;
        }
        for (int y = 0; y < h; y++) {
                BYTE *row = (BYTE *)bd.Scan0 + (ptrdiff_t)y * bd.Stride;
                for (int x = 0; x < w; x++) {
                        const unsigned char *p = data +
                            ((size_t)y * w + x) * bpp;
                        unsigned short v;
                        int r, g, b, a;

                        if (endian) {
                                v = (unsigned short)((p[0] << 8) | p[1]);
                        } else {
                                v = (unsigned short)((p[1] << 8) | p[0]);
                        }
                        r = (v >> 11) & 31;
                        g = (v >> 5) & 63;
                        b = v & 31;
                        r = r * 255 / 31;
                        g = g * 255 / 63;
                        b = b * 255 / 31;
                        a = fmt == 1 ? p[2] : 255;
                        /* GDI+ PARGB 需要预乘 alpha */
                        row[x * 4 + 0] = (BYTE)(b * a / 255);
                        row[x * 4 + 1] = (BYTE)(g * a / 255);
                        row[x * 4 + 2] = (BYTE)(r * a / 255);
                        row[x * 4 + 3] = (BYTE)a;
                }
        }
        bmp->UnlockBits(&bd);
        free(data);
        return bmp;
}

static void draw_label(Graphics *g, const Comp &c, float s, int opa)
{
        std::wstring text = label_text(c);
        if (text.empty()) {
                return;
        }
        float size = c.font > 0 ? c.font * s : 14.0f * s;
        if (size < 1.0f) {
                size = 1.0f;
        }
        static const wchar_t *font_name = []() -> const wchar_t * {
                for (const wchar_t *name : {L"Microsoft YaHei", L"DengXian",
                                            L"SimSun", L"Noto Sans CJK SC"}) {
                        FontFamily family(name);
                        if (family.GetLastStatus() == Ok) return name;
                }
                return L"Segoe UI";
        }();
        Font font(font_name, size, FontStyleRegular, UnitPixel);
        StringFormat sf;
        sf.SetAlignment(align_of(c.align));
        sf.SetLineAlignment(valign_of(c.valign));
        sf.SetFormatFlags(StringFormatFlagsLineLimit);
        if (c.longmode == "dot") {
                sf.SetTrimming(StringTrimmingEllipsisCharacter);
        }
        RectF box((float)c.x * s, (float)c.y * s,
                  c.w > 0 ? c.w * s : 0.0f,
                  c.h > 0 ? c.h * s : 0.0f);
        if (box.Width <= 0 || box.Height <= 0) {
                RectF measured;
                g->MeasureString(text.c_str(), -1, &font, PointF(0, 0), &sf,
                                 &measured);
                if (box.Width <= 0) {
                        box.Width = measured.Width;
                }
                if (box.Height <= 0) {
                        box.Height = measured.Height;
                }
        }
        SolidBrush brush(alpha_color(c.color, opa));
        g->DrawString(text.c_str(), -1, &font, box, &sf, &brush);
}

static void draw_image(Graphics *g, const Comp &c, float s,
                       const std::wstring &sdcard)
{
        if (c.src.empty()) {
                return;
        }
        std::string rel = c.src;
        for (size_t i = 0; i < rel.size(); i++) {
                if (rel[i] == '/') {
                        rel[i] = '\\';
                }
        }
        std::wstring path = sdcard + L"\\" + u8_to_w(rel);
        Bitmap *img = load_espimg(path);
        if (img == NULL) {
                return;
        }
        float iw = (float)img->GetWidth();
        float ih = (float)img->GetHeight();
        float dw = c.w > 0 ? c.w * s : iw * (c.zoom > 0 ? c.zoom : 100) / 100.0f * s;
        float dh = c.h > 0 ? c.h * s : ih * (c.zoom > 0 ? c.zoom : 100) / 100.0f * s;
        RectF dest((float)c.x * s, (float)c.y * s, dw, dh);

        g->SetInterpolationMode(InterpolationModeNearestNeighbor);
        g->DrawImage(img, dest);
        delete img;
}

static void draw_arc(Graphics *g, const Comp &c, float s, int opa)
{
        float w = c.w > 0 ? c.w * s : 100.0f * s;
        float h = c.h > 0 ? c.h * s : 100.0f * s;
        float pen_w = (c.stroke > 0 ? c.stroke : 8) * s;
        float cx = (float)c.x * s + w / 2.0f;
        float cy = (float)c.y * s + h / 2.0f;
        float rad = (w < h ? w : h) / 2.0f - pen_w / 2.0f;
        RectF oval(cx - rad, cy - rad, rad * 2.0f, rad * 2.0f);
        float start = (float)(c.start_angle % 360);
        float sweep = (float)std::fmod((double)c.end_angle - c.start_angle, 360.0);
        float frac;

        while (sweep <= 0) {
                sweep += 360.0f;
        }
        if (c.maxv > c.minv) {
                frac = ((double)c.value - c.minv) / ((double)c.maxv - c.minv);
        } else {
                frac = 0;
        }
        if (frac < 0) frac = 0;
        if (frac > 1) frac = 1;
        if (rad <= 0) {
                return;
        }
        {
                Pen pen(alpha_color(c.has_bg ? c.bg : Color(255, 51, 51, 51), opa), pen_w);
                pen.SetLineCap(LineCapFlat, LineCapFlat, DashCapFlat);
                g->DrawArc(&pen, oval, start, sweep);
        }
        if (frac > 0) {
                Pen pen(alpha_color(c.ind, opa), pen_w);
                pen.SetLineCap(LineCapFlat, LineCapFlat, DashCapFlat);
                g->DrawArc(&pen, oval, start, sweep * frac);
        }
}

static void draw_comp(Graphics *g, const Comp &c, float s, int opa,
                      const std::wstring &sdcard)
{
        float x = (float)c.x * s;
        float y = (float)c.y * s;
        float w = (float)c.w * s;
        float h = (float)c.h * s;
        float rad = (float)c.radius * s;

        if (c.hidden) {
                return;
        }
        if (c.kind == "ui") {
                w = 240.0f * s;
                h = 240.0f * s;
                if (!c.has_bg) {
                        return;
                }
                fill_round(g, RectF(0, 0, w, h), rad, bg_color(c, opa));
                if (c.has_border && c.border_w > 0) {
                        stroke_round(g, RectF(0, 0, w, h), rad,
                                     alpha_color(c.border, opa),
                                     c.border_w * s);
                }
                return;
        }
        if (c.kind == "rect") {
                if (w <= 0) w = 100.0f * s;
                if (h <= 0) h = 50.0f * s;
                RectF r(x, y, w, h);
                if (c.has_bg && c.bg_opa > 0) {
                        fill_round(g, r, rad, bg_color(c, opa));
                }
                if (c.has_border && c.border_w > 0) {
                        stroke_round(g, r, rad, alpha_color(c.border, opa),
                                     c.border_w * s);
                }
                return;
        }
        if (c.kind == "label") {
                if (c.has_bg && c.bg_opa > 0) {
                        fill_round(g, RectF(x, y, w, h), rad, bg_color(c, opa));
                }
                draw_label(g, c, s, opa);
                return;
        }
        if (c.kind == "image") {
                draw_image(g, c, s, sdcard);
                return;
        }
        if (c.kind == "bar") {
                RectF r(x, y, w > 0 ? w : 100.0f * s,
                        h > 0 ? h : 10.0f * s);
                float frac;

                if (c.maxv > c.minv) {
                        frac = ((double)c.value - c.minv) /
                               ((double)c.maxv - c.minv);
                } else {
                        frac = 0;
                }
                if (frac < 0) frac = 0;
                if (frac > 1) frac = 1;
                Color track = c.has_bg ? c.bg : Color(255, 51, 51, 51);
                fill_round(g, r, rad, alpha_color(track, opa));
                if (frac > 0) {
                        fill_round(g, RectF(r.X, r.Y, r.Width * frac, r.Height),
                                   rad,
                                   alpha_color(Color(255, c.ind.GetR(),
                                                     c.ind.GetG(), c.ind.GetB()),
                                               opa));
                }
                return;
        }
        if (c.kind == "arc") {
                draw_arc(g, c, s, opa);
                return;
        }
        if (c.kind == "line") {
                if (c.points.size() < 2) {
                        return;
                }
                std::vector<PointF> pts;
                for (size_t i = 0; i < c.points.size(); i++) {
                        pts.push_back(PointF(x + c.points[i].X * s,
                                             y + c.points[i].Y * s));
                }
                Pen pen(alpha_color(c.color, opa),
                        (c.stroke > 0 ? c.stroke : 1) * s);
                pen.SetLineCap(LineCapRound, LineCapRound, DashCapRound);
                pen.SetLineJoin(LineJoinRound);
                g->DrawLines(&pen, pts.data(), (INT)pts.size());
                return;
        }
        if (c.kind == "button") {
                if (w <= 0) w = 80.0f * s;
                if (h <= 0) h = 36.0f * s;
                RectF r(x, y, w, h);
                if (c.has_bg && c.bg_opa > 0) {
                        fill_round(g, r, rad, bg_color(c, opa));
                }
                if (c.has_border && c.border_w > 0) {
                        stroke_round(g, r, rad, alpha_color(c.border, opa),
                                     c.border_w * s);
                }
                {
                        Comp t = c;
                        t.x = c.x;
                        t.y = c.y;
                        t.w = c.w > 0 ? c.w : (int)(w / s);
                        t.h = c.h > 0 ? c.h : (int)(h / s);
                        t.align = "center";
                        t.valign = "center";
                        draw_label(g, t, s, opa);
                }
                return;
        }
}

static bool save_bmp(Bitmap *bmp, const wchar_t *out, char *err, size_t cap)
{
        UINT num = 0, size = 0;
        ImageCodecInfo *info;
        CLSID clsid;
        bool found = false;

        GetImageEncodersSize(&num, &size);
        if (size == 0) {
                set_err(err, cap, "GDI+ 没有可用的图像编码器。");
                return false;
        }
        info = (ImageCodecInfo *)malloc(size);
        if (info == NULL) {
                set_err(err, cap, "内存不足。");
                return false;
        }
        GetImageEncoders(num, size, info);
        for (UINT i = 0; i < num; i++) {
                if (wcscmp(info[i].MimeType, L"image/bmp") == 0) {
                        clsid = info[i].Clsid;
                        found = true;
                        break;
                }
        }
        free(info);
        if (!found) {
                set_err(err, cap, "找不到 BMP 编码器。");
                return false;
        }
        if (bmp->Save(out, &clsid, NULL) != Ok) {
                set_err(err, cap, "写入预览 BMP 失败。");
                return false;
        }
        return true;
}

static void add_legacy_lab(std::vector<Comp> *comps, const std::wstring &lab)
{
        Comp bg;
        Comp text;

        bg.kind = "rect";
        bg.x = 20;
        bg.y = 6;
        bg.w = 200;
        bg.h = 32;
        bg.radius = 6;
        bg.has_bg = true;
        bg.bg = Color(255, 30, 30, 30);
        bg.has_border = true;
        bg.border = Color(255, 47, 111, 237);
        bg.border_w = 1;
        comps->push_back(bg);

        text.kind = "label";
        text.x = 20;
        text.y = 6;
        text.w = 200;
        text.h = 32;
        text.font = 18;
        text.color = Color(255, 255, 255, 255);
        text.align = "center";
        text.valign = "center";
        text.text = std::string();
        {
                int n = WideCharToMultiByte(CP_UTF8, 0, lab.c_str(), -1, NULL,
                                            0, NULL, NULL);
                if (n > 1) {
                        std::string u8((size_t)n - 1, '\0');
                        WideCharToMultiByte(CP_UTF8, 0, lab.c_str(), -1,
                                            &u8[0], n, NULL, NULL);
                        text.text = u8;
                }
        }
        comps->push_back(text);
}

} // namespace

static bool render_preview(const wchar_t *desc_path, const wchar_t *lab,
                                 const wchar_t *sdcard, int pixel_size,
                                 const wchar_t *out_bmp, char *err,
                                 size_t cap, const uipreview_meter_t *meter)
{
        std::vector<Comp> comps;
        std::wstring sd = sdcard ? sdcard : L"";
        float s;
        Bitmap *bmp;
        Graphics *g;
        bool ok;

        if (!g_gdiplus_ready) {
                GdiplusStartupInput input;
                ULONG_PTR token = 0;

                if (GdiplusStartup(&token, &input, NULL) != Ok) {
                        set_err(err, cap, "GDI+ 初始化失败。");
                        return false;
                }
                g_gdiplus_ready = true;
        }
        if (pixel_size < 64) {
                pixel_size = 64;
        }
        if (pixel_size > 2048) {
                pixel_size = 2048;
        }
        if (desc_path && desc_path[0]) {
                if (!parse_file(desc_path, &comps, err, cap)) {
                        return false;
                }
        } else if (lab && lab[0]) {
                add_legacy_lab(&comps, lab);
        }

        if (meter) {
                int index = 0;
                for (Comp &comp : comps) {
                        if (comp.kind != "bar" && comp.kind != "arc") continue;
                        if (index++ == meter->index) {
                                comp.minv = meter->min;
                                comp.maxv = meter->max;
                                comp.value = meter->value;
                                break;
                        }
                }
        }

        bmp = new Bitmap(pixel_size, pixel_size, PixelFormat24bppRGB);
        if (bmp == NULL || bmp->GetLastStatus() != Ok) {
                delete bmp;
                set_err(err, cap, "创建预览位图失败。");
                return false;
        }
        g = new Graphics(bmp);
        g->SetSmoothingMode(SmoothingModeAntiAlias);
        g->SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
        g->SetPixelOffsetMode(PixelOffsetModeHalf);
        g->Clear(Color(255, 0, 0, 0));

        s = (float)pixel_size / 240.0f;
        for (size_t i = 0; i < comps.size(); i++) {
                draw_comp(g, comps[i], s, comps[i].opa, sd);
        }
        g->Flush();
        delete g;
        ok = save_bmp(bmp, out_bmp, err, cap);
        delete bmp;
        return ok;
}


extern "C" bool uipreview_render(const wchar_t *desc_path, const wchar_t *lab,
                                  const wchar_t *sdcard, int pixel_size,
                                  const wchar_t *out_bmp, char *err, size_t cap)
{
        return render_preview(desc_path, lab, sdcard, pixel_size, out_bmp, err, cap, NULL);
}

extern "C" bool uipreview_render_meter(const wchar_t *desc_path, const wchar_t *sdcard,
                                        int pixel_size, const wchar_t *out_bmp,
                                        const uipreview_meter_t *meter, char *err, size_t cap)
{
        return render_preview(desc_path, NULL, sdcard, pixel_size, out_bmp, err, cap, meter);
}
