#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

// Half-open coordinates in the panel's physical scan order.
typedef struct {
    int x0, y0, x1, y1;
    bool swap, flip_x, flip_y;
} lcd_region_t;

static inline lcd_region_t lcd_region(int n, int x0, int y0, int x1, int y1,
                                      int angle, int mirror)
{
    bool swap = angle == 90 || angle == 270;
    bool fx = (angle == 180 || angle == 90) ^ !!(mirror & 1);
    bool fy = (angle == 180 || angle == 270) ^ !!(mirror & 2);
    int l = swap ? y0 : x0, r = swap ? y1 : x1;
    int t = swap ? x0 : y0, b = swap ? x1 : y1;
    // Expand to pairs of RGB565 pixels for word-aligned DMA transfers.
    return (lcd_region_t){
        (fx ? n-r : l) & ~1, fy ? n-b : t,
        ((fx ? n-l : r)+1) & ~1, fy ? n-t : b,
        swap, fx, fy
    };
}

static inline void lcd_pack(uint16_t *out, const uint16_t *pixels, int n,
                            lcd_region_t a, int y, int rows)
{
    int w = a.x1-a.x0;
    int sy = a.flip_y ? n-1-y : y;
    int dy = a.flip_y ? -1 : 1;
    if (!a.swap) {
        if (!a.flip_y && !a.flip_x && w == n) {
            memcpy(out, pixels + y*n, rows*n*sizeof(*out));
            return;
        }
        for (int r=0; r<rows; ++r) {
            const uint16_t *src = pixels + (sy+dy*r)*n;
            if (!a.flip_x) memcpy(out+r*w, src+a.x0, w*sizeof(*out));
            else for (int x=0; x<w; ++x) out[r*w+x]=src[n-1-a.x0-x];
        }
    } else {
        // Keep PSRAM reads contiguous and transpose in internal RAM.
        for (int x=0; x<w; ++x) {
            const uint16_t *src = pixels + (a.flip_x ? n-1-a.x0-x : a.x0+x)*n + sy;
            for (int r=0; r<rows; ++r) out[r*w+x]=src[dy*r];
        }
    }
}
