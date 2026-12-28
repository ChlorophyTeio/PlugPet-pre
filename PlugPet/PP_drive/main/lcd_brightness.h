#pragma once
#include <math.h>
#include <stdint.h>

// RGB565 in panel byte order. Gamma leaves both black and peak white intact.
typedef struct {
    int level;
    uint16_t red[32], green[64], blue[32];
} lcd_gamma_t;

static inline void lcd_gamma_set(lcd_gamma_t *lut, int level)
{
    if (level == lut->level) return;
    lut->level = level;
    if (level == 100) return;
    float exponent = 100.0f / level;
    for (int i=0; i<64; ++i) {
        int g = (int)(63 * powf(i/63.0f, exponent) + 0.5f);
        lut->green[i] = __builtin_bswap16(g << 5);
        if (i<32) {
            int rb = (int)(31 * powf(i/31.0f, exponent) + 0.5f);
            lut->red[i] = __builtin_bswap16(rb << 11);
            lut->blue[i] = __builtin_bswap16(rb);
        }
    }
}

static inline void lcd_gamma_apply(const lcd_gamma_t *lut, uint16_t *buf, int count)
{
    if (lut->level == 100) return;
    for (int i=0; i<count; ++i) {
        unsigned c = __builtin_bswap16(buf[i]);
        buf[i] = lut->red[c>>11] | lut->green[(c>>5)&63] | lut->blue[c&31];
    }
}
