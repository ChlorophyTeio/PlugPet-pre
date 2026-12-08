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

namespace {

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
    HANDLE port = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                              OPEN_EXISTING, 0, nullptr);
    if (port == INVALID_HANDLE_VALUE) {
        return false;
    }

    DCB dcb = {};
    dcb.DCBlength = sizeof(dcb);
    if (!GetCommState(port, &dcb)) {
        CloseHandle(port);
        return false;
    }

    dcb.BaudRate = CBR_115200;
    dcb.ByteSize = 8;
    dcb.Parity = NOPARITY;
    dcb.StopBits = ONESTOPBIT;
    dcb.fBinary = TRUE;
    dcb.fParity = FALSE;
    dcb.fOutxCtsFlow = FALSE;
    dcb.fOutxDsrFlow = FALSE;
    dcb.fDtrControl = DTR_CONTROL_DISABLE;   /* 不要因为打开端口复位 ESP32 */
    dcb.fDsrSensitivity = FALSE;
    dcb.fOutX = FALSE;
    dcb.fInX = FALSE;
    dcb.fRtsControl = RTS_CONTROL_DISABLE;
    dcb.fAbortOnError = FALSE;

    if (!SetCommState(port, &dcb)) {
        CloseHandle(port);
        return false;
    }
    EscapeCommFunction(port, CLRDTR);
    EscapeCommFunction(port, CLRRTS);
    SetupComm(port, 4096, 4096);

    COMMTIMEOUTS timeouts = {};
    timeouts.ReadIntervalTimeout = MAXDWORD;          /* ReadFile 立即返回 */
    timeouts.ReadTotalTimeoutMultiplier = MAXDWORD;
    timeouts.ReadTotalTimeoutConstant = 0;
    timeouts.WriteTotalTimeoutMultiplier = 0;
    timeouts.WriteTotalTimeoutConstant = 500;
    SetCommTimeouts(port, &timeouts);

    PurgeComm(port, PURGE_RXCLEAR | PURGE_TXCLEAR);
    *out = port;
    return true;
}

bool write_all(HANDLE port, const char *data, int len)
{
    int offset = 0;
    while (offset < len) {
        DWORD written = 0;
        if (!WriteFile(port, data + offset, static_cast<DWORD>(len - offset),
                       &written, nullptr) || written == 0) {
            return false;
        }
        offset += static_cast<int>(written);
    }
    return true;
}

// 反复发送 "cn:esp"，在超时前从 RX 流里找 "bk:esp"。
bool handshake(HANDLE port)
{
    std::string received;
    DWORD start = GetTickCount();
    DWORD next_send = start;

    PurgeComm(port, PURGE_RXCLEAR | PURGE_TXCLEAR);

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
        if (!ReadFile(port, buffer, sizeof(buffer), &got, nullptr)) {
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

DWORD WINAPI writer_thread(LPVOID param)
{
    HANDLE port = static_cast<HANDLE>(param);
    char batch[kBatchMax];
    HANDLE waits[2] = { g_stop_event, g_data_event };

    while (true) {
        DWORD wr = WaitForMultipleObjects(2, waits, FALSE, INFINITE);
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
        if (len == 0) {
            continue;
        }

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

    std::vector<std::wstring> ports = list_serial_ports();
    if (ports.empty()) {
        std::puts("[serial] no COM ports found");
        return false;
    }

    for (const std::wstring &name : ports) {
        std::printf("[serial] probe %s ... ", to_utf8(name).c_str());
        std::fflush(stdout);

        HANDLE port = INVALID_HANDLE_VALUE;
        if (!open_port(name, &port)) {
            std::puts("cannot open (busy or unavailable)");
            continue;
        }

        if (!handshake(port)) {
            CloseHandle(port);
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
        std::puts("bk:esp");
        std::printf("[serial] ESP32 bound on %s\n", to_utf8(name).c_str());
        std::fflush(stdout);

        g_writer = CreateThread(nullptr, 0, writer_thread, port, 0, nullptr);
        if (g_writer == nullptr) {
            std::fprintf(stderr, "[serial] writer thread create failed (%lu)\n",
                         static_cast<unsigned long>(GetLastError()));
            g_connected.store(false);
            CloseHandle(g_port);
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
        g_port == INVALID_HANDLE_VALUE) {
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
            return true;
        }
        LeaveCriticalSection(&g_rx_lock);

        DWORD got = 0;
        if (!ReadFile(g_port, tmp, sizeof(tmp), &got, nullptr)) {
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
        WaitForSingleObject(g_writer, 1500);
        CloseHandle(g_writer);
        g_writer = nullptr;
    }
    if (g_port != INVALID_HANDLE_VALUE) {
        CloseHandle(g_port);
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
