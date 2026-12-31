/* Drehen um q Viertel im Uhrzeigersinn. Reines C, wird auch im Test auf dem PC geprüft. */
#pragma once
#include <stdint.h>
static inline void rotate_point(int q, int size, int x, int y, int *ox, int *oy) {
    int e = size - 1;
    switch (q & 3) {
    case 0: *ox = x; *oy = y; break;
    case 1: *ox = e - y; *oy = x; break;
    case 2: *ox = e - x; *oy = e - y; break;
    default: *ox = y; *oy = e - x;
    }
}
/* w x h Bildpunkte; bei 1 und 3 ist das Ergebnis h breit und w hoch */
static inline void rotate_pixels(int q, const uint16_t *in, uint16_t *out, int w, int h) {
    q &= 3;
    if (q == 2) { for (int i = 0, n = w * h; i < n; i++) out[n - 1 - i] = in[i]; return; }
    for (int y = 0; y < h; y++) {
        uint16_t *o = q == 1 ? out + h - 1 - y : q == 3 ? out + (w - 1) * h + y : out + y * w;
        int step = q == 1 ? h : q == 3 ? -h : 1;
        for (int x = 0; x < w; x++, o += step) *o = *in++;
    }
}
