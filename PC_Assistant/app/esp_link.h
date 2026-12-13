/*
 * app/esp_link.h -- PC_Assistant 的 ESP32 串口连接（真实测试）
 *
 * 与 PC_Monitor 相同的 115200 8N1 协议：打开 COM 口 → 发送 cn:esp →
 * 等待 bk:esp。连接后，监控助手的“节点仿真”可把插件产生的 ml 指令
 * 直接发送到设备，用于真机验证。
 */
#ifndef PC_ASSISTANT_ESP_LINK_H
#define PC_ASSISTANT_ESP_LINK_H

#include <stddef.h>
#include <stdint.h>
#include <wchar.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 打开串口（port 例如 L"COM6"）；成功返回 1。不执行握手。 */
int esp_link_open(const wchar_t *port, char *err, size_t err_cap);

/* 自动扫描 COM 口：先用 preferred（可为空），再 COM1..COM32；
 * 对每个口发送 cn:esp 并等待 bk:esp。成功时保持连接。 */
int esp_link_connect_auto(const wchar_t *preferred, char *msg,
                          size_t msg_cap);

/* 关闭串口（不发送任何指令）。 */
void esp_link_close(void);

int esp_link_is_open(void);
int esp_link_shared(void);

/* 当前串口名（未连接时返回空串）。 */
const wchar_t *esp_link_port(void);

/* 发送一行（自动追加 '\n'）。返回 1 成功。 */
int esp_link_send_line(const char *line);

/* 在已打开的串口上执行 cn:esp → bk:esp 握手。成功返回 1。 */
int esp_link_handshake(char *msg, size_t msg_cap);

/* 指定总超时的握手（自动扫描时用较短超时）。 */
int esp_link_handshake_ms(char *msg, size_t msg_cap, int total_ms);

/* 读一行，timeout_ms 内没有完整行返回 0。0 只检查已到达的数据。
 * 触摸应答由连接层缓存，普通串口消费者继续读取其它应答。 */
int esp_link_read_line(char *buf, size_t cap, int timeout_ms);
void esp_link_observe_lines(void (*observer)(const char *));

int esp_link_valid_com(const wchar_t *name);
int esp_link_probe(const wchar_t *port, char *msg, size_t msg_cap, int timeout_ms);
int esp_link_check(void);

enum { ESP_TOUCH_CHANNELS = 3 };

typedef struct {
        int gpio;
        uint32_t raw;
        uint32_t filtered;
        uint32_t baseline;
        int pressed;
        int press_pct;
        int release_pct;
} esp_touch_channel_t;

typedef struct {
        uint64_t received_ms;
        int press_pct;
        int release_pct;
        int direction;
        int per_channel;
        esp_touch_channel_t channels[ESP_TOUCH_CHANNELS];
} esp_touch_sample_t;

const esp_touch_sample_t *esp_link_touch_latest(void);

#ifdef __cplusplus
}
#endif

#endif
