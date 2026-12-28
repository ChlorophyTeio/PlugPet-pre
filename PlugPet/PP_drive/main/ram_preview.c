#include "ram_preview.h"
#include "lvgl.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_heap_caps.h"
#include "esp_timer.h"

static uint8_t *pixels;
static size_t received, total, frame_bytes;
static uint32_t checksum, expected;
static int count, interval, current;
static bool receiving, playing;
static int64_t deadline;
static lv_img_dsc_t descriptor;
static lv_obj_t *image;

static void reply(const char *text) { printf("tp:%s\n", text); fflush(stdout); }
bool ram_preview_busy(void) { return receiving || playing; }

void ram_preview_clear(void)
{
    if (image) {
        lv_obj_del(image);
        image = NULL;
        lv_img_cache_invalidate_src(&descriptor);
    }
    free(pixels);
    pixels = NULL;
    receiving = playing = false;
}

static void show(void)
{
    lv_img_cache_invalidate_src(&descriptor);
    descriptor.data = pixels + current * frame_bytes;
    lv_img_set_src(image, &descriptor);
    lv_obj_set_pos(image, (240 - descriptor.header.w) / 2,
                          (240 - descriptor.header.h) / 2);
    lv_obj_invalidate(image);
}

void ram_preview_command(const char *line)
{
    if (!strcmp(line, "tp:stop")) {
        ram_preview_clear();
        reply("stopped");
    } else if (!strncmp(line, "tp:begin,", 9)) {
        unsigned w,h,bpp,n,ms,sum;
        int used = 0;
        if (sscanf(line + 9, "%u,%u,%u,%u,%u,%u%n", &w,&h,&bpp,&n,&ms,&sum,&used) != 6 ||
            line[9+used] || !w || w>240 || !h || h>240 ||
            (bpp!=2 && bpp!=3) || !n || n>128 || ms<5 || ms>60000 ||
            (size_t)w*h*bpp*n > 6*1024*1024) {
            reply("err,parameters");
            return;
        }
        ram_preview_clear();
        frame_bytes = w*h*bpp;
        total = frame_bytes*n;
        pixels = heap_caps_malloc(total, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!pixels) { reply("err,psram"); return; }
        descriptor = (lv_img_dsc_t){0};
        descriptor.header.w = w;
        descriptor.header.h = h;
        descriptor.header.cf = bpp==3 ? LV_IMG_CF_TRUE_COLOR_ALPHA : LV_IMG_CF_TRUE_COLOR;
        descriptor.data_size = frame_bytes;
        count=n; interval=ms; expected=sum;
        received=0; checksum=UINT32_MAX; receiving=true;
        deadline=esp_timer_get_time()+30000000;
        reply("ready");
    } else if (!strncmp(line, "tp:data,", 8)) {
        char *end;
        unsigned long offset=strtoul(line+8,&end,10);
        const char *hex=end+1;
        size_t len= *end==',' ? strlen(hex) : 0;
        if (!receiving || end==line+8 || *end!=',' || offset!=received ||
            !len || len>352 || len%2 || received+len/2>total ||
            strspn(hex,"0123456789abcdefABCDEF")!=len) {
            ram_preview_clear();
            reply("err,chunk");
            return;
        }
        for (size_t i=0;i<len;i+=2) {
            char byte[3]={hex[i],hex[i+1],0};
            unsigned value=strtoul(byte,NULL,16);
            pixels[received++]=(uint8_t)value;
            checksum ^= value;
            for (int bit = 0; bit < 8; ++bit) {
                checksum = (checksum >> 1) ^ (checksum & 1 ? 0xedb88320u : 0);
            }
        }
        deadline=esp_timer_get_time()+30000000;
        printf("tp:ack,%u\n",(unsigned)received); fflush(stdout);
    } else if (!strcmp(line,"tp:end")) {
        if (!receiving || received!=total || ~checksum!=expected) {
            ram_preview_clear();
            reply("err,incomplete"); return;
        }
        image = lv_img_create(lv_layer_top());
        if (!image) {
            ram_preview_clear();
            reply("err,display");
            return;
        }
        receiving=false; playing=true; current=0;
        show();
        deadline=esp_timer_get_time()+(int64_t)interval*1000;
        reply("playing");
    } else reply("err,command");
    return;
}

void ram_preview_tick(void)
{
    int64_t now=esp_timer_get_time();
    if (receiving && now>=deadline) {
        ram_preview_clear();
        reply("err,timeout");
    }
    if (playing && now>=deadline) {
        current=(current+1)%count;
        show();
        deadline=now+(int64_t)interval*1000;
    }
}
