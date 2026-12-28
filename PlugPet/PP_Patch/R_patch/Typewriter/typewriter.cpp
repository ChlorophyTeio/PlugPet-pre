#include "plugin_api.h"
#include <windows.h>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include "font_metrics.h"

namespace {
const Font *font = &fonts[0];
struct Row {
    char text[72]; // 208 pixels / minimum advance of 3
    int length, pixels;
    bool automatic;
};
struct Window {
    Row rows[3];
    int current;
    bool resize, dirty[3], scroll, playing, panel, labels[3];
};
Window view;
const plugin_host_api *host;
bool enabled;
int animation = 7;
struct Style {
    unsigned text, background, border;
    int opacity;
};
Style style;

bool send(const char *line)
{
    return host->send_line(host->ctx, line) != 0;
}

void newline(bool automatic)
{
    view.dirty[view.current] = true;
    if (view.current == 2) {
        view.rows[0] = view.rows[1];
        view.rows[1] = view.rows[2];
        view.dirty[0] = view.dirty[1] = true;
        view.scroll = true;
    } else {
        ++view.current;
    }
    view.rows[view.current] = {};
    view.rows[view.current].automatic = automatic;
    view.dirty[view.current] = true;
}

void append(char ch)
{
    int width = font->widths[ch - ' '];
    if (view.rows[view.current].pixels + width > 220 - font->widths['|' - ' '] - 8) newline(true);
    Row &target = view.rows[view.current];
    target.text[target.length++] = ch;
    target.pixels += width;
    view.dirty[view.current] = true;
}

long parameter(const char *json, const char *name, long fallback)
{
    const char *key = json ? strstr(json, name) : nullptr;
    if (!key) return fallback;
    const char *value = strchr(key + strlen(name), ':');
    if (!value) return -1;
    char *end;
    long number = strtol(value + 1, &end, 10);
    if (end == value + 1) return -1;
    end += strspn(end, " \t\r\n");
    return (*end == ',' || *end == '}') ? number : -1;
}

// Only accept #RRGGBB. Forward numeric values, never arbitrary JSON in ml.
bool color(const char *json, const char *key, unsigned fallback, unsigned &out)
{
    const char *p = json ? strstr(json, key) : nullptr;
    out = fallback;
    if (!p) return true;
    p = strchr(p + strlen(key), ':');
    if (!p) return false;
    ++p;
    p += strspn(p, " \t\r\n");
    if (*p++ != '"' || *p++ != '#') return false;
    if (strspn(p, "0123456789abcdefABCDEF") != 6 || p[6] != '"') return false;
    out = static_cast<unsigned>(strtoul(p, nullptr, 16));
    return true;
}

int configure(const char *json)
{
    long size = parameter(json, "\"font\"", 14);
    long anim = parameter(json, "\"anim\"", 7);
    if (anim < 0 || anim > 15) return 1;
    const Font *next = nullptr;
    for (const Font &candidate : fonts)
        if (candidate.size == size) next = &candidate;
    if (!next) return 1;
    Style nextStyle{};
    long opacity = parameter(json, "\"background_opacity\"", 220);
    if (opacity < 0 || opacity > 255 ||
        !color(json, "\"text_color\"", 0xE1FFF3, nextStyle.text) ||
        !color(json, "\"background_color\"", 0x101820, nextStyle.background) ||
        !color(json, "\"border_color\"", 0x58776E, nextStyle.border)) return 1;
    nextStyle.opacity = static_cast<int>(opacity);
    if (style.text != nextStyle.text || style.background != nextStyle.background ||
        style.border != nextStyle.border || style.opacity != nextStyle.opacity) {
        style = nextStyle;
        view.resize = true;
    }
    if (animation != anim) {
        animation = static_cast<int>(anim);
        view.playing = false;
    }
    if (font == next) return 0;
    font = next;
    if (view.panel) {
        // Replay only the visible text, preserving explicit line breaks.
        Window old = view;
        view.current = 0;
        for (Row &row : view.rows) row = {};
        for (int i = 0; i <= old.current; ++i) {
            if (i && !old.rows[i].automatic) newline(false);
            for (int j = 0; j < old.rows[i].length; ++j) append(old.rows[i].text[j]);
        }
        view.scroll = false;
        view.resize = true;
    }
    return 0;
}

void on_key(const plugin_key_event *key)
{
    if (!enabled || !key || key->ctrl || key->alt || key->win || !view.panel) return;
    if (key->vk == VK_RETURN) return newline(false);
    Row &row = view.rows[view.current];
    if (key->vk == VK_BACK) {
        view.dirty[view.current] = true;
        if (row.length) {
            row.pixels -= font->widths[row.text[--row.length] - ' '];
            row.text[row.length] = 0;
            // Automatic breaks consume no keystroke, explicit Enter does.
            if (row.length || !row.automatic) return;
        }
        if (view.current) view.dirty[--view.current] = true;
        return;
    }
    char ch = ' ';
    if (key->vk != VK_SPACE) {
        if (!key->text || key->text_len != 1) return;
        ch = key->text[0];
        if (ch < ' ' || ch > '~') return;
    }
    // ml treats delimiters specially even inside quoted values.
    switch (ch) {
        case ',': ch = '.'; break;
        case ';': ch = ':'; break;
        case '(': ch = '['; break;
        case ')': ch = ']'; break;
    }
    append(ch);
}

void tick(uint64_t)
{
    if (!enabled) return;
    if (!host->is_connected(host->ctx)) {
        view = {};
        return;
    }
    if (!view.playing) {
        char cmd[48];
        snprintf(cmd, sizeof(cmd), "sa:%d,0,0,,0,,,0,0", animation);
        view.playing = send(cmd);
        if (!view.playing) return;
    }
    const int pitch = font->height + 2;
    if (!view.panel || view.resize) {
        char panel[192];
        snprintf(panel, sizeof(panel),
            "ml:c,28,rect,(x=4,y=2,w=232,h=%d,radius=7,bg=%06X,bg_opa=%d,"
            "border=%06X,border_w=1),none,1,none",
            6 + 3 * pitch, style.background, style.opacity, style.border);
        if (!send(panel)) return;
        view.panel = true;
        view.resize = false;
        view.scroll = false;
        for (bool &dirty : view.dirty) dirty = true;
    }
    // For a scroll the device stages rows 0 and 1. Row 2 commits the
    // entire block. Retry the whole transaction if enqueueing fails.
    for (int i = 0; i < 3; ++i) {
        if (!view.scroll && !view.dirty[i]) continue;
        char cmd[192];
        int n = snprintf(cmd, sizeof(cmd),
            "ml:c,%d,label,(x=12,y=%d,font=%d,color=%06X,text=\"%s%s\"),"
            "(rows,28,%d,%d),1,none",
            29+i, 5+pitch*i, font->size, style.text, view.rows[i].text,
            i == view.current ? "|" : "", i, int(view.scroll));
        if (n < 0 || n >= int(sizeof(cmd)) || !send(cmd)) return;
        view.labels[i] = true;
        view.dirty[i] = false;
    }
    view.scroll = false;
}

int init(const plugin_host_api *api, const char *json)
{
    if (!api || api->api_version != PLUGIN_API_VERSION) return 1;
    host = api;
    font = &fonts[0];
    return configure(json);
}

int enable()
{
    enabled = true;
    tick(0);
    return 0;
}

void disable()
{
    if (!enabled) return;
    enabled = false;
    if (host->is_connected(host->ctx)) {
        for (int i = 0; i < 3; ++i) {
            if (!view.labels[i]) continue;
            char cmd[16];
            snprintf(cmd, sizeof(cmd), "ml:k,%d", 29+i);
            send(cmd);
        }
        if (view.panel) send("ml:k,28");
        if (view.playing) send("sa:0");
    }
    view = {};
}

const plugin_port_desc inputs[] = {{"typing", "打字", "在指定动画上方显示最近三行按键"}};
const plugin_manifest manifest = {"打字机", "显示英文按键，支持空格、回车和退格", "R", 1, inputs, 0, nullptr};
const plugin_api api = {
    PLUGIN_API_VERSION, "typewriter", "1.2.0", 40,
    init, disable, enable, disable, on_key, tick, nullptr, configure, &manifest
};
}

extern "C" __declspec(dllexport) const plugin_api *plugin_get_api()
{
    return &api;
}
