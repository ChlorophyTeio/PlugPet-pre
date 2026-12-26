// Included by network.c. Only the network task changes Wi-Fi mode or NVS.
// HTTP handlers share short-lived credentials with it under key_lock.
static esp_netif_t *setup_iface;
static atomic_int gesture;
static atomic_bool setup_active, has_notice;
static char setup_password[17], setup_name[24], code[21], notice[144];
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
    random_text(code,20);
    failures=0;
    has_notice=true;
    notice_end=code_end=esp_timer_get_time()+120000000;
    snprintf(notice,sizeof(notice),"PAIR   /   120 s\n\n" IPSTR "\n\n%.4s %.4s %.4s\n%.4s %.4s",
             IP2STR(&ip.ip),code,code+4,code+8,code+12,code+16);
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

// The displayed secret never travels over HTTP. The request authenticates a
// random nonce; bind the encrypted credential to that same browser request.
static esp_err_t pair_http(httpd_req_t *r) {
    httpd_resp_set_hdr(r,"Access-Control-Allow-Origin","*");
    httpd_resp_set_hdr(r,"Cache-Control","no-store");
    uint8_t req[32],reply[60],key[32],tag[32];
    if (r->content_len!=sizeof(req) || read_body(r,req)!=ESP_OK) return ESP_FAIL;
    xSemaphoreTake(key_lock,portMAX_DELAY);
    bool active=online && paired() && code_end>esp_timer_get_time();
    bool ok=false;
    if (active) {
        const mbedtls_md_info_t *sha=mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
        if (sha && !mbedtls_md_hmac(sha,(uint8_t*)code,20,req,16,tag) &&
            !mbedtls_ct_memcmp(req+16,tag,16) && !mbedtls_sha256((uint8_t*)code,20,key,0)) {
            esp_fill_random(reply,12);
            mbedtls_gcm_context ctx;
            mbedtls_gcm_init(&ctx);
            ok=!mbedtls_gcm_setkey(&ctx,MBEDTLS_CIPHER_ID_AES,key,256) &&
               !mbedtls_gcm_crypt_and_tag(&ctx,MBEDTLS_GCM_ENCRYPT,32,reply,12,req,16,
                                          cfg.key,reply+12,16,reply+44);
            mbedtls_gcm_free(&ctx);
        }
        if (ok || ++failures>=5) close_code();
    }
    xSemaphoreGive(key_lock);
    if (!ok) {
        httpd_resp_set_status(r,active?"403 Forbidden":"409 Conflict");
        return httpd_resp_sendstr(r,active?"code":"closed");
    }
    httpd_resp_set_type(r,"application/octet-stream");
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
