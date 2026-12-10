/*
 * app/esp_link.c -- Win32 串口连接 + cn:esp/bk:esp 握手
 */
#include "esp_link.h"

#include <windows.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static HANDLE s_port = INVALID_HANDLE_VALUE;
static wchar_t s_port_name[64];
static char s_rx[4096];
static int s_rx_len;
static esp_touch_sample_t s_touch_sample;
static void (*s_line_observer)(const char *);

void esp_link_observe_lines(void (*observer)(const char *))
{
        s_line_observer = observer;
}

static void rx_clear(void)
{
        s_rx_len = 0;
}

int esp_link_is_open(void)
{
        return s_port != INVALID_HANDLE_VALUE;
}

const wchar_t *esp_link_port(void)
{
        return s_port_name;
}

int esp_link_send_line(const char *line)
{
        char buf[1024];
        size_t len;
        DWORD written;
        size_t off = 0;

        if (!esp_link_is_open() || line == NULL) {
                return 0;
        }
        len = strlen(line);
        if (len > sizeof(buf) - 2) {
                len = sizeof(buf) - 2;
        }
        memcpy(buf, line, len);
        if (len == 0 || buf[len - 1] != '\n') {
                buf[len++] = '\n';
        }
        while (off < len) {
                if (!WriteFile(s_port, buf + off, (DWORD)(len - off), &written,
                               NULL)) {
                        return 0;
                }
                if (written == 0) {
                        return 0;
                }
                off += written;
        }
        return 1;
}

static void rx_push(const char *data, DWORD n)
{
        if ((int)n > (int)sizeof(s_rx) - s_rx_len) {
                /* 丢掉最旧数据，保持最新尾部。 */
                int drop = s_rx_len + (int)n - (int)sizeof(s_rx);
                if (drop >= s_rx_len) {
                        s_rx_len = 0;
                } else {
                        memmove(s_rx, s_rx + drop, (size_t)(s_rx_len - drop));
                        s_rx_len -= drop;
                }
        }
        if ((int)n > (int)sizeof(s_rx) - s_rx_len) {
                n = (DWORD)(sizeof(s_rx) - s_rx_len);
        }
        memcpy(s_rx + s_rx_len, data, n);
        s_rx_len += (int)n;
}

const esp_touch_sample_t *esp_link_touch_latest(void)
{
        return &s_touch_sample;
}

static int receive_touch_reply(const char *line)
{
        esp_touch_sample_t sample = { 0 };
        int used = 0;

        if (strncmp(line, "bk:touch,", 9) != 0) {
                return 0;
        }
        line += 9;
        if (sscanf(line, "%d,%d,%d%n", &sample.press_pct,
                   &sample.release_pct, &sample.direction, &used) != 3 ||
            sample.release_pct < 0 || sample.press_pct > 100 ||
            sample.press_pct <= sample.release_pct ||
            (sample.direction != 1 && sample.direction != -1)) {
                return 1;
        }
        line += used;
        for (int i = 0; i < ESP_TOUCH_CHANNELS; ++i) {
                esp_touch_channel_t *channel = &sample.channels[i];
                unsigned raw, filtered, baseline;

                if (sscanf(line, ",%d,%u,%u,%u,%d%n", &channel->gpio, &raw,
                           &filtered, &baseline, &channel->pressed, &used) != 5 ||
                    channel->gpio < 0 || channel->gpio > 48 ||
                    (channel->pressed != 0 && channel->pressed != 1)) {
                        return 1;
                }
                channel->raw = raw;
                channel->filtered = filtered;
                channel->baseline = baseline;
                line += used;
        }
        int extended = *line != '\0';
        for (int i = 0; i < ESP_TOUCH_CHANNELS; i++) {
                esp_touch_channel_t *channel = &sample.channels[i];
                channel->press_pct = sample.press_pct;
                channel->release_pct = sample.release_pct;
                if (extended) {
                        if (sscanf(line, ",%d,%d%n", &channel->press_pct,
                                   &channel->release_pct, &used) != 2 ||
                            channel->release_pct < 1 || channel->press_pct > 100 ||
                            channel->press_pct <= channel->release_pct) {
                                return 1;
                        }
                        line += used;
                }
        }
        sample.per_channel = extended;
        if (*line == '\0') {
                sample.received_ms = GetTickCount64();
                s_touch_sample = sample;
        }
        return 1;
}

static int rx_take_line(char *buf, size_t cap)
{
        char *end = memchr(s_rx, '\n', s_rx_len);
        if (!end) {
                return 0;
        }
        size_t len = (size_t)(end - s_rx);
        size_t copied = len < cap ? len : cap - 1;
        memcpy(buf, s_rx, copied);
        if (copied && buf[copied - 1] == '\r') {
                --copied;
        }
        buf[copied] = '\0';
        s_rx_len -= (int)(len + 1);
        memmove(s_rx, end + 1, (size_t)s_rx_len);
        return 1;
}

int esp_link_read_line(char *buf, size_t cap, int timeout_ms)
{
        ULONGLONG start = GetTickCount64();
        char tmp[512];
        int polled = 0;

        if (cap == 0) {
                return 0;
        }
        buf[0] = '\0';
        for (;;) {
                DWORD limit = sizeof(tmp);
                DWORD n = 0;

                if (rx_take_line(buf, cap)) {
                        if (s_line_observer) s_line_observer(buf);
                        if (!receive_touch_reply(buf)) {
                                return 1;
                        }
                        buf[0] = '\0';
                        continue;
                }
                if (!esp_link_is_open()) {
                        return 0;
                }
                if (timeout_ms == 0) {
                        COMSTAT status;
                        DWORD errors;

                        if (polled++ || !ClearCommError(s_port, &errors, &status) ||
                            !status.cbInQue) {
                                return 0;
                        }
                        if (status.cbInQue < limit) {
                                limit = status.cbInQue;
                        }
                } else if (timeout_ms > 0 &&
                           GetTickCount64() - start >= (ULONGLONG)timeout_ms) {
                        return 0;
                }
                if (ReadFile(s_port, tmp, limit, &n, NULL) && n) {
                        rx_push(tmp, n);
                } else if (timeout_ms != 0) {
                        Sleep(5);
                }
        }
}

int esp_link_open(const wchar_t *port, char *err, size_t err_cap)
{
        wchar_t path[128];
        DCB dcb;
        COMMTIMEOUTS to;

        if (err && err_cap) {
                err[0] = '\0';
        }
        esp_link_close();
        if (port == NULL || port[0] == L'\0') {
                if (err) snprintf(err, err_cap, "串口名为空");
                return 0;
        }
        if (wcsncmp(port, L"\\\\.\\", 4) == 0) {
                wcsncpy(path, port, 127);
        } else if (wcsncmp(port, L"\\\\?\\", 4) == 0) {
                wcsncpy(path, port, 127);
        } else {
                swprintf(path, 128, L"\\\\.\\%ls", port);
        }
        path[127] = L'\0';

        s_port = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, 0, NULL,
                             OPEN_EXISTING, 0, NULL);
        if (s_port == INVALID_HANDLE_VALUE) {
                if (err) {
                        snprintf(err, err_cap, "无法打开 %ls（error %lu）", port,
                                 (unsigned long)GetLastError());
                }
                return 0;
        }
        SetupComm(s_port, 16384, 16384);

        memset(&dcb, 0, sizeof(dcb));
        dcb.DCBlength = sizeof(dcb);
        if (!GetCommState(s_port, &dcb)) {
                if (err) snprintf(err, err_cap, "GetCommState 失败");
                esp_link_close();
                return 0;
        }
        dcb.BaudRate = CBR_115200;
        dcb.ByteSize = 8;
        dcb.Parity = NOPARITY;
        dcb.StopBits = ONESTOPBIT;
        dcb.fBinary = TRUE;
        dcb.fParity = FALSE;
        dcb.fOutxCtsFlow = FALSE;
        dcb.fOutxDsrFlow = FALSE;
        dcb.fDtrControl = DTR_CONTROL_DISABLE;
        dcb.fDsrSensitivity = FALSE;
        dcb.fRtsControl = RTS_CONTROL_DISABLE;
        dcb.fOutX = FALSE;
        dcb.fInX = FALSE;
        if (!SetCommState(s_port, &dcb)) {
                if (err) snprintf(err, err_cap, "SetCommState 失败");
                esp_link_close();
                return 0;
        }

        memset(&to, 0, sizeof(to));
        to.ReadIntervalTimeout = 20;
        to.ReadTotalTimeoutMultiplier = 0;
        to.ReadTotalTimeoutConstant = 20;
        to.WriteTotalTimeoutMultiplier = 0;
        to.WriteTotalTimeoutConstant = 500;
        SetCommTimeouts(s_port, &to);
        PurgeComm(s_port, PURGE_RXCLEAR | PURGE_TXCLEAR);
        rx_clear();

        wcsncpy(s_port_name, port, 63);
        s_port_name[63] = L'\0';
        if (err && err_cap) {
                snprintf(err, err_cap, "已打开 %ls", port);
        }
        return 1;
}

void esp_link_close(void)
{
        if (s_port != INVALID_HANDLE_VALUE) {
                PurgeComm(s_port, PURGE_RXCLEAR | PURGE_TXCLEAR);
                CloseHandle(s_port);
                s_port = INVALID_HANDLE_VALUE;
        }
        s_port_name[0] = L'\0';
        rx_clear();
        memset(&s_touch_sample, 0, sizeof(s_touch_sample));
}

int esp_link_handshake_ms(char *msg, size_t msg_cap, int total_ms)
{
        ULONGLONG start;
        char line[256];

        if (!esp_link_is_open()) {
                if (msg && msg_cap) snprintf(msg, msg_cap, "串口未打开");
                return 0;
        }
        if (total_ms < 200) {
                total_ms = 200;
        }
        PurgeComm(s_port, PURGE_RXCLEAR);
        rx_clear();
        start = GetTickCount64();
        while ((int)(GetTickCount64() - start) < total_ms) {
                ULONGLONG probe;
                if (!esp_link_send_line("cn:esp")) {
                        if (msg && msg_cap) snprintf(msg, msg_cap, "发送失败");
                        return 0;
                }
                probe = GetTickCount64();
                while ((int)(GetTickCount64() - probe) < 220 &&
                       (int)(GetTickCount64() - start) < total_ms) {
                        if (esp_link_read_line(line, sizeof(line), 40)) {
                                if (strcmp(line, "bk:esp") == 0 ||
                                    strcmp(line, "bk esp") == 0) {
                                        if (msg && msg_cap) {
                                                snprintf(msg, msg_cap,
                                                         "已连接 %ls",
                                                         s_port_name);
                                        }
                                        return 1;
                                }
                        }
                }
                Sleep(20);
        }
        if (msg && msg_cap) {
                snprintf(msg, msg_cap, "握手超时（未收到 bk:esp）");
        }
        return 0;
}

int esp_link_handshake(char *msg, size_t msg_cap)
{
        return esp_link_handshake_ms(msg, msg_cap, 1600);
}

int esp_link_valid_com(const wchar_t *name)
{
        if (_wcsnicmp(name, L"COM", 3) != 0 ||
            name[3] < L'1' || name[3] > L'9') {
                return 0;
        }
        size_t digits = wcsspn(name + 3, L"0123456789");
        return digits <= 9 && name[3 + digits] == L'\0';
}

int esp_link_probe(const wchar_t *port, char *msg, size_t msg_cap, int timeout_ms)
{
        if (esp_link_open(port, msg, msg_cap) &&
            esp_link_handshake_ms(msg, msg_cap, timeout_ms)) {
                return 1;
        }
        esp_link_close();
        return 0;
}

int esp_link_check(void)
{
        COMSTAT status;
        DWORD errors;
        if (!esp_link_is_open() || ClearCommError(s_port, &errors, &status)) {
                return 1;
        }
        esp_link_close();
        return 0;
}

int esp_link_connect_auto(const wchar_t *preferred, char *msg, size_t msg_cap)
{
        if (preferred && esp_link_valid_com(preferred) &&
            esp_link_probe(preferred, msg, msg_cap, 600)) {
                return 1;
        }

        DWORD capacity = 4096;
        wchar_t *ports = NULL;
        for (; capacity <= 65536; capacity *= 2) {
                ports = malloc(capacity * sizeof(*ports));
                if (!ports) {
                        break;
                }
                if (QueryDosDeviceW(NULL, ports, capacity)) {
                        break;
                }
                DWORD error = GetLastError();
                free(ports);
                ports = NULL;
                if (error != ERROR_INSUFFICIENT_BUFFER) {
                        break;
                }
        }
        int found = 0;
        if (ports) {
                for (const wchar_t *port = ports; *port; port += wcslen(port) + 1) {
                        if (esp_link_valid_com(port) &&
                            (!preferred || _wcsicmp(port, preferred) != 0) &&
                            esp_link_probe(port, msg, msg_cap, 600)) {
                                found = 1;
                                break;
                        }
                }
                free(ports);
        }
        if (!found && msg && msg_cap) {
                snprintf(msg, msg_cap, "未发现响应的 ESP32，可手动输入 COM 口后重试");
        }
        return found;
}
