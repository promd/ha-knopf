#include "music.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

music_t music = {.volume = 30, .can_volume = true, .light = 0xffffff, .dark = 0x4fd1b5};
char music_host[16];

bool music_any(const music_t *m) { return m->linked && m->title[0]; }

bool music_turn(music_t *m, int n, uint32_t now) {
    if (!m->can_volume || (m != &music && !m->linked)) return false;
    int v = m->volume + 2 * n;
    v = v < 0 ? 0 : v > 100 ? 100 : v;
    m->volume_shown = true;
    m->volume_ms = now;
    if (v == m->volume) return false;
    m->volume = v;
    m->want_volume = true;
    return true;
}
bool music_tap(music_t *m) {
    if (!m->linked || (!m->playing && !m->can_play)) return false;
    m->want = m->playing ? MC_PAUSE : MC_PLAY;
    return true;
}
bool music_skip(music_t *m, int n) {
    if (!m->linked || !m->can_skip || !n) return false;
    int to = m->skip + n;
    m->skip = to > 100 ? 100 : to < -100 ? -100 : to;
    return true;
}
music_cmd_t music_take(music_t *m) {
    if (m->want_volume) { m->want_volume = false; return MC_VOLUME; }
    if (m->skip > 0) { m->skip--; return MC_NEXT; }
    if (m->skip < 0) { m->skip++; return MC_PREVIOUS; }
    music_cmd_t c = m->want;
    m->want = MC_NONE;
    return c;
}

static float luma(const float *c) { return c[0] * 0.3f + c[1] * 0.59f + c[2] * 0.11f; }
static uint32_t pack(const float *c) { return (uint32_t)c[0] << 16 | (uint32_t)c[1] << 8 | (uint32_t)c[2]; }
/* Zu dunkle Farben Richtung Weiß ziehen, bis sie die gewünschte Helligkeit haben */
static void lift(float *c, float to) {
    float l = luma(c);
    if (l >= to) return;
    float k = (to - l) / (255 - l);
    for (int i = 0; i < 3; i++) c[i] += (255 - c[i]) * k;
}
void music_colors(const uint16_t *px, uint32_t *light, uint32_t *dark) {
    struct { uint32_t n, sum[3]; } *bin = calloc(512, sizeof *bin);     /* landet auf dem Gerät im großen Speicher */
    if (!bin) return;
    for (int y = 4; y < COVER; y += 6) for (int x = 4; x < COVER; x += 6) {
        uint16_t p = __builtin_bswap16(px[y * COVER + x]);
        int c[3] = {(p >> 11) << 3, (p >> 5 & 63) << 2, (p & 31) << 3};
        int b = c[0] >> 5 << 6 | c[1] >> 5 << 3 | c[2] >> 5;
        bin[b].n++;
        for (int i = 0; i < 3; i++) bin[b].sum[i] += c[i];
    }
    float pick[2][3] = {{0}};
    for (int k = 0; k < 2; k++) {
        float best = -1;
        for (int b = 0; b < 512; b++) {
            if (bin[b].n < 12) continue;
            float c[3];
            for (int i = 0; i < 3; i++) c[i] = (float)bin[b].sum[i] / bin[b].n;
            float hi = fmaxf(c[0], fmaxf(c[1], c[2])), lo = fminf(c[0], fminf(c[1], c[2]));
            /* Häufig, kräftig und nicht zu dunkel; die zweite Farbe soll sich dazu deutlich absetzen */
            float s = sqrtf(bin[b].n) * (0.15f + (hi - lo) / 255) * (0.2f + hi / 255);
            if (k) {
                float d = 0;
                for (int i = 0; i < 3; i++) d += (c[i] - pick[0][i]) * (c[i] - pick[0][i]);
                s *= sqrtf(d) + 1;
            }
            if (s > best) { best = s; memcpy(pick[k], c, sizeof c); }
        }
    }
    free(bin);
    int a = luma(pick[0]) >= luma(pick[1]) ? 0 : 1;
    lift(pick[a], 175);
    lift(pick[!a], 90);
    *light = pack(pick[a]);
    *dark = pack(pick[!a]);
}

void music_bands(const uint16_t *level, int n) {
    static float top = 0.6f;
    float v[BANDS], peak = 0;
    if (n > BANDS) n = BANDS;
    for (int i = 0; i < n; i++) {
        v[i] = level[i] / 65535.0f + (level[i] ? 0.28f * i / n : 0);     /* Höhen sind in Musik von Natur aus leiser */
        if (v[i] > peak) peak = v[i];
    }
    /* Der lauteste Pegel der letzten Sekunden füllt die ganze Länge, sehr leise Stellen bleiben klein */
    top += (peak - top) * (peak > top ? 0.3f : 0.006f);
    if (top < 0.5f) top = 0.5f;
    for (int i = 0; i < n; i++) {
        float x = (v[i] - top) / 0.5f + 1;
        music.band[i] = x <= 0 ? 0 : x >= 1 ? 255 : (uint8_t)(x * 255);
    }
}
