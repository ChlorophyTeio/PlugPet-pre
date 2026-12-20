#include "network.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <stdatomic.h>
#include <time.h>
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_sntp.h"
#include "esp_http_server.h"
#include "esp_ota_ops.h"
#include "esp_app_desc.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "nvs_flash.h"
#include "mbedtls/md.h"
#include "mbedtls/sha256.h"
#include "mbedtls/constant_time.h"

#define PROFILE_COUNT 3
typedef struct { char name[33], pass[64]; } profile_t;
typedef struct {
    profile_t profiles[PROFILE_COUNT];
    uint8_t key[32];
    int zone;
    bool disabled, manual;
} settings_t;
static settings_t cfg = {.zone = 480};
static nvs_handle_t store;
static QueueHandle_t commands;
static esp_netif_t *iface;
static atomic_bool online, synced;
static atomic_int reason;
static bool started, ntp;
static int current, attempts;
static int64_t retry;
static httpd_handle_t server;
static uint8_t challenge[16];
static int64_t expires;
static SemaphoreHandle_t key_lock;
static bool paired(void) {
    static const uint8_t zero[32];
    return memcmp(cfg.key, zero, 32) != 0;
}
static void hex(const uint8_t *p, size_t n, char *out) {
    const char digits[] = "0123456789abcdef";
    while (n--) {
        *out++ = digits[*p >> 4];
        *out++ = digits[*p++ & 15];
    }
    *out = 0;
}
static bool decode(const char *str, void *dst, size_t n) {
    const char digits[] = "0123456789abcdef";
    if (strlen(str) != n*2) return false;
    uint8_t *out = dst;
    while (n--) {
        const char *a = strchr(digits, *str++), *b = strchr(digits, *str++);
        if (!a || !b) return false;
        *out++ = (a-digits)*16 + (b-digits);
    }
    return true;
}

// Possession of the USB-provisioned key authorizes exactly one image and nonce.
// Verify before erasing the inactive slot, then hash the received bytes again.
static esp_err_t update(httpd_req_t *r) {
    httpd_resp_set_hdr(r, "Access-Control-Allow-Origin", "*");
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    if (r->method == HTTP_OPTIONS) {
        httpd_resp_set_hdr(r, "Access-Control-Allow-Methods", "GET,POST,OPTIONS");
        httpd_resp_set_hdr(r, "Access-Control-Allow-Headers", "Content-Type");
        return httpd_resp_send(r, NULL, 0);
    }
    if (r->method == HTTP_GET) {
        char text[33];
        esp_fill_random(challenge, sizeof(challenge));
        expires = esp_timer_get_time() + 60000000;
        hex(challenge, 16, text);
        return httpd_resp_sendstr(r, text);
    }
    uint8_t proof[48], supplied[32], expected[32];
    char header[129];
    if (r->content_len < 130 || expires <= esp_timer_get_time())
        return httpd_resp_send_err(r, HTTPD_403_FORBIDDEN, "expired");
    int pos = 0;
    while (pos < 128) {
        int got = httpd_req_recv(r, header+pos, 128-pos);
        if (got <= 0) return ESP_FAIL;
        pos += got;
    }
    header[128] = 0;
    if (!decode(header+64, supplied, 32)) return ESP_FAIL;
    header[64] = 0;
    memcpy(proof, challenge, 16);
    if (!decode(header, proof+16, 32)) return ESP_FAIL;
    xSemaphoreTake(key_lock, portMAX_DELAY);
    bool ok = paired() && !mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256),
        cfg.key, 32, proof, sizeof(proof), expected);
    xSemaphoreGive(key_lock);
    if (!ok || mbedtls_ct_memcmp(expected, supplied, 32))
        return httpd_resp_send_err(r, HTTPD_403_FORBIDDEN, "pairing required");
    expires = 0;
    const esp_partition_t *part = esp_ota_get_next_update_partition(NULL);
    size_t left = r->content_len - 128;
    esp_ota_handle_t handle;
    if (!part || left > part->size || esp_ota_begin(part, left, &handle) != ESP_OK)
        return httpd_resp_send_err(r, HTTPD_400_BAD_REQUEST, "slot unavailable");
    mbedtls_sha256_context sha;
    mbedtls_sha256_init(&sha);
    ok = !mbedtls_sha256_starts(&sha, 0);
    uint8_t buf[1024];
    while (ok && left) {
        int n = httpd_req_recv(r, (char *)buf, left > sizeof(buf) ? sizeof(buf) : left);
        ok = n > 0 && !mbedtls_sha256_update(&sha, buf, n) && esp_ota_write(handle, buf, n) == ESP_OK;
        if (ok) left -= n;
    }
    ok = ok && !mbedtls_sha256_finish(&sha, expected) && !memcmp(expected, proof+16, 32);
    mbedtls_sha256_free(&sha);
    if (!ok) {
        esp_ota_abort(handle);
        return httpd_resp_send_err(r, HTTPD_400_BAD_REQUEST, "transfer failed");
    }
    esp_app_desc_t desc;
    if (esp_ota_end(handle) != ESP_OK || esp_ota_get_partition_description(part, &desc) != ESP_OK ||
        strncmp(desc.project_name, esp_app_get_description()->project_name, sizeof(desc.project_name)) ||
        strncmp(desc.version, "ppnet-", 6) || esp_ota_set_boot_partition(part) != ESP_OK)
        return httpd_resp_send_err(r, HTTPD_400_BAD_REQUEST, "invalid PlugPet firmware");
    httpd_resp_sendstr(r, "reboot");
    vTaskDelay(pdMS_TO_TICKS(600));
    esp_restart();
    return ESP_OK;
}
static void serve(void) {
    if (server || !paired()) return;
    httpd_config_t opt = HTTPD_DEFAULT_CONFIG();
    opt.stack_size = 8192;
    opt.recv_wait_timeout = 5;
    opt.lru_purge_enable = true;
    if (httpd_start(&server, &opt) != ESP_OK) { puts("net:error,http"); return; }
    httpd_uri_t route = {.uri="/ota", .method=HTTP_GET, .handler=update};
    httpd_register_uri_handler(server, &route);
    route.method = HTTP_POST;
    httpd_register_uri_handler(server, &route);
    route.method = HTTP_OPTIONS;
    httpd_register_uri_handler(server, &route);
}
static bool save(void) {
    if (nvs_set_blob(store, "settings", &cfg, sizeof(cfg)) || nvs_commit(store)) {
        puts("net:error,nvs");
        return false;
    }
    return true;
}
static void on_time(struct timeval *tv) { synced = true; puts("net:time,sntp"); }
bool network_time_valid(void) { return synced; }
static void timezone_apply(void) {
    char tz[32];
    snprintf(tz, sizeof(tz), "UTC%c%d:%02d", cfg.zone >= 0 ? '-' : '+', abs(cfg.zone)/60, abs(cfg.zone)%60);
    setenv("TZ", tz, 1);
    tzset();
}
static void event(void *arg, esp_event_base_t base, int32_t id, void *data) {
    if (base == IP_EVENT) { online = true; reason = 0; }
    else if (id == WIFI_EVENT_STA_DISCONNECTED) {
        online = false;
        reason = ((wifi_event_sta_disconnected_t*)data)->reason;
    }
}
static void status(void) {
    esp_netif_ip_info_t ip = {0};
    wifi_ap_record_t ap = {0};
    char name[65];
    if (online) {
        esp_netif_get_ip_info(iface, &ip);
        esp_wifi_sta_get_ap_info(&ap);
    }
    const char *s = online ? (char *)ap.ssid : cfg.profiles[current].name;
    hex((const uint8_t*)s, strnlen(s,32), name);
    printf("net:state,%s,%s," IPSTR ",%d,%d,%d,%d,%d,%d,%s,%s\n",
        cfg.disabled ? "off" : online ? "online" : *s ? "retry" : "idle",
        name, IP2STR(&ip.ip), ap.rssi, reason, cfg.zone, !cfg.manual, synced, paired(),
        esp_app_get_description()->version, esp_ota_get_running_partition()->label);
}
static void reset_link(void) {
    online = false;
    if (started) esp_wifi_disconnect();
    current = attempts = 0;
    retry = esp_timer_get_time()+500000;
}
static bool radio(void) {
    if (started) return true;
    started = esp_wifi_start() == ESP_OK;
    if (!started) puts("net:error,start");
    return started;
}
static void scan(void) {
    if (!radio()) return;
    if (!online) esp_wifi_disconnect();
    if (esp_wifi_scan_start(NULL, true)) { puts("net:error,scan"); return; }
    uint16_t n = 20;
    wifi_ap_record_t *list = calloc(n, sizeof(*list));
    if (!list || esp_wifi_scan_get_ap_records(&n, list)) {
        esp_wifi_clear_ap_list();
        free(list);
        puts("net:error,scan");
        return;
    }
    for (int i = 0; i < n; ++i) {
        char name[65];
        hex(list[i].ssid, strnlen((char*)list[i].ssid,32), name);
        printf("net:ap,%s,%d,%d\n", name, list[i].rssi, list[i].authmode);
    }
    free(list);
    puts("net:done");
}
static void command(char *s) {
    if (!strcmp(s,"scan")) scan();
    else if (!strcmp(s,"off") || !strcmp(s,"on") || !strcmp(s,"forget")) {
        if (!strcmp(s,"forget")) memset(cfg.profiles,0,sizeof(cfg.profiles));
        cfg.disabled = strcmp(s,"on") != 0;
        save();
        reset_link();
    } else if (!strncmp(s,"join,",5)) {
        char *pass = strchr(s+5, ',');
        if (!pass) goto bad;
        *pass++ = 0;
        profile_t p = {0};
        size_t n = strlen(s+5)/2, m = strlen(pass)/2;
        if (!n || n>32 || m>63 || (m && m<8) || !decode(s+5,p.name,n) ||
            !decode(pass,p.pass,m) || strlen(p.name)!=n || strlen(p.pass)!=m) goto bad;
        int idx = 0;
        while (idx<PROFILE_COUNT-1 && strcmp(cfg.profiles[idx].name,p.name)) ++idx;
        memmove(cfg.profiles+1, cfg.profiles, idx*sizeof(p));
        cfg.profiles[0] = p;
        cfg.disabled = false;
        save();
        reset_link();
    } else if (!strncmp(s,"clock,",6)) {
        int zone, enabled;
        if (sscanf(s+6,"%d,%d",&zone,&enabled)!=2 || zone < -720 || zone>840) goto bad;
        cfg.zone = zone;
        cfg.manual = !enabled;
        if (ntp) esp_sntp_stop();
        ntp = false;
        synced = false;
        timezone_apply();
        save();
    } else if (!strncmp(s,"pair,",5)) {
        uint8_t key[32];
        if (!decode(s+5,key,32)) goto bad;
        xSemaphoreTake(key_lock,portMAX_DELAY);
        memcpy(cfg.key,key,32);
        xSemaphoreGive(key_lock);
        if (save()) puts("net:paired");
    } else if (strcmp(s,"status")) goto bad;
    status();
    return;
bad:
    puts("net:error,argument");
}
static void network_task(void *arg) {
    char line[224];
    bool was_online = false;
    for (;;) {
        if (xQueueReceive(commands,line,pdMS_TO_TICKS(500))) {
            command(line);
            memset(line,0,sizeof(line));
        }
        if (cfg.disabled && started) {
            if (ntp) {
                esp_sntp_stop();
                ntp = false;
            }
            esp_wifi_stop();
            started = false;
        }
        if (was_online != online) {
            was_online = online;
            attempts = 0;
            retry = esp_timer_get_time()+1000000;
            status();
        }
        if (online && !cfg.disabled) {
            if (!cfg.manual && !ntp) {
                esp_sntp_setoperatingmode(SNTP_OPMODE_POLL);
                esp_sntp_setservername(0, "ntp.aliyun.com");
                esp_sntp_set_sync_interval(21600000);
                esp_sntp_set_time_sync_notification_cb(on_time);
                esp_sntp_init();
                ntp = true;
            }
            serve();
        } else if (!cfg.disabled && cfg.profiles[0].name[0] && esp_timer_get_time() >= retry) {
            int count = 1;
            while (count < PROFILE_COUNT && cfg.profiles[count].name[0]) ++count;
            current = attempts % count;
            profile_t *p = &cfg.profiles[current];
            wifi_config_t wifi = {0};
            memcpy(wifi.sta.ssid,p->name,32);
            memcpy(wifi.sta.password,p->pass,63);
            wifi.sta.threshold.authmode = p->pass[0] ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
            retry = esp_timer_get_time() + (int64_t)(10000000 << (attempts < 3 ? attempts : 3));
            ++attempts;
            if (!radio()) continue;
            esp_wifi_disconnect();
            if (esp_wifi_set_config(WIFI_IF_STA,&wifi) || esp_wifi_connect()) puts("net:error,connect");
        }
    }
}
void network_command(const char *line) {
    char cmd[224] = {0};
    if (!commands || strlcpy(cmd,line,sizeof(cmd)) >= sizeof(cmd) || !xQueueSend(commands,cmd,0))
        puts("net:error,busy");
}
static bool ready;
void network_start(void) {
    size_t n = sizeof(cfg);
    key_lock = xSemaphoreCreateMutex();
    if (!key_lock || nvs_flash_init() || nvs_open("plugnet",NVS_READWRITE,&store)) goto failed;
    if (nvs_get_blob(store,"settings",&cfg,&n) != ESP_OK || n != sizeof(cfg))
        cfg = (settings_t){.zone=480};
    timezone_apply();
    if (esp_netif_init() || esp_event_loop_create_default()) goto failed;
    iface = esp_netif_create_default_wifi_sta();
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    if (!iface || esp_wifi_init(&init) || esp_wifi_set_storage(WIFI_STORAGE_RAM) ||
        esp_wifi_set_mode(WIFI_MODE_STA) ||
        esp_event_handler_register(WIFI_EVENT,WIFI_EVENT_STA_DISCONNECTED,event,NULL) ||
        esp_event_handler_register(IP_EVENT,IP_EVENT_STA_GOT_IP,event,NULL)) goto failed;
    commands = xQueueCreate(4,224);
    if (commands && xTaskCreate(network_task,"network",6144,NULL,3,NULL)==pdPASS) {
        ready = true;
        status();
        return;
    }
failed:
    puts("net:error,init");
}
void network_health(bool healthy) {
    esp_ota_img_states_t state;
    if (esp_ota_get_state_partition(esp_ota_get_running_partition(),&state) == ESP_OK &&
        state == ESP_OTA_IMG_PENDING_VERIFY) {
        if (!healthy || !ready) esp_ota_mark_app_invalid_rollback_and_reboot();
        else if (esp_ota_mark_app_valid_cancel_rollback()==ESP_OK) puts("net:confirmed");
    }
}
