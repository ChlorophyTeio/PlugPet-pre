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
static atomic_int brightness = 100;
int network_brightness(void) { return brightness; }
static int rotation, mirror_override = 4, mirror_default;
void network_default_mirror(int mask) { __atomic_store_n(&mirror_default,mask,__ATOMIC_RELAXED); }
static int mirror_setting(void) { return __atomic_load_n(&mirror_override,__ATOMIC_RELAXED); }
int network_mirror(void) {
    int mask = mirror_setting();
    return mask == 4 ? __atomic_load_n(&mirror_default,__ATOMIC_RELAXED) : mask;
}
int network_rotation(void) { return __atomic_load_n(&rotation, __ATOMIC_RELAXED); }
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

// Possession of the paired device key authorizes exactly one image and nonce.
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
#include "mbedtls/gcm.h"
#include "lwip/sockets.h"
#include "esp_heap_caps.h"

// One WebUI and one Monitor reader. USB remains independent. Only mirror protocol output
// during an authenticated session, never raw UART input or ESP debug logs.
#define CAPACITY 16384
static QueueHandle_t inbox;
static SemaphoreHandle_t output_lock;
static char *output;
static uint8_t *reply_frame;
static size_t used[2];
static int64_t active_until[2];

void network_output(const char *data, size_t len) {
    if (!output_lock || !xSemaphoreTake(output_lock, pdMS_TO_TICKS(5))) return;
    for (int i=0; output && i<2; i++) {
        if (i==1 && len>=4 && !memcmp(data,"cfg:",4)) continue;
        if (active_until[i]<=esp_timer_get_time()) continue;
        char *dst=output+i*CAPACITY;
        if (used[i]+len>CAPACITY) {
            strcpy(dst,"\nnet:error,overflow\n");
            used[i]=strlen(dst);
        }
        if (len<=CAPACITY-used[i]) {
            memcpy(dst+used[i],data,len);
            used[i]+=len;
        }
    }
    xSemaphoreGive(output_lock);
}

bool network_read(char *line) {
    return inbox && xQueueReceive(inbox, line, 0);
}

static void discover(void) {
    static int fd = -1;
    if (fd < 0) {
        fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (fd < 0) return;
        struct sockaddr_in addr = {.sin_family=AF_INET, .sin_port=htons(38765)};
        if (bind(fd,(struct sockaddr *)&addr,sizeof(addr))) {
            close(fd);
            fd = -1;
            return;
        }
    }
    struct sockaddr_in peer;
    socklen_t len = sizeof(peer);
    char msg[32];
    int n = recvfrom(fd,msg,sizeof(msg),MSG_DONTWAIT,(struct sockaddr *)&peer,&len);
    if (n == 19 && !memcmp(msg,"PlugPet discover v2",19)) {
        uint8_t mac[6];
        if (esp_wifi_get_mac(WIFI_IF_STA,mac)) return;
        n = snprintf(msg,sizeof(msg),"PlugPet v2 %02X%02X%02X",mac[3],mac[4],mac[5]);
        sendto(fd,msg,n,0,(struct sockaddr *)&peer,len);
    }
}

// Independent challenges and reply cursors allow Monitor and the editor
// to share one device. Only httpd owns the frame buffers.
enum { WEB, MONITOR, FILES };
static struct { uint8_t token[16]; int64_t deadline; } sessions[3];
static uint8_t *frame;
static char *payload;
enum { FILE_IDLE, FILE_WAIT, FILE_RUNNING };
static atomic_int file_state;
static size_t file_len;

void network_files(size_t (*process)(char *,size_t,char *,size_t)) {
    int waiting=FILE_WAIT;
    if (!atomic_compare_exchange_strong(&file_state,&waiting,FILE_RUNNING)) return;
    file_len=process(payload,file_len,(char *)reply_frame+12,CAPACITY);
    file_state=FILE_IDLE;
}

#include "esp32s3/rom/tjpgd.h"

// httpd decodes into the back buffer while sys_render flushes the front.
// The LVGL framebuffer remains untouched so stopping restores the desktop.
#define CAST_MAX 65536
typedef struct {
    uint8_t wire[CAST_MAX+28], jpeg[CAST_MAX], work[8192];
    uint16_t pixels[2][240*240];
    // Optional PPA0 + 2-bit alpha (four pixels per byte, low bits first) + JPEG.
    uint8_t alpha[2][240*240/4];
    bool keyed[2];
    size_t pos, size;
    int back;
} cast_t;
static cast_t *cast;
static SemaphoreHandle_t cast_lock;
static _Atomic(SemaphoreHandle_t) cast_ready;
static atomic_uint skipped;

unsigned network_cast_skipped(void) { return skipped; }

// Binary notification coalesces arrivals. Timeout keeps rotation and expiry responsive.
void network_cast_wait(unsigned ms) {
    SemaphoreHandle_t ready_sem = cast_ready;
    if (ready_sem) xSemaphoreTake(ready_sem, pdMS_TO_TICKS(ms));
    else vTaskDelay(pdMS_TO_TICKS(ms));
}
static int64_t cast_until;
static bool fresh, decoding;
static uint8_t cast_token[16];
static int cast_fd=-1;

static UINT jpeg_input(JDEC *jd, BYTE *dst, UINT len) {
    cast_t *c=jd->device;
    if (len>c->size-c->pos) len=c->size-c->pos;
    if (dst) memcpy(dst,c->jpeg+c->pos,len);
    c->pos+=len;
    return len;
}
static UINT jpeg_block(JDEC *jd, void *rgb, JRECT *r) {
    cast_t *c=jd->device;
    uint8_t *p=rgb;
    if (r->right>=240 || r->bottom>=240) return 0;
    for (int y=r->top;y<=r->bottom;y++)
        for (int x=r->left;x<=r->right;x++,p+=3) {
            uint16_t px=((p[0]&248)<<8)|((p[1]&252)<<3)|(p[2]>>3);
            c->pixels[c->back][240*y+x]=__builtin_bswap16(px);
        }
    return 1;
}
static bool decode_cast(size_t n) {
    JDEC jd={0};
    cast->size=n;
    cast->pos=0;
    bool keyed=n>4 && !memcmp(cast->jpeg,"PPA0",4);
    cast->keyed[cast->back]=keyed;
    if (keyed) {
        if (n<=4+sizeof(cast->alpha[0])) return false;
        memcpy(cast->alpha[cast->back],cast->jpeg+4,sizeof(cast->alpha[0]));
        cast->pos=4+sizeof(cast->alpha[0]);
    }
    return jd_prepare(&jd,jpeg_input,cast->work,sizeof(cast->work),cast)==JDR_OK &&
        jd.width==240 && jd.height==240 && jd_decomp(&jd,jpeg_block,0)==JDR_OK;
}

bool network_cast(void (*draw)(const uint16_t *)) {
    if (!cast_lock) return false;
    xSemaphoreTake(cast_lock,portMAX_DELAY);
    bool active=cast_until>esp_timer_get_time();
    if (!active && !decoding && cast) {
        free(cast);
        cast=NULL;
        fresh=false;
    }
    static int last_angle;
    int angle = network_rotation() + network_mirror() + 360 * network_brightness();
    if (active && (fresh || angle != last_angle)) {
        last_angle = angle;
        int front=1-cast->back;
        uint16_t *frame=cast->pixels[front];
        // Only blend on a new frame. Redrawing after rotation must not blend twice.
        if (fresh && cast->keyed[front]) {
            for (int i=0; i<240*240; ++i) {
                unsigned a=(cast->alpha[front][i>>2] >> (2*(i&3))) & 3;
                if (a==3) continue;
                uint16_t base=0;
                if (!a) { frame[i]=base; continue; }
                unsigned fg=__builtin_bswap16(frame[i]), bg=__builtin_bswap16(base);
                unsigned r=((fg>>11)*a+(bg>>11)*(3-a)+1)/3;
                unsigned g=(((fg>>5)&63)*a+((bg>>5)&63)*(3-a)+1)/3;
                unsigned b=((fg&31)*a+(bg&31)*(3-a)+1)/3;
                frame[i]=__builtin_bswap16((r<<11)|(g<<5)|b);
            }
        }
        draw(frame);
        fresh=false;
    }
    xSemaphoreGive(cast_lock);
    return active;
}

static esp_err_t receive_cast(httpd_req_t *r) {
    if (r->method==HTTP_GET) return ESP_OK;
    httpd_ws_frame_t ws={0};
    if (httpd_ws_recv_frame(r,&ws,0)!=ESP_OK || ws.type!=HTTPD_WS_TYPE_BINARY ||
        ws.len<1 || ws.len>CAST_MAX+28) return ESP_FAIL;
    int fd=httpd_req_to_sockfd(r);
    if (ws.len==1) {
        uint8_t hello;
        ws.payload=&hello;
        if (httpd_ws_recv_frame(r,&ws,1)!=ESP_OK || hello!=1 ||
            (cast_until>esp_timer_get_time() && fd!=cast_fd)) return ESP_FAIL;
        cast_fd=fd;
        esp_fill_random(cast_token,16);
        ws.payload=cast_token;
        ws.len=16;
        ws.final=true;
        return httpd_ws_send_frame(r,&ws);
    }
    if (fd!=cast_fd || ws.len<29) return ESP_FAIL;
    if (!cast) cast=heap_caps_calloc(1,sizeof(*cast),MALLOC_CAP_SPIRAM);
    if (!cast) return ESP_ERR_NO_MEM;
    ws.payload=cast->wire;
    if (httpd_ws_recv_frame(r,&ws,sizeof(cast->wire))!=ESP_OK) return ESP_FAIL;
    uint8_t answer[45],status=0;
    {
        size_t n=ws.len-28;
        mbedtls_gcm_context ctx;
        mbedtls_gcm_init(&ctx);
        xSemaphoreTake(key_lock,portMAX_DELAY);
        bool ok=paired() && !mbedtls_gcm_setkey(&ctx,MBEDTLS_CIPHER_ID_AES,cfg.key,256) &&
            !mbedtls_gcm_auth_decrypt(&ctx,n,cast->wire,12,cast_token,16,cast->wire+12+n,16,
                                      cast->wire+12,cast->jpeg);
        xSemaphoreGive(key_lock);
        if (!ok) { mbedtls_gcm_free(&ctx); return ESP_FAIL; }
        bool stop=n==1 && cast->jpeg[0]==0;
        bool hold=n==1 && cast->jpeg[0]==1;
        if (!stop && !hold && !decode_cast(n)) status=1;
        xSemaphoreTake(cast_lock,portMAX_DELAY);
        if (stop) { cast_until=0; cast_fd=-1; fresh=false; }
        else if (!status) {
            if (!hold) {
                if (fresh) ++skipped;
                cast->back^=1;
                fresh=true;
            }
            if (!hold || cast_until>esp_timer_get_time()) cast_until=esp_timer_get_time()+3000000;
            else status=2;
        }
        xSemaphoreGive(cast_lock);
        if (cast_ready && !status && !hold) xSemaphoreGive(cast_ready);
        esp_fill_random(cast_token,16);
        esp_fill_random(answer,12);
        memcpy(answer+12,cast_token,16);
        answer[28]=status;
        int err=mbedtls_gcm_crypt_and_tag(&ctx,MBEDTLS_GCM_ENCRYPT,17,answer,12,cast->wire,12,
                                         answer+12,answer+12,16,answer+29);
        mbedtls_gcm_free(&ctx);
        if (err) return ESP_FAIL;
        ws.payload=answer;
        ws.len=sizeof(answer);
    }
    ws.final=true;
    return httpd_ws_send_frame(r,&ws);
}

static esp_err_t stream(httpd_req_t *r) {
    xSemaphoreTake(key_lock,portMAX_DELAY);
    bool enabled=paired();
    xSemaphoreGive(key_lock);
    if (!enabled) return ESP_FAIL;
    // Protect lifetime, but let DMA flush the previous frame during decode.
    xSemaphoreTake(cast_lock,portMAX_DELAY);
    decoding=true;
    xSemaphoreGive(cast_lock);
    esp_err_t result=receive_cast(r);
    xSemaphoreTake(cast_lock,portMAX_DELAY);
    decoding=false;
    xSemaphoreGive(cast_lock);
    return result;
}

static esp_err_t rpc(httpd_req_t *r) {
    int id=(int)(intptr_t)r->user_ctx;
    httpd_resp_set_hdr(r,"Access-Control-Allow-Origin","*");
    httpd_resp_set_hdr(r,"Cache-Control","no-store");
    httpd_resp_set_type(r,"application/octet-stream");
    uint8_t *token=sessions[id].token;
    if (r->method == HTTP_GET) {
        esp_fill_random(token,16);
        sessions[id].deadline = esp_timer_get_time()+5000000;
        return httpd_resp_send(r,(char *)token,16);
    }
    size_t size = r->content_len;
    if (size<28 || size>28+(id==FILES?CAPACITY:511))
        return httpd_resp_send_err(r,HTTPD_400_BAD_REQUEST,"length");
    for (int pos=0; pos<(int)size;) {
        int got=httpd_req_recv(r,(char *)frame+pos,size-pos);
        if (got<=0) return ESP_FAIL;
        pos+=got;
    }
    mbedtls_gcm_context ctx;
    mbedtls_gcm_init(&ctx);
    xSemaphoreTake(key_lock,portMAX_DELAY);
    bool ok = paired() && sessions[id].deadline>esp_timer_get_time() &&
        !mbedtls_gcm_setkey(&ctx,MBEDTLS_CIPHER_ID_AES,cfg.key,256) &&
        !mbedtls_gcm_auth_decrypt(&ctx,size-28,frame,12,token,16,frame+size-16,16,frame+12,(uint8_t *)payload);
    if (ok) sessions[id].deadline=0;
    xSemaphoreGive(key_lock);
    esp_err_t result = ESP_FAIL;
    uint8_t *reply=reply_frame;
    size_t n=0;
    if (!ok) {
        result=httpd_resp_send_err(r,HTTPD_403_FORBIDDEN,"pair");
        goto done;
    }
    payload[size-28]=0;
    if (id==FILES && cast_until>esp_timer_get_time()) {
        result=httpd_resp_send_err(r,HTTPD_400_BAD_REQUEST,"stop cast first");
        goto done;
    }
    if (id==FILES) {
        file_len=size-28;
        file_state=FILE_WAIT;
        int64_t limit=esp_timer_get_time()+3000000;
        while (file_state!=FILE_IDLE) {
            int waiting=FILE_WAIT;
            if (esp_timer_get_time()>limit && atomic_compare_exchange_strong(&file_state,&waiting,FILE_IDLE)) {
                result=httpd_resp_send_err(r,HTTPD_500_INTERNAL_SERVER_ERROR,"render unavailable");
                goto done;
            }
            vTaskDelay(1);
        }
        n=file_len;
    } else {
        char *line=payload;
        if (strlen(line)!=size-28 || strpbrk(line,"\r\n") ||
            (!strncmp(line,"net:",4) && strcmp(line,"net:status") && strcmp(line,"net:scan") &&
             strncmp(line,"net:clock,",10) && strncmp(line,"net:rotate,",11) && strncmp(line,"net:mirror,",11) && strncmp(line,"net:brightness,",15))) {
            result=httpd_resp_send_err(r,HTTPD_400_BAD_REQUEST,"USB only");
            goto done;
        }
        xSemaphoreTake(output_lock,portMAX_DELAY);
        if (*line && !(id==MONITOR && cast_until>esp_timer_get_time()) && !xQueueSend(inbox,line,0)) {
            xSemaphoreGive(output_lock);
            httpd_resp_set_status(r,"503 Busy");
            result=httpd_resp_sendstr(r,"busy");
            goto done;
        }
        if (active_until[id]<=esp_timer_get_time()) used[id]=0;
        active_until[id]=esp_timer_get_time()+10000000;
        n=used[id];
        memcpy(reply+12,output+id*CAPACITY,n);
        used[id]=0;
        xSemaphoreGive(output_lock);
    }
    esp_fill_random(reply,12);
    if (!mbedtls_gcm_crypt_and_tag(&ctx,MBEDTLS_GCM_ENCRYPT,n,reply,12,frame,12,
            reply+12,reply+12,16,reply+12+n))
        result=httpd_resp_send(r,(char *)reply,n+28);
done:
    mbedtls_gcm_free(&ctx);
    return result;
}

int network_printf(const char *fmt, ...) {
    va_list args;
    va_start(args,fmt);
    char text[512];
    int n=vsnprintf(text,sizeof(text),fmt,args);
    va_end(args);
    if (n>0) {
        fputs(text,stdout);
        network_output(text,strlen(text));
    }
    return n;
}

static bool save(void);
static bool radio(void);
#include "onboarding.inc"

static void serve(void) {
    if (server) return;

    httpd_config_t opt = HTTPD_DEFAULT_CONFIG();
    // 10 lwIP sockets: 3 HTTPD internals, 1 UDP discovery, 1 spare.
    // Evict idle sessions before accept() runs out of descriptors.
    opt.max_open_sockets = 5;
    opt.max_uri_handlers=13;
    opt.stack_size = 8192;
    opt.recv_wait_timeout = 5;
    opt.lru_purge_enable = true;
    if (httpd_start(&server, &opt) != ESP_OK) { network_printf("net:error,http\n"); return; }
    httpd_uri_t portal={.uri="/",.method=HTTP_GET,.handler=setup_http};
    httpd_register_uri_handler(server,&portal);
    portal.method=HTTP_POST;
    httpd_register_uri_handler(server,&portal);
    httpd_uri_t pair_route={.uri="/pair/pin",.method=HTTP_POST,.handler=pair_http};
    httpd_register_uri_handler(server,&pair_route);
    if (output_lock && inbox && output && reply_frame && frame && payload) {
        const char *paths[]={"/rpc","/monitor","/files"};
        for (int i=0;i<3;i++) {
            httpd_uri_t api={.uri=paths[i], .method=HTTP_GET, .handler=rpc, .user_ctx=(void *)(intptr_t)i};
            httpd_register_uri_handler(server,&api);
            api.method=HTTP_POST;
            httpd_register_uri_handler(server,&api);
        }
    }
    if (cast_lock) {
        httpd_uri_t video={.uri="/cast",.method=HTTP_GET,.handler=stream,.is_websocket=true};
        httpd_register_uri_handler(server,&video);
    }
    httpd_uri_t route = {.uri="/ota", .method=HTTP_GET, .handler=update};
    httpd_register_uri_handler(server, &route);
    route.method = HTTP_POST;
    httpd_register_uri_handler(server, &route);
    route.method = HTTP_OPTIONS;
    httpd_register_uri_handler(server, &route);
}
static bool save(void) {
    if (nvs_set_blob(store, "settings", &cfg, sizeof(cfg)) || nvs_commit(store)) {
        network_printf("net:error,nvs\n");
        return false;
    }
    return true;
}
static void on_time(struct timeval *tv) { synced = true; network_printf("net:time,sntp\n"); }
bool network_time_valid(void) { return synced; }
int network_wifi_rssi(void) {
    wifi_ap_record_t ap = {0};
    if (!started || !atomic_load(&online) || esp_wifi_sta_get_ap_info(&ap) != ESP_OK) return -127;
    return ap.rssi;
}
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
    network_printf("net:state,%s,%s," IPSTR ",%d,%d,%d,%d,%d,%d,%s,%s,%d,%d,%d,%d\n",
        cfg.disabled ? "off" : online ? "online" : *s ? "retry" : "idle",
        name, IP2STR(&ip.ip), ap.rssi, reason, cfg.zone, !cfg.manual, synced, paired(),
        esp_app_get_description()->version, esp_ota_get_running_partition()->label, network_rotation(), network_mirror(), mirror_setting(), network_brightness());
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
    if (!started) network_printf("net:error,start\n");
    return started;
}
static void scan(void) {
    if (!radio()) return;
    if (!online) esp_wifi_disconnect();
    if (esp_wifi_scan_start(NULL, true)) { network_printf("net:error,scan\n"); return; }
    uint16_t n = 20;
    wifi_ap_record_t *list = calloc(n, sizeof(*list));
    if (!list || esp_wifi_scan_get_ap_records(&n, list)) {
        esp_wifi_clear_ap_list();
        free(list);
        network_printf("net:error,scan\n");
        return;
    }
    for (int i = 0; i < n; ++i) {
        char name[65];
        hex(list[i].ssid, strnlen((char*)list[i].ssid,32), name);
        network_printf("net:ap,%s,%d,%d\n", name, list[i].rssi, list[i].authmode);
    }
    free(list);
    network_printf("net:done\n");
}
static void command(char *s) {
    if (!strcmp(s,"scan")) scan();
    else if (!strcmp(s,"off") || !strcmp(s,"on") || !strcmp(s,"forget")) {
        if (!strcmp(s,"forget")) memset(cfg.profiles,0,sizeof(cfg.profiles));
        cfg.disabled = strcmp(s,"on") != 0;
        pairing_after_join=false;
        save();
        reset_link();
    } else if (!strncmp(s,"join,",5) || !strncmp(s,"spot,",5)) {
        bool from_portal=s[0]=='s';
        if (from_portal && !setup_active) goto bad;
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
        pairing_after_join=from_portal;
        if (!from_portal && setup_active) end_setup();
        cfg.disabled = false;
        save();
        reset_link();
    } else if (!strncmp(s,"brightness,",11)) {
        const char *arg = s+11;
        if (strlen(arg)>3 || arg[strspn(arg,"0123456789")]) goto bad;
        int level = atoi(arg);
        if (level<30 || level>200) goto bad;
        if (level != brightness) {
            if (nvs_set_u8(store,"brightness",level) || nvs_commit(store)) {
                network_printf("net:error,brightness\n");
                return;
            }
            brightness = level;
        }
    } else if (!strncmp(s,"mirror,",7)) {
        const char *modes[] = {"none","x","y","xy","auto"};
        int mode = 0;
        while (mode < 5 && strcmp(s+7,modes[mode])) ++mode;
        if (mode == 5) goto bad;
        if (mode != mirror_setting()) {
            if (nvs_set_u8(store,"mirror",mode) || nvs_commit(store)) {
                network_printf("net:error,mirror\n");
                return;
            }
            __atomic_store_n(&mirror_override,mode,__ATOMIC_RELAXED);
        }
    } else if (!strncmp(s,"rotate,",7)) {
        const char *arg = s + 7;
        if (strcmp(arg,"0") && strcmp(arg,"90") && strcmp(arg,"180") && strcmp(arg,"270")) goto bad;
        int angle = atoi(arg);
        if (angle != network_rotation()) {
            if (nvs_set_u8(store,"rotation",angle / 90) || nvs_commit(store)) {
                network_printf("net:error,rotation\n");
                return;
            }
            __atomic_store_n(&rotation,angle,__ATOMIC_RELAXED);
        }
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
        close_code();
        pairing_after_join=false;
        memcpy(cfg.key,key,32);
        xSemaphoreGive(key_lock);
        if (output_lock) {
            xSemaphoreTake(output_lock,portMAX_DELAY);
            memset(active_until,0,sizeof(active_until));
            memset(used,0,sizeof(used));
            xSemaphoreGive(output_lock);
        }
        if (save()) puts("net:paired");
    } else if (strcmp(s,"status")) goto bad;
    status();
    return;
bad:
    network_printf("net:error,argument\n");
}
static void network_task(void *arg) {
    char line[224];
    bool was_online = false;
    if (!cfg.disabled && !cfg.profiles[0].name[0]) start_setup();
    for (;;) {
        if (xQueueReceive(commands,line,pdMS_TO_TICKS(500))) {
            command(line);
            memset(line,0,sizeof(line));
        }
        onboarding_tick();
        if (setup_active) serve();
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
            discover();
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
            if (esp_wifi_set_config(WIFI_IF_STA,&wifi) || esp_wifi_connect()) network_printf("net:error,connect\n");
        }
    }
}
void network_command(const char *line) {
    char cmd[224] = {0};
    if (!commands || strlcpy(cmd,line,sizeof(cmd)) >= sizeof(cmd) || !xQueueSend(commands,cmd,0))
        network_printf("net:error,busy\n");
}
static bool ready;
void network_load_settings(void) {
    size_t n = sizeof(cfg);
    if (nvs_flash_init() || nvs_open("plugnet",NVS_READWRITE,&store)) return;
    uint8_t mode;
    uint8_t level;
    if (nvs_get_u8(store,"brightness",&level)==ESP_OK && level>=30 && level<=200) brightness=level;
    if (nvs_get_u8(store,"mirror",&mode)==ESP_OK && mode<=4)
        __atomic_store_n(&mirror_override,mode,__ATOMIC_RELAXED);
    uint8_t turns;
    if (nvs_get_u8(store,"rotation",&turns)==ESP_OK && turns<4)
        __atomic_store_n(&rotation,turns*90,__ATOMIC_RELAXED);
    if (nvs_get_blob(store,"settings",&cfg,&n) != ESP_OK || n != sizeof(cfg))
        cfg = (settings_t){.zone=480};
    timezone_apply();
}

void network_start(void) {
    key_lock = xSemaphoreCreateMutex();
    if (!store || !key_lock) goto failed;
    if (esp_netif_init() || esp_event_loop_create_default()) goto failed;
    iface = esp_netif_create_default_wifi_sta();
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    if (!iface || esp_wifi_init(&init) || esp_wifi_set_storage(WIFI_STORAGE_RAM) ||
        esp_wifi_set_mode(WIFI_MODE_STA) ||
        esp_event_handler_register(WIFI_EVENT,WIFI_EVENT_STA_DISCONNECTED,event,NULL) ||
        esp_event_handler_register(IP_EVENT,IP_EVENT_STA_GOT_IP,event,NULL)) goto failed;
    frame=heap_caps_malloc(CAPACITY+28,MALLOC_CAP_SPIRAM);
    payload=heap_caps_malloc(CAPACITY+1,MALLOC_CAP_SPIRAM);
    output=heap_caps_malloc(2*CAPACITY,MALLOC_CAP_SPIRAM);
    reply_frame=heap_caps_malloc(CAPACITY+28,MALLOC_CAP_SPIRAM);
    inbox=xQueueCreate(3,512);
    cast_ready=xSemaphoreCreateBinary();
    cast_lock=xSemaphoreCreateMutex();
    output_lock=xSemaphoreCreateMutex();
    commands = xQueueCreate(4,224);
    if (commands && xTaskCreate(network_task,"network",6144,NULL,3,NULL)==pdPASS) {
        ready = true;
        status();
        return;
    }
failed:
    network_printf("net:error,init\n");
}
void network_health(bool healthy) {
    esp_ota_img_states_t state;
    if (esp_ota_get_state_partition(esp_ota_get_running_partition(),&state) == ESP_OK &&
        state == ESP_OTA_IMG_PENDING_VERIFY) {
        if (!healthy || !ready) esp_ota_mark_app_invalid_rollback_and_reboot();
        else if (esp_ota_mark_app_valid_cancel_rollback()==ESP_OK) network_printf("net:confirmed\n");
    }
}
