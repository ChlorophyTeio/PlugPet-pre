// Included by network.c. Only the network task changes Wi-Fi mode or NVS.
// HTTP handlers share short-lived credentials with it under key_lock.
#include "esp_srp.h"
#include "mbedtls/bignum.h"
#include "mbedtls/dhm.h"
#include "mbedtls/sha512.h"
#include "mbedtls/platform_util.h"

static esp_srp_handle_t *pair_session;
static char *pair_key; // owned by pair_session
static void forget_session(void) {
    if (pair_key) mbedtls_platform_zeroize(pair_key,64);
    if (pair_session) esp_srp_free(pair_session);
    pair_session=NULL;
    pair_key=NULL;
}

static esp_netif_t *setup_iface;
static atomic_int gesture;
static atomic_bool setup_active, has_notice;
static char setup_password[17], setup_name[24], code[9], notice[144];
static int64_t setup_end, notice_end, code_end;
static unsigned failures;
static bool pairing_after_join;
static const char alphabet[]="0123456789ABCDEFGHJKMNPQRSTVWXYZ";

static void random_text(char *s, size_t len) {
    esp_fill_random(s,len);
    for (size_t i=0;i<len;i++) s[i]=alphabet[(unsigned char)s[i]&31];
    s[len]=0;
}
void network_gesture(bool revoke) { gesture=revoke?2:1; }

static void close_code(void);
void network_notice(char *out,size_t capacity) {
    out[0]=0;
    if (!has_notice || !key_lock) return;
    xSemaphoreTake(key_lock,portMAX_DELAY);
    if (notice_end>esp_timer_get_time()) strlcpy(out,notice,capacity);
    else close_code();
    xSemaphoreGive(key_lock);
}

static void close_code(void) {
    forget_session();
    has_notice=false;
    code_end=notice_end=0;
    memset(code,0,sizeof(code));
    memset(notice,0,sizeof(notice));
}
static void show_code(void) {
    esp_netif_ip_info_t ip;
    if (!online || esp_netif_get_ip_info(iface,&ip)!=ESP_OK) return;
    xSemaphoreTake(key_lock,portMAX_DELAY);
    close_code();
    if (!paired()) {
        esp_fill_random(cfg.key,sizeof(cfg.key));
        if (!save()) {
            memset(cfg.key,0,sizeof(cfg.key));
            xSemaphoreGive(key_lock);
            return;
        }
    }
    uint32_t value;
    do { value=esp_random(); } while (value>=4200000000U);
    snprintf(code,sizeof(code),"%08u",(unsigned)(value%100000000U));
    failures=0;
    has_notice=true;
    notice_end=code_end=esp_timer_get_time()+120000000;
    snprintf(notice,sizeof(notice),"PAIR   /   120 s\n\n" IPSTR "\n\n%.4s-%.4s",
             IP2STR(&ip.ip),code,code+4);
    xSemaphoreGive(key_lock);
}
static void revoke_pairing(void) {
    xSemaphoreTake(key_lock,portMAX_DELAY);
    close_code();
    uint8_t old[32];
    memcpy(old,cfg.key,sizeof(old));
    memset(cfg.key,0,sizeof(cfg.key));
    bool ok=save();
    if (!ok) memcpy(cfg.key,old,sizeof(old));
    memset(old,0,sizeof(old));
    snprintf(notice,sizeof(notice),"%s",ok?"Pairings removed":"Save failed");
    has_notice=true;
    notice_end=esp_timer_get_time()+3000000;
    xSemaphoreGive(key_lock);
    if (ok && output_lock) {
        xSemaphoreTake(output_lock,portMAX_DELAY);
        memset(active_until,0,sizeof(active_until));
        memset(used,0,sizeof(used));
        xSemaphoreGive(output_lock);
    }
}

static esp_err_t read_body(httpd_req_t *r,void *buffer) {
    size_t n=0;
    while (n<r->content_len) {
        int got=httpd_req_recv(r,(char*)buffer+n,r->content_len-n);
        if (got<=0) return ESP_FAIL;
        n+=got;
    }
    return ESP_OK;
}

// ESP-IDF SRP-6a, 3072-bit group, SHA-512. The short PIN authenticates
// a fresh session. Only that session can receive the existing device key.
static const uint8_t group_n[]=MBEDTLS_DHM_RFC3526_MODP_3072_P_BIN;
static char identity[]="PlugPet";
enum { PUB=384, SALT=16, PROOF=64 };
_Static_assert(sizeof(group_n)==PUB,"SRP group");

// Use a fixed-width salt on the wire and in the verifier, including zeros.
static bool set_verifier(esp_srp_handle_t *h,const char pin[9],uint8_t *salt) {
    uint8_t input[SALT+PROOF], digest[PROOF], verifier[PUB];
    char credentials[17];
    snprintf(credentials,sizeof(credentials),"PlugPet:%.8s",pin);
    esp_fill_random(salt,SALT);
    memcpy(input,salt,SALT);
    mbedtls_mpi n,g,x,v;
    mbedtls_mpi_init(&n);
    mbedtls_mpi_init(&g);
    mbedtls_mpi_init(&x);
    mbedtls_mpi_init(&v);
    bool ok=!mbedtls_sha512((uint8_t*)credentials,16,input+SALT,0) &&
        !mbedtls_sha512(input,sizeof(input),digest,0) &&
        !mbedtls_mpi_read_binary(&n,group_n,PUB) &&
        !mbedtls_mpi_lset(&g,5) &&
        !mbedtls_mpi_read_binary(&x,digest,PROOF) &&
        !mbedtls_mpi_exp_mod(&v,&g,&x,&n,NULL) &&
        !mbedtls_mpi_write_binary(&v,verifier,PUB) &&
        !esp_srp_set_salt_verifier(h,(char*)salt,SALT,(char*)verifier,PUB);
    mbedtls_mpi_free(&n);
    mbedtls_mpi_free(&g);
    mbedtls_mpi_free(&x);
    mbedtls_mpi_free(&v);
    mbedtls_platform_zeroize(credentials,sizeof(credentials));
    mbedtls_platform_zeroize(input,sizeof(input));
    mbedtls_platform_zeroize(digest,sizeof(digest));
    mbedtls_platform_zeroize(verifier,sizeof(verifier));
    return ok;
}

static bool pair_active(void) {
    return online && paired() && code_end>esp_timer_get_time();
}
static esp_err_t pair_error(httpd_req_t *r,const char *status) {
    httpd_resp_set_status(r,status);
    return httpd_resp_sendstr(r,"pair");
}

static esp_err_t pair_begin(httpd_req_t *r,uint8_t *A) {
    // Accept canonical, full-width public values only.
    if (!A[0] || memcmp(A,group_n,PUB)>=0)
        return pair_error(r,"400 Bad Request");
    char pin[9];
    xSemaphoreTake(key_lock,portMAX_DELAY);
    if (!pair_active()) {
        xSemaphoreGive(key_lock);
        return pair_error(r,"409 Conflict");
    }
    int64_t generation=code_end;
    memcpy(pin,code,sizeof(pin));
    forget_session();
    xSemaphoreGive(key_lock);

    // Keep the expensive exchange off the rendering task and outside key_lock.
    esp_srp_handle_t *h=esp_srp_init(ESP_NG_3072);
    uint8_t reply[SALT+PUB];
    char *B=NULL,*key=NULL;
    int len=0;
    uint16_t key_size=0;
    bool ok=h && set_verifier(h,pin,reply) &&
        !esp_srp_srv_pubkey_from_salt_verifier(h,&B,&len) && len>0 && len<=PUB &&
        !esp_srp_get_session_key(h,(char*)A,PUB,&key,&key_size) && key_size==PROOF;
    mbedtls_platform_zeroize(pin,sizeof(pin));
    xSemaphoreTake(key_lock,portMAX_DELAY);
    bool active=pair_active() && generation==code_end;
    if (active && ok) {
        memcpy(reply+SALT,B,len);
        pair_session=h;
        pair_key=key;
    }
    xSemaphoreGive(key_lock);
    if (!active || !ok) {
        if (h) esp_srp_free(h);
        return pair_error(r,active?"503 Service Unavailable":"409 Conflict");
    }
    return httpd_resp_send(r,(char*)reply,SALT+len);
}

static esp_err_t pair_http(httpd_req_t *r) {
    httpd_resp_set_hdr(r,"Access-Control-Allow-Origin","*");
    httpd_resp_set_hdr(r,"Cache-Control","no-store");
    httpd_resp_set_type(r,"application/octet-stream");
    uint8_t req[PUB], reply[PROOF+12+32+16];
    if (r->content_len!=PUB && r->content_len!=PROOF)
        return pair_error(r,"400 Bad Request");
    if (read_body(r,req)!=ESP_OK) return ESP_FAIL;
    if (r->content_len==PUB) return pair_begin(r,req);

    xSemaphoreTake(key_lock,portMAX_DELAY);
    bool active=pair_active() && pair_session;
    bool ok=false;
    if (active) {
        if (esp_srp_exchange_proofs(pair_session,identity,sizeof(identity)-1,(char*)req,(char*)reply)==ESP_OK) {
            uint8_t *iv=reply+PROOF;
            esp_fill_random(iv,12);
            mbedtls_gcm_context ctx;
            mbedtls_gcm_init(&ctx);
            ok=!mbedtls_gcm_setkey(&ctx,MBEDTLS_CIPHER_ID_AES,(uint8_t*)pair_key,256) &&
               !mbedtls_gcm_crypt_and_tag(&ctx,MBEDTLS_GCM_ENCRYPT,32,iv,12,reply,PROOF,
                                          cfg.key,iv+12,16,iv+44);
            mbedtls_gcm_free(&ctx);
        }
        forget_session();
        if (ok || ++failures>=5) close_code();
    }
    xSemaphoreGive(key_lock);
    if (!ok) return pair_error(r,active?"403 Forbidden":"409 Conflict");
    return httpd_resp_send(r,(char*)reply,sizeof(reply));
}

static bool on_setup_interface(httpd_req_t *r) {
    struct sockaddr_storage local={0};
    socklen_t len=sizeof(local);
    if (getsockname(httpd_req_to_sockfd(r),(struct sockaddr*)&local,&len)) return false;
    if (local.ss_family==AF_INET)
        return ((struct sockaddr_in*)&local)->sin_addr.s_addr==inet_addr("192.168.4.1");
#if CONFIG_LWIP_IPV6
    if (local.ss_family==AF_INET6) {
        static const uint8_t mapped[16]={0,0,0,0,0,0,0,0,0,0,255,255,192,168,4,1};
        return !memcmp(&((struct sockaddr_in6*)&local)->sin6_addr,mapped,sizeof(mapped));
    }
#endif
    return false;
}

static esp_err_t setup_http(httpd_req_t *r) {
    // Only the SoftAP address accepts setup, even when STA is also connected.
    char host[32]={0};
    if (!setup_active || online || !on_setup_interface(r) ||
        httpd_req_get_hdr_value_str(r,"Host",host,sizeof(host)) ||
        (strcmp(host,"192.168.4.1") && strcmp(host,"192.168.4.1:80")))
        return httpd_resp_send_err(r,HTTPD_403_FORBIDDEN,"closed");
    httpd_resp_set_hdr(r,"Cache-Control","no-store");
    httpd_resp_set_hdr(r,"X-Frame-Options","DENY");
    if (r->method==HTTP_GET) {
        httpd_resp_set_type(r,"text/html; charset=utf-8");
        return httpd_resp_sendstr(r,
            "<!doctype html><meta charset=utf-8><meta name=viewport content='width=device-width,initial-scale=1'>"
            "<title>PlugPet</title><style>body{background:#171717;color:#eee;font:16px system-ui;margin:10vh auto;padding:24px;max-width:380px}"
            "input,button{display:block;width:100%;box-sizing:border-box;padding:14px;margin:8px 0 20px;background:#282828;border:1px solid #555;border-radius:8px;color:white;font:inherit}button{background:#0078bd}</style>"
            "<h2>PlugPet · 连接 Wi-Fi</h2><form id=f>2.4 GHz 网络名称<input id=s required maxlength=32>"
            "密码<input id=p type=password autocomplete=off maxlength=63><button>连接网络</button></form><p id=m></p>"
            "<script>function hex(v){return Array.from(new TextEncoder().encode(v),b=>b.toString(16).padStart(2,'0')).join('')}"
            "f.onsubmit=async e=>{e.preventDefault();try{let a=hex(s.value),b=hex(p.value);"
            "if(a.length>64||b.length>126||(b&&b.length<16))throw 0;"
            "let r=await fetch('/',{method:'POST',headers:{'X-PlugPet':'setup'},body:a+','+b});"
            "if(!r.ok)throw 0;p.value='';m.textContent='正在连接。屏幕出现配对码后，请切回原网络，在 WebUI 中配对。未连上可重新提交。'"
            "}catch{m.textContent='请检查热点连接、网络名称和密码长度。'}};</script>");
    }
    char line[224]="spot,",header[10];
    if (httpd_req_get_hdr_value_str(r,"X-PlugPet",header,sizeof(header)) || strcmp(header,"setup") ||
        !r->content_len || r->content_len>191 || read_body(r,line+5)!=ESP_OK ||
        strspn(line+5,"0123456789abcdef,")!=r->content_len || !setup_active ||
        !xQueueSend(commands,line,0)) return httpd_resp_send_err(r,HTTPD_400_BAD_REQUEST,"invalid");
    return httpd_resp_sendstr(r,"ok");
}

static void end_setup(void) {
    setup_active=false;
    esp_wifi_set_mode(WIFI_MODE_STA);
    memset(setup_password,0,sizeof(setup_password));
    xSemaphoreTake(key_lock,portMAX_DELAY);
    close_code();
    xSemaphoreGive(key_lock);
}
static void start_setup(void) {
    if (!setup_iface) setup_iface=esp_netif_create_default_wifi_ap();
    if (!setup_iface) return;
    uint8_t mac[6];
    if (esp_wifi_get_mac(WIFI_IF_STA,mac)) return;
    snprintf(setup_name,sizeof(setup_name),"PlugPet-%02X%02X%02X",mac[3],mac[4],mac[5]);
    wifi_config_t ap={0};
    ap.ap.max_connection=1;
    ap.ap.authmode=WIFI_AUTH_WPA2_PSK;
    strlcpy((char*)ap.ap.ssid,setup_name,sizeof(ap.ap.ssid));
    // Generate with the RF source active, then configure the protected AP
    // before bringing it up. Never expose a default open AP.
    if (!radio()) return;
    random_text(setup_password,16);
    if (esp_wifi_stop()!=ESP_OK) return;
    started=false;
    strlcpy((char*)ap.ap.password,setup_password,sizeof(ap.ap.password));
    if (esp_wifi_set_mode(WIFI_MODE_APSTA) || esp_wifi_set_config(WIFI_IF_AP,&ap) || !radio()) {
        end_setup();
        network_printf("net:error,setup\n");
        return;
    }
    setup_active=true;
    setup_end=esp_timer_get_time()+300000000;
    xSemaphoreTake(key_lock,portMAX_DELAY);
    close_code();
    has_notice=true;
    notice_end=esp_timer_get_time()+45000000;
    snprintf(notice,sizeof(notice),"Wi-Fi SETUP\n\n%s\n%s\n\n192.168.4.1",setup_name,setup_password);
    xSemaphoreGive(key_lock);
}

static void onboarding_tick(void) {
    int action=atomic_exchange(&gesture,0);
    if (action==2) {
        pairing_after_join=false;
        if (setup_active) end_setup();
        revoke_pairing();
        return;
    }
    if (setup_active && !online && esp_timer_get_time()>=setup_end) pairing_after_join=false;
    if (!online && !setup_active && has_notice) {
        xSemaphoreTake(key_lock,portMAX_DELAY);
        if (code_end) close_code();
        xSemaphoreGive(key_lock);
    }
    if (setup_active && (online || cfg.disabled || esp_timer_get_time()>=setup_end)) end_setup();
    if (action==1 && !online) {
        cfg.disabled=false;
        start_setup();
    }
    if (online && !cfg.disabled && (action==1 || pairing_after_join)) {
        pairing_after_join=false;
        show_code();
    }
}
