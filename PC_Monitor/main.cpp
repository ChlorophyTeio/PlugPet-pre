#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "def.h"
#include "plugin_host.h"
#include "serial.h"

namespace {

struct KeyCase {
    DWORD vk;
    bool shift;
    bool ctrl;
    bool alt;
    bool win;
    bool caps;
    const char *expect;
};

// 不安装钩子的自检：只验证按键翻译逻辑（布局固定为美式键盘）。
int run_self_test()
{
    HKL us = LoadKeyboardLayoutW(L"00000409", 0);
    if (!us) {
        us = GetKeyboardLayout(0);
    }

    const KeyCase cases[] = {
        { 'A', false, false, false, false, false, "a" },
        { 'A', true,  false, false, false, false, "A" },
        { 'A', false, false, false, false, true,  "A" },
        { 'A', true,  false, false, false, true,  "a" },
        { 'A', false, true,  false, false, false, "[Ctrl+A]" },
        { 'A', false, false, true,  false, false, "[Alt+A]" },
        { 'A', false, false, false, true,  false, "[Win+A]" },
        { VK_RETURN, false, false, false, false, false, "\n" },
        { VK_BACK, false, false, false, false, false, "[Backspace]" },
        { VK_TAB, false, false, false, false, false, "[Tab]" },
        { VK_F5, false, false, false, false, false, "[F5]" },
        { VK_UP, false, false, false, false, false, "[Up]" },
        { VK_SPACE, false, false, false, false, false, " " },
        { VK_SHIFT, false, false, false, false, false, "" },
        { VK_CAPITAL, false, false, false, false, false, "[CapsLock]" },
    };

    int failed = 0;
    for (const KeyCase &c : cases) {
        DWORD scan = MapVirtualKeyExW(c.vk, MAPVK_VK_TO_VSC, us);
        std::string got = key_to_text(c.vk, scan, c.shift, c.ctrl, c.alt,
                                      c.win, c.caps, us);
        if (got != c.expect) {
            ++failed;
            std::fprintf(stderr, "FAIL vk=0x%02X got=\"%s\" expect=\"%s\"\n",
                         static_cast<unsigned>(c.vk), got.c_str(), c.expect);
        }
    }

    std::printf("selftest: %u cases, %d failed\n",
                static_cast<unsigned>(sizeof(cases) / sizeof(cases[0])), failed);
    return failed == 0 ? 0 : 1;
}

UINT g_old_output_cp = 0;
DWORD g_old_input_mode = 0;
bool g_input_mode_saved = false;

// 控制台的代码页和输入模式是整个窗口共享的，退出时恢复，避免影响
// 启动本程序的 cmd 窗口。
void restore_console()
{
    if (g_old_output_cp != 0) {
        SetConsoleOutputCP(g_old_output_cp);
    }
    if (g_input_mode_saved) {
        SetConsoleMode(GetStdHandle(STD_INPUT_HANDLE), g_old_input_mode);
    }
}

// 统一退出顺序：先停键盘事件，再让插件撤销设备上的残留（ml:k），
// 最后关闭串口。
void shutdown_all()
{
    keyboard_hook_uninstall();
    plugin_host_stop();
    esp32_serial_disconnect();
}

BOOL WINAPI console_ctrl_handler(DWORD type)
{
    if (type == CTRL_C_EVENT || type == CTRL_BREAK_EVENT) {
        std::fflush(stdout);
        shutdown_all();
        restore_console();
        ExitProcess(0);
    }
    return FALSE;
}

// 本程序不读控制台输入，但输入缓冲区会一直累积未读按键；后台把它读走丢弃，
// 避免长时间运行后缓冲区填满。Ctrl+C 由系统当作事件处理，不会进缓冲区。
DWORD WINAPI drain_console_input(LPVOID)
{
    HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
    wchar_t buffer[256];
    DWORD read = 0;
    while (ReadConsoleW(input, buffer,
                        static_cast<DWORD>(sizeof(buffer) / sizeof(buffer[0])),
                        &read, nullptr) && read > 0) {
    }
    return 0;
}

// 键盘钩子 -> 插件宿主的转发。只在钩子线程里做一次浅拷贝。
void on_key_event(const KeyEvent &ev)
{
    PluginKeyInput in;
    in.vk = static_cast<uint32_t>(ev.vk);
    in.scan = static_cast<uint32_t>(ev.scan);
    in.text = ev.text.c_str();
    in.text_len = static_cast<int>(ev.text.size());
    in.shift = ev.shift;
    in.ctrl = ev.ctrl;
    in.alt = ev.alt;
    in.win = ev.win;
    in.caps = ev.caps;
    plugin_host_dispatch_key(in);
}

// --demo [word]：不装键盘钩子，直接向插件宿主注入按键（用于真机联调）。
// 流程与真实打字一致：M 识别 typing -> 启用 R -> R 发 ml:c -> 串口。
int run_key_demo(const char *word)
{
    if (word == nullptr || *word == '\0') {
        word = "HELLO";
    }
    std::printf("[demo] word: %s\n", word);
    if (!esp32_serial_connect()) {
        std::puts("[demo] warning: no ESP32; commands will be dropped.");
    }
    plugin_host_start(nullptr);
    Sleep(200);

    /* 新模型是每 5s 分析一次：持续输入 12 轮，约 5s 后分析命中 typing
     * 并启用 letter_rain，后续轮次的按键才会生成字母。 */
    for (int round = 0; round < 12; round++) {
        std::printf("[demo] round %d: %s\n", round + 1, word);
        std::fflush(stdout);
        for (const char *p = word; *p != '\0'; p++) {
            if (*p == ' ' || *p == '\t') {
                Sleep(120);
                continue;
            }
            PluginKeyInput in;
            memset(&in, 0, sizeof(in));
            in.vk = static_cast<uint32_t>(static_cast<unsigned char>(*p));
            in.text = p;
            in.text_len = 1;
            plugin_host_dispatch_key(in);
            Sleep(120);
        }
        Sleep(120);
    }

    Sleep(5000);                    /* 等字母落下、冷却/清理 */
    plugin_host_stop();
    esp32_serial_disconnect();
    std::puts("[demo] done");
    return 0;
}

// --demo-watch：强制全屏观影模式 12 秒，验证 Watching -> Coin Rain 真机链路。
int run_demo_watch()
{
    std::puts("[demo-watch] forcing fullscreen watching mode for 12s");
    plugin_host_set_demo_fullscreen(true);
    if (!esp32_serial_connect()) {
        std::puts("[demo-watch] warning: no ESP32; commands will be dropped.");
    }
    plugin_host_start(nullptr);
    Sleep(12000);
    plugin_host_stop();
    esp32_serial_disconnect();
    plugin_host_set_demo_fullscreen(false);
    std::puts("[demo-watch] done");
    return 0;
}

void print_banner()
{
    std::puts("================================================================");
    std::puts(" PC_Monitor - ESP32 host (M/R plugin framework)");
    std::puts(" Type in any window; keystrokes are shown here and passed to");
    std::puts(" M plugins for analysis; recognized modes enable R plugins");
    std::puts(" bound in config.json next to main.exe.");
    std::puts(" Plugin config changes are reloaded automatically within 2s.");
    std::puts(" Serial: probes COM ports with \"cn:esp\", binds \"bk:esp\".");
    std::puts(" Resident mode - idle CPU is near zero.");
    std::puts(" Press Ctrl+C to quit.");
    std::puts("================================================================");
    std::puts("");
    std::fflush(stdout);
}

} // namespace

int main(int argc, char **argv)
{
    if (argc > 1 && std::strcmp(argv[1], "--selftest") == 0) {
        return run_self_test();
    }

    g_old_output_cp = GetConsoleOutputCP();
    SetConsoleOutputCP(CP_UTF8);

    if (argc > 1 && std::strcmp(argv[1], "--demo") == 0) {
        return run_key_demo(argc > 2 ? argv[2] : nullptr);
    }
    if (argc > 1 && std::strcmp(argv[1], "--demo-watch") == 0) {
        return run_demo_watch();
    }

    if (argc > 1 && std::strcmp(argv[1], "--plugin-selftest") == 0) {
        bool ok = plugin_host_selftest(nullptr);
        std::printf("plugin-selftest: %s\n", ok ? "PASS" : "FAIL");
        return ok ? 0 : 1;
    }

    // 关闭控制台输入回显和行输入：否则在本窗口里敲键时，conhost 会先
    // 回显一遍，钩子又打印一遍。保留 ENABLE_PROCESSED_INPUT 让 Ctrl+C
    // 仍然能结束程序。
    HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
    DWORD mode = 0;
    if (GetConsoleMode(input, &mode)) {
        g_old_input_mode = mode;
        g_input_mode_saved = true;
        SetConsoleMode(input, ENABLE_EXTENDED_FLAGS | ENABLE_PROCESSED_INPUT);
        HANDLE drain = CreateThread(nullptr, 0, drain_console_input, nullptr, 0, nullptr);
        if (drain) {
            CloseHandle(drain);
        }
    }

    print_banner();

    if (!esp32_serial_connect()) {
        std::puts("[serial] warning: no ESP32 bound; plugins still run.");
    }
    std::puts("");
    std::fflush(stdout);

    plugin_host_start(nullptr);

    SetConsoleCtrlHandler(console_ctrl_handler, TRUE);

    if (!keyboard_hook_install(on_key_event)) {
        std::fprintf(stderr, "SetWindowsHookEx(WH_KEYBOARD_LL) failed: %lu\n",
                     static_cast<unsigned long>(GetLastError()));
        shutdown_all();
        restore_console();
        std::system("pause");
        return 1;
    }

    MSG msg;
    BOOL ret;
    while ((ret = GetMessageW(&msg, nullptr, 0, 0)) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    shutdown_all();
    restore_console();
    return ret < 0 ? 1 : 0;
}
