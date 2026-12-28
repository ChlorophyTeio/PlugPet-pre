#ifndef PLUGPET_ANIM_TIMELINE_H
#define PLUGPET_ANIM_TIMELINE_H

#include <stdbool.h>
#include <stdint.h>

/*
 * Animation playback uses presentation time, not the number of frames the
 * renderer managed to present.  frame_ms describes the source timeline;
 * interval_ms is only the uniform fallback used by old configurations.
 */
#define ANIM_TIMELINE_MIN_MS 10u
#define ANIM_TIMELINE_MAX_MS 60000u
#define ANIM_TIMELINE_MAX_FRAMES 999

typedef struct {
    uint64_t cycle;          /* zero-based pass through the source timeline */
    int frame;
    uint32_t frame_start_ms; /* offsets in the current pass */
    uint32_t frame_end_ms;
} anim_timeline_pos_t;

static inline uint32_t anim_timeline_frame_ms(const uint16_t *frame_ms,
                                              int timeline_count, int frames,
                                              int fallback_ms, int frame)
{
    if (frame_ms != NULL && frame >= 0 && frame < timeline_count &&
        timeline_count == frames) {
        return frame_ms[frame];
    }
    if (fallback_ms < 5) fallback_ms = 5;
    if (fallback_ms > (int)ANIM_TIMELINE_MAX_MS) fallback_ms = ANIM_TIMELINE_MAX_MS;
    return (uint32_t)fallback_ms;
}

static inline uint32_t anim_timeline_total_ms(const uint16_t *frame_ms,
                                              int timeline_count, int frames,
                                              int fallback_ms)
{
    uint32_t total = 0;
    for (int i = 0; i < frames; i++) {
        total += anim_timeline_frame_ms(frame_ms, timeline_count, frames,
                                        fallback_ms, i);
    }
    return total;
}

static inline bool anim_timeline_at(const uint16_t *frame_ms,
                                    int timeline_count, int frames,
                                    int fallback_ms, uint64_t elapsed_us,
                                    anim_timeline_pos_t *out)
{
    if (out == NULL || frames <= 0) return false;
    uint32_t total_ms = anim_timeline_total_ms(frame_ms, timeline_count,
                                                frames, fallback_ms);
    if (total_ms == 0) return false;
    uint64_t total_us = (uint64_t)total_ms * 1000u;
    uint64_t at_us = 0;
    for (int i = 0; i < frames; i++) {
        uint32_t duration = anim_timeline_frame_ms(frame_ms, timeline_count,
                                                   frames, fallback_ms, i);
        uint64_t end_us = at_us + (uint64_t)duration * 1000u;
        if (elapsed_us % total_us < end_us) {
            out->cycle = elapsed_us / total_us;
            out->frame = i;
            out->frame_start_ms = (uint32_t)(at_us / 1000u);
            out->frame_end_ms = (uint32_t)(end_us / 1000u);
            return true;
        }
        at_us = end_us;
    }
    return false;
}

#endif
