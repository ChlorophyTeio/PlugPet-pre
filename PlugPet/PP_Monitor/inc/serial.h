#pragma once

// 扫描所有可用 COM 口：逐个发送 "cn:esp"，收到 "bk:esp" 应答的端口
// 视为 ESP32。成功时保持端口打开并启动后台写线程，返回 true。
bool esp32_serial_connect();

// 线程安全地排队一条串口指令（宿主会追加 '\n'）。不阻塞，可在键盘钩子
// 回调里调用。返回 false 表示未连接或队列已满。
bool esp32_serial_send_line(const char *line);

// 是否已绑定 ESP32。
bool esp32_serial_is_connected();

// 读取一行 ESP32 返回（不含 CR/LF）。timeout_ms=0 立即返回。
// 供 behaviors 的 wait_serial 使用；只在服务线程调用。
bool esp32_serial_read_line(char *buf, int cap, int timeout_ms);

// 停止写线程并关闭串口。可重复调用。
void esp32_serial_disconnect();
