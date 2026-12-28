#include "serial.h"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <string>
#include <vector>

#define PP_ROLE 1
#include "../../../shared/serial_bus.h"

namespace wireless {
int open();
void close();
bool send(const std::string &,std::string &);
}

namespace {
bool wifi=false;
std::atomic<ULONGLONG> next_wifi_poll{0};
std::atomic<bool> poll_requested{false};

constexpr int kHandshakeTimeoutMs = 1500;
constexpr int kHandshakeResendMs = 250;

// 常驻发送队列：固定数组，避免每条指令一次堆分配。
constexpr int kLineMax = 192;
constexpr int kLineCount = 96;
constexpr int kBatchMax = 8192;

HANDLE g_port = INVALID_HANDLE_VALUE;
HANDLE g_stop_event = nullptr;       // manual-reset
HANDLE g_data_event = nullptr;       // auto-reset：有新指令
HANDLE g_writer = nullptr;

CRITICAL_SECTION g_queue_lock;
bool g_queue_lock_ready = false;

CRITICAL_SECTION g_rx_lock;
bool g_rx_lock_ready = false;
std::string g_rx;

char g_lines[kLineCount][kLineMax];
int g_head = 0;
int g_tail = 0;
int g_count = 0;
unsigned g_dropped = 0;

std::atomic<bool> g_connected{false};
std::atomic<bool> g_write_error_reported{false};

std::string to_utf8(const std::wstring &text)
{
    if (text.empty()) {
        return std::string();
    }
    int need = WideCharToMultiByte(CP_UTF8, 0, text.c_str(),
                                   static_cast<int>(text.size()),
                                   nullptr, 0, nullptr, nullptr);
    if (need <= 0) {
        return std::string();
    }
    std::string out(static_cast<size_t>(need), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()),
                        &out[0], need, nullptr, nullptr);
    return out;
}

int port_number(const std::wstring &name)
{
    if (name.size() <= 3) {
        return 0;
    }
    return static_cast<int>(std::wcstol(name.c_str() + 3, nullptr, 10));
}

// 优先读注册表里的活动串口表；读不到时退化为 QueryDosDevice 扫描。
std::vector<std::wstring> list_serial_ports()
{
    std::vector<std::wstring> ports;

    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DEVICEMAP\\SERIALCOMM",
                      0, KEY_READ, &key) == ERROR_SUCCESS) {
        for (DWORD index = 0;; index++) {
            wchar_t value_name[256];
            wchar_t value[256] = {};
            DWORD name_len = static_cast<DWORD>(sizeof(value_name) / sizeof(value_name[0]));
            DWORD value_len = static_cast<DWORD>(sizeof(value));
            DWORD type = 0;

            LONG ret = RegEnumValueW(key, index, value_name, &name_len, nullptr, &type,
                                     reinterpret_cast<LPBYTE>(value), &value_len);
            if (ret == ERROR_NO_MORE_ITEMS) {
                break;
            }
            if (ret != ERROR_SUCCESS || type != REG_SZ) {
                continue;
            }
            value[255] = L'\0';
            ports.emplace_back(value);
        }
        RegCloseKey(key);
    }

    if (ports.empty()) {
        for (int i = 1; i <= 256; i++) {
            wchar_t name[16];
            wchar_t target[256];
            std::swprintf(name, sizeof(name) / sizeof(name[0]), L"COM%d", i);
            if (QueryDosDeviceW(name, target,
                                static_cast<DWORD>(sizeof(target) / sizeof(target[0]))) != 0) {
                ports.emplace_back(name);
            }
        }
    }

    std::sort(ports.begin(), ports.end(), [](const std::wstring &a, const std::wstring &b) {
        return port_number(a) < port_number(b);
    });
    ports.erase(std::unique(ports.begin(), ports.end()), ports.end());
    return ports;
}

bool open_port(const std::wstring &name, HANDLE *out)
{
    const std::wstring path = L"\\\\.\\" + name;
    *out = pp_open(path.c_str());
    return *out != INVALID_HANDLE_VALUE;
}

bool write_all(HANDLE port, const char *data, int len)
{
    return pp_write(port, data, static_cast<DWORD>(len));
}

// 反复发送 "cn:esp"，在超时前从 RX 流里找 "bk:esp"。
bool handshake(HANDLE port)
{
    std::string received;
    DWORD start = GetTickCount();
    DWORD next_send = start;


    while (GetTickCount() - start < static_cast<DWORD>(kHandshakeTimeoutMs)) {
        DWORD now = GetTickCount();
        if (static_cast<LONG>(now - next_send) >= 0) {
            if (!write_all(port, "cn:esp\n", 7)) {
                return false;
            }
            next_send += kHandshakeResendMs;
        }

        char buffer[256];
        DWORD got = 0;
        if (!pp_read(port, buffer, sizeof(buffer), &got)) {
            return false;
        }
        if (got > 0) {
            received.append(buffer, got);
            if (received.find("bk:esp") != std::string::npos) {
                return true;
            }
            /* 防止启动日志把内存撑大 */
            if (received.size() > 4096) {
                received.erase(0, received.size() - 2048);
            }
        }
        Sleep(10);
    }
    return false;
}

void clear_queue_locked()
{
    g_head = 0;
    g_tail = 0;
    g_count = 0;
    g_dropped = 0;
}

bool wireless_io(const std::string &line)
{
    std::string response;
    if (!wireless::send(line,response)) return false;
    if (!response.empty()) {
        EnterCriticalSection(&g_rx_lock);
        g_rx+=response;
        if (g_rx.size()>16384) g_rx.erase(0,g_rx.size()-16384);
        LeaveCriticalSection(&g_rx_lock);
    }
    return true;
}

DWORD WINAPI writer_thread(LPVOID param)
{
    HANDLE port = static_cast<HANDLE>(param);
    char batch[kBatchMax];
    HANDLE waits[2] = { g_stop_event, g_data_event };

    // Most plugins never call read_line. Drain their UART output into the
    // shared history during bursts, without stealing replies or polling at idle.
    ULONGLONG drain_until = 0;
    while (true) {
        DWORD wr = WaitForMultipleObjects(2, waits, FALSE,
            GetTickCount64() < drain_until ? 40 : INFINITE);
        if (!wifi && (wr == WAIT_TIMEOUT || wr == WAIT_OBJECT_0 + 1)) {
            DWORD acquired = WaitForSingleObject(pp_bus.lock, 0);
            if (acquired == WAIT_OBJECT_0 || acquired == WAIT_ABANDONED) {
                pp_capture(port);
                ReleaseMutex(pp_bus.lock);
            }
        }
        if (wr == WAIT_TIMEOUT) continue;
        if (wr == WAIT_OBJECT_0) {
            break;                  /* stop */
        }
        if (wr != WAIT_OBJECT_0 + 1) {
            continue;
        }

        int len = 0;
        bool more = false;
        EnterCriticalSection(&g_queue_lock);
        while (g_count > 0 && len + kLineMax <= kBatchMax) {
            int l = static_cast<int>(strlen(g_lines[g_head]));
            if (l > kLineMax - 1) {
                l = kLineMax - 1;
            }
            memcpy(batch + len, g_lines[g_head], static_cast<size_t>(l));
            len += l;
            g_head = (g_head + 1) % kLineCount;
            g_count--;
        }
        more = g_count > 0;
        LeaveCriticalSection(&g_queue_lock);

        if (more) {
            SetEvent(g_data_event); /* 这一批放不下，继续唤醒自己 */
        }
        if (wifi && poll_requested.exchange(false)) wireless_io("");
        if (len == 0) {
            continue;
        }

        if (wifi) {
            for (int i=0; i<len && WaitForSingleObject(g_stop_event,0)!=WAIT_OBJECT_0; ) {
                int j=i;
                while (j<len && batch[j]!='\n') ++j;
                if (j>i && !wireless_io(std::string(batch+i,j-i))) {
                    if (!g_write_error_reported.exchange(true))
                        std::fputs("[Wi-Fi] command failed; check device and pairing\n",stderr);
                    break;
                }
                g_write_error_reported.store(false);
                i=j+1;
            }
            continue;
        }
        drain_until = GetTickCount64() + 1200;
        if (!write_all(port, batch, len)) {
            g_connected.store(false);
            if (!g_write_error_reported.exchange(true)) {
                std::fprintf(stderr, "\n[serial] write failed; ESP32 link disabled\n");
                std::fflush(stderr);
            }
        }
    }
    return 0;
}

} // namespace

bool esp32_serial_connect()
{
    if (g_connected.load()) {
        return true;
    }

    if (!g_queue_lock_ready) {
        InitializeCriticalSection(&g_queue_lock);
        g_queue_lock_ready = true;
    }
    if (!g_rx_lock_ready) {
        InitializeCriticalSection(&g_rx_lock);
        g_rx_lock_ready = true;
    }

    EnterCriticalSection(&g_queue_lock);
    clear_queue_locked();
    LeaveCriticalSection(&g_queue_lock);
    g_write_error_reported.store(false);

    if (g_stop_event == nullptr) {
        g_stop_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    }
    if (g_data_event == nullptr) {
        g_data_event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    }
    if (g_stop_event == nullptr || g_data_event == nullptr) {
        std::fputs("[serial] cannot create events\n", stderr);
        return false;
    }

    int mode=wireless::open();
    if (mode<0) {
        std::fputs("[Wi-Fi] cannot open profile; reconfigure in WebUI\n",stderr);
        return false;
    }
    if (mode==1) {
        wifi=true;
        next_wifi_poll.store(0);
        poll_requested.store(false);
        g_writer=CreateThread(nullptr,0,writer_thread,nullptr,0,nullptr);
        if (!g_writer) { wireless::close(); wifi=false; return false; }
        g_connected.store(true);
        std::puts("[Wi-Fi] wireless transport ready");
        esp32_serial_send_line("cn:esp");
        return true;
    }
    std::vector<std::wstring> ports = list_serial_ports();
    if (ports.empty()) {
        std::puts("[serial] no COM ports found");
        return false;
    }

    std::stable_partition(ports.begin(), ports.end(), [](const std::wstring &name) {
        return pp_active(name.c_str()) != 0;
    });
    for (const std::wstring &name : ports) {
        std::printf("[serial] probe %s ... ", to_utf8(name).c_str());
        std::fflush(stdout);

        HANDLE port = INVALID_HANDLE_VALUE;
        if (!open_port(name, &port)) {
            std::puts("cannot open (busy or unavailable)");
            continue;
        }

        if (!handshake(port)) {
            pp_close(port);
            std::puts("no \"bk:esp\"");
            continue;
        }

        g_port = port;
        g_connected.store(true);
        if (g_rx_lock_ready) {
            EnterCriticalSection(&g_rx_lock);
            g_rx.clear();
            LeaveCriticalSection(&g_rx_lock);
        }
        std::puts(pp_bus.history->peer[0].pid ? "bk:esp (shared with Assistant)" : "bk:esp");
        std::printf("[serial] ESP32 bound on %s\n", to_utf8(name).c_str());
        std::fflush(stdout);

        g_writer = CreateThread(nullptr, 0, writer_thread, port, 0, nullptr);
        if (g_writer == nullptr) {
            std::fprintf(stderr, "[serial] writer thread create failed (%lu)\n",
                         static_cast<unsigned long>(GetLastError()));
            g_connected.store(false);
            pp_close(g_port);
            g_port = INVALID_HANDLE_VALUE;
            return false;
        }
        SetThreadPriority(g_writer, THREAD_PRIORITY_BELOW_NORMAL);
        return true;
    }

    std::puts("[serial] ESP32 not found; keyboard monitor continues without serial");
    return false;
}

bool esp32_serial_send_line(const char *line)
{
    if (!g_connected.load() || !g_queue_lock_ready || line == nullptr) {
        return false;
    }

    int len = static_cast<int>(strlen(line));
    if (len > kLineMax - 2) {
        len = kLineMax - 2;
    }

    EnterCriticalSection(&g_queue_lock);
    if (g_count >= kLineCount) {
        /* 队列满：丢最旧的一条，保证键盘回调永不阻塞 */
        g_head = (g_head + 1) % kLineCount;
        g_count--;
        g_dropped++;
    }
    char *dst = g_lines[g_tail];
    memcpy(dst, line, static_cast<size_t>(len));
    dst[len] = '\n';
    dst[len + 1] = '\0';
    g_tail = (g_tail + 1) % kLineCount;
    g_count++;
    LeaveCriticalSection(&g_queue_lock);

    SetEvent(g_data_event);
    return true;
}

bool esp32_serial_is_connected()
{
    return g_connected.load();
}

bool esp32_serial_read_line(char *buf, int cap, int timeout_ms)
{
    if (!g_connected.load() || !g_rx_lock_ready || buf == nullptr || cap <= 0 ||
        (!wifi && g_port == INVALID_HANDLE_VALUE)) {
        return false;
    }
    const uint64_t start = GetTickCount64();
    char tmp[512];
    for (;;) {
        EnterCriticalSection(&g_rx_lock);
        const size_t pos = g_rx.find('\n');
        if (pos != std::string::npos) {
            size_t n = pos;
            if (n > static_cast<size_t>(cap - 1)) {
                n = static_cast<size_t>(cap - 1);
            }
            memcpy(buf, g_rx.data(), n);
            buf[n] = '\0';
            if (n > 0 && buf[n - 1] == '\r') {
                buf[n - 1] = '\0';
            }
            g_rx.erase(0, pos + 1);
            LeaveCriticalSection(&g_rx_lock);
            if (strncmp(buf, "cfg:", 4) == 0) continue;
            return true;
        }
        LeaveCriticalSection(&g_rx_lock);

        if (wifi) {
            // Only poll while a plugin is actively waiting for a reply.
            // Network calls stay on the writer, including for zero-timeout reads.
            ULONGLONG now=GetTickCount64(), due=next_wifi_poll.load();
            if (now>=due && next_wifi_poll.compare_exchange_strong(due,now+120)) {
                poll_requested.store(true);
                SetEvent(g_data_event);
            }
            if (!timeout_ms || (timeout_ms>0 && now-start>=uint64_t(timeout_ms))) return false;
            Sleep(10);
            continue;
        }
        DWORD got = 0;
        if (!pp_read(g_port, tmp, sizeof(tmp), &got)) {
            return false;
        }
        if (got > 0) {
            EnterCriticalSection(&g_rx_lock);
            if (g_rx.size() + got > 4096) {
                g_rx.erase(0, g_rx.size() + got - 4096);
            }
            g_rx.append(tmp, got);
            LeaveCriticalSection(&g_rx_lock);
            continue;
        }
        if (timeout_ms == 0) {
            return false;
        }
        if (timeout_ms > 0 &&
            static_cast<int>(GetTickCount64() - start) >= timeout_ms) {
            return false;
        }
        Sleep(1);
    }
}

void esp32_serial_disconnect()
{
    g_connected.store(false);

    if (g_stop_event != nullptr) {
        SetEvent(g_stop_event);
    }
    if (g_data_event != nullptr) {
        SetEvent(g_data_event);
    }
    if (g_writer != nullptr) {
        WaitForSingleObject(g_writer, INFINITE);
        CloseHandle(g_writer);
        g_writer = nullptr;
    }
    if (wifi) { wireless::close(); wifi=false; }
    if (g_port != INVALID_HANDLE_VALUE) {
        pp_close(g_port);
        g_port = INVALID_HANDLE_VALUE;
    }
    if (g_stop_event != nullptr) {
        CloseHandle(g_stop_event);
        g_stop_event = nullptr;
    }
    if (g_data_event != nullptr) {
        CloseHandle(g_data_event);
        g_data_event = nullptr;
    }

    if (g_queue_lock_ready) {
        EnterCriticalSection(&g_queue_lock);
        clear_queue_locked();
        LeaveCriticalSection(&g_queue_lock);
    }
    if (g_rx_lock_ready) {
        EnterCriticalSection(&g_rx_lock);
        g_rx.clear();
        LeaveCriticalSection(&g_rx_lock);
    }
}
