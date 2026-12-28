#include "plugin_api.h"
#include <windows.h>
#include <cassert>
#include <cstring>
#include <string>
#include <vector>

static std::vector<std::string> commands;
static bool connected = true;

int main()
{
    plugin_host_api host = {};
    host.api_version = PLUGIN_API_VERSION;
    host.is_connected = [](void*) -> int { return connected; };
    host.send_line = [](void*, const char *s) {
        assert(strlen(s) <= 190 && !strpbrk(s, "\r\n"));
        commands.emplace_back(s);
        return 1;
    };
    const auto *api = plugin_get_api();
    assert(!strcmp(api->manifest->inputs[0].id, "typing"));
    assert(!api->init(&host, "{}") && !api->enable());
    assert(commands.front() == "sa:7,0,0,,0,,,0,0");
    auto type = [&](const char *s) {
        commands.clear();
        for (; *s; ++s) {
            plugin_key_event e = {};
            e.vk = *s;
            e.text = s;
            e.text_len = 1;
            api->on_key(&e);
        }
        assert(commands.empty());
        api->on_tick(1000);
        api->on_tick(1120);
    };
    auto has = [](const char *part) {
        for (auto &s : commands) if (s.find(part) != std::string::npos) return true;
        return false;
    };
    type("  one two \b");
    assert(has("\"  one two|\""));
    type("\rB\rC");
    assert(has("\"C|\""));
    type("\rD");
    assert(!has("one two") && has("\"B\"") && has("\"C\"") && has("\"D|\""));
    assert(commands.size() == 3 && !has("ml:k") && !has("(line,"));
    for (int i = 0; i < 3; ++i)
        assert(commands[i].find("(rows,28," + std::to_string(i) + ",1)") != std::string::npos);
    type("e");
    assert(commands.size() == 1 && has("(rows,28,2,0)") && has("De|"));
    type("\b");
    type("\b\b");
    assert(has("\"C|\""));
    type("\b\b\b\b\b");
    assert(has("\"|\"") && !has("one two"));
    type("WWWWWWWWWWWWWx");
    assert(has("WWWWWWWWWWWWW\"") && has("\"x|\""));
    type("\b");
    assert(has("WWWWWWWWWWWWW|\""));
    connected = false;
    api->on_tick(1500);
    connected = true;
    type("");
    assert(has("sa:7") && !has("WWW"));
    type("a,b;c(d)");
    assert(has("a.b:c[d]|"));
    type("\rWWWWWWWWWWWWW");
    assert(!api->reconfigure("{\"font\":32}"));
    type("");
    assert(has("font=32,") && has("h=117,") && !has("sa:7"));
    assert(has("WWWWW\"") && has("\"WWW|\""));
    assert(api->reconfigure("{\"font\":19}") != 0);
    type("\rZ");
    assert(has("font=32,") && has("(rows,28,2,1)"));
    for (int size : {14,16,20,24,28,32}) {
        auto config = "{\"font\":" + std::to_string(size) + "}";
        assert(!api->reconfigure(config.c_str()));
        type("");
        assert(has(("font=" + std::to_string(size) + ",").c_str()));
        assert(has("\"Z|\""));
    }
    assert(api->reconfigure("{\"anim\":16}") != 0);
    assert(!api->reconfigure("{\"anim\":3,\"font\":32}"));
    type("");
    assert(has("sa:3,0,0,,0,,,0,0"));
    assert(!api->reconfigure("{\"font\":14,\"anim\":7}"));
    type("");
    assert(has("sa:7,0,0,,0,,,0,0") && has("font=14,") && has("\"Z|\""));
    assert(!api->reconfigure(R"({"text_color":"#abcdef","background_color":"#0102ff","border_color":"#ff0100","background_opacity":0})"));
    type("");
    assert(has("bg=0102FF,bg_opa=0,border=FF0100,border_w=1"));
    assert(has("color=ABCDEF") && has("Z|") && !has("sa:"));
    assert(api->reconfigure(R"({"background_opacity":256})") != 0);
    assert(api->reconfigure(R"({"border_color":"#112233,foo"})") != 0);
    assert(api->reconfigure(R"({"text_color":"#ABC"})") != 0);
    type("x");
    assert(has("color=ABCDEF") && has("Zx|"));
    assert(!api->reconfigure("{}"));
    type("");
    assert(has("bg=101820,bg_opa=220,border=58776E") && has("color=E1FFF3"));
    commands.clear();
    api->disable();
    api->shutdown();
    assert(commands.size() == 5 && has("ml:k,28") && has("ml:k,31") && has("sa:0"));
}
