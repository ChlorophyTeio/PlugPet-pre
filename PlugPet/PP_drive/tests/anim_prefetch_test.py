"""Exercise the firmware's actual tick and prefetch code with a fake clock."""
from pathlib import Path
import subprocess
import tempfile

main = Path(__file__).resolve().parents[1] / "main"
src = (main / "main.c").read_text(encoding="utf8")
start = src.index("static void anim_prefetch_frame(")
impl = src[start:src.index("/* ===", start)]
mock = r'''
#include <stddef.h>
#include <limits.h>
#include <stdio.h>
#include "anim_timeline.h"
enum { SYS_MAX_ANIMS=6, ANIM_JOB_OPEN=1 };
typedef struct { bool packed; int count; } anim_cache_t;
typedef struct { uint16_t *frame_ms; int frame_ms_count, interval_ms; } anim_cfg_t;
typedef struct {
    bool active, streaming;
    int phase, idx, frame, count, fd, *dst;
    uint64_t playback_cycle, started_us;
} anim_load_job_t;
static anim_load_job_t s_anim_job;
static anim_cache_t s_anim_cache[6];
static struct { anim_cfg_t anims[6]; } s_cfg;
static struct { int ready, ready_slot, visible, mode, buf[3]; uint64_t ready_cycle; } s_stream;
static struct { int frame, *dst; uint64_t cycle; } s_pdecode_req;
static int s_cur_anim, s_cur_frame, s_anim_frame_count, s_pdecode_state;
static int s_play_times, s_play_cycles, s_play_clean_frame=-1, s_play_stop_frame=-1;
static bool s_anim_active=true, s_play_reported, s_play_back;
static uint64_t now, s_anim_started_us;
static int displayed, s_frame_dsc[10], *s_anim_img=&displayed;
#define esp_timer_get_time() now
#define ESP_LOGE(...)
#define ESP_LOGI(...)
#define anim_job_abort(failed) (s_anim_job.active=false)
#define anim_packed_decode_poll() 0
#define anim_packed_decode_submit(...) false
#define anim_packed_decode(c,...) ((c)->packed)
#define send_over(...)
#define anim_finish_at_target(...)
#define fill_frame_dsc_from(...)
#define lv_img_set_src(img,src) (*(img)=(int)((src)-s_frame_dsc))
#define lv_timer_ready(...)
#define ui_refresh()
'''
tests = r'''
#define CHECK(cond) do { if (!(cond)) { puts(#cond); return 1; } } while (0)
int main(void) {
    for (int pass=0; pass<4; pass++) {
        s_cur_anim = pass%2 ? 0 : 5;
        s_anim_frame_count = s_cur_anim ? 2 : 10;
        s_anim_cache[s_cur_anim].count = s_anim_frame_count;
        s_cfg.anims[s_cur_anim].interval_ms = 100;
        displayed = s_cur_frame = 0;
        s_stream.ready = -1;
        s_anim_started_us = now;
        s_anim_job = (anim_load_job_t){.active=pass>=2, .idx=3};
        for (int i=1; i<=3*s_anim_frame_count; i++) {
            now += 100000;
            anim_tick();
            CHECK(displayed == i%s_anim_frame_count);
            CHECK(!s_anim_job.streaming);
            CHECK(s_anim_job.active == (pass>=2) && s_anim_job.idx == 3);
        }
    }
    s_anim_job.active = false;
    s_anim_cache[0].count = 1;
    anim_tick();
    CHECK(s_anim_job.streaming && s_anim_job.frame == 1 && s_anim_job.playback_cycle == 3);
    s_anim_job.active = false;
    s_anim_cache[0].packed = true;
    anim_tick();
    CHECK(s_stream.ready == 1 && s_stream.ready_cycle == 3 && !s_anim_job.active);
    puts("Cached switches, background preload, streaming and packed prefetch passed");
}
'''
with tempfile.TemporaryDirectory() as temp:
    exe = Path(temp) / "test.exe"
    subprocess.run(["gcc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-O2",
                    "-I", str(main), "-x", "c", "-", "-o", str(exe)],
                   input=mock + impl + tests, encoding="utf8", check=True)
    subprocess.run([str(exe)], check=True)
