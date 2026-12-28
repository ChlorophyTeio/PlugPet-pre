// Host test: cc -std=c11 -O2 tests/anim_timeline_test.c -o anim_timeline_test
#include "../main/anim_timeline.h"
#include <assert.h>
#include <inttypes.h>
#include <stdio.h>

static void check_frame(const uint16_t *durations, int count, int frames,
                        int fallback_ms, uint64_t elapsed_us,
                        uint64_t cycle, int frame, uint32_t start_ms, uint32_t end_ms)
{
    anim_timeline_pos_t p = {0};
    assert(anim_timeline_at(durations, count, frames, fallback_ms, elapsed_us, &p));
    assert(p.cycle == cycle);
    assert(p.frame == frame);
    assert(p.frame_start_ms == start_ms);
    assert(p.frame_end_ms == end_ms);
}

int main(void)
{
    /* A non-uniform source timeline: boundaries are absolute time offsets. */
    const uint16_t irregular[] = { 30, 50, 20, 30, 10, 40, 30 };
    const int count = (int)(sizeof(irregular) / sizeof(irregular[0]));
    const uint32_t bounds[] = { 0, 30, 80, 100, 130, 140, 180, 210 };
    assert(anim_timeline_total_ms(irregular, count, count, 100) == 210);
    for (int cycle = 0; cycle < 4; cycle++) {
        for (int i = 0; i < count; i++) {
            uint64_t start = ((uint64_t)cycle * 210 + bounds[i]) * 1000;
            uint64_t end = ((uint64_t)cycle * 210 + bounds[i + 1]) * 1000;
            check_frame(irregular, count, count, 100, start, (uint64_t)cycle,
                        i, bounds[i], bounds[i + 1]);
            check_frame(irregular, count, count, 100, start + 1, (uint64_t)cycle,
                        i, bounds[i], bounds[i + 1]);
            check_frame(irregular, count, count, 100, end - 1, (uint64_t)cycle,
                        i, bounds[i], bounds[i + 1]);
        }
    }
    /* Exact end of a pass belongs to the next cycle, never to the old tail. */
    check_frame(irregular, count, count, 100, 210000, 1, 0, 0, 30);
    check_frame(irregular, count, count, 100, (uint64_t)INT64_MAX,
                (uint64_t)INT64_MAX / 210000, 6, 180, 210);
    uint64_t huge = UINT64_MAX - 17;
    anim_timeline_pos_t p;
    assert(anim_timeline_at(irregular, count, count, 100, huge, &p));
    assert(p.cycle == huge / 210000);
    assert(p.frame == 6); /* remainder 201598 us -> [180, 210) ms */

    /* A GIF without usable per-frame delays uses the bounded uniform t. */
    assert(anim_timeline_total_ms(NULL, 0, 5, 30) == 150);
    check_frame(NULL, 0, 5, 30, 29999, 0, 0, 0, 30);
    check_frame(NULL, 0, 5, 30, 30000, 0, 1, 30, 60);
    check_frame(NULL, 0, 5, 30, 150000, 1, 0, 0, 30);
    assert(anim_timeline_total_ms(NULL, 0, 3, 1) == 15); /* low clamp: 5 ms */
    assert(anim_timeline_total_ms(NULL, 0, 2, 999999) == 120000); /* high clamp: 60 s */
    assert(anim_timeline_frame_ms(irregular, count, count + 1, 30, 0) == 30);
    check_frame(irregular, count, count + 1, 30, 89999, 0, 2, 60, 90);
    check_frame(irregular, count, count + 1, 30, 90000, 0, 3, 90, 120);

    /* A complete uniform timeline has the same rate as the old t fallback. */
    uint16_t uniform[999];
    for (int i = 0; i < 999; i++) uniform[i] = 30;
    assert(anim_timeline_total_ms(uniform, 999, 999, 100) == 29970);
    check_frame(uniform, 999, 999, 100, 29970000, 1, 0, 0, 30);
    check_frame(uniform, 999, 999, 100, UINT64_MAX,
                UINT64_MAX / 29970000, 750, 22500, 22530);

    anim_timeline_pos_t invalid = {0};
    assert(!anim_timeline_at(uniform, 999, 0, 30, 0, &invalid));
    assert(!anim_timeline_at(uniform, 999, 999, 30, 0, NULL));
    puts("anim timeline: uniform, irregular, wrap, large-time and fallback cases passed");
    return 0;
}
