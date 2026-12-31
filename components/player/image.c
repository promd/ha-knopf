#include "image.h"
#include "lvgl.h"
#include "rom/tjpgd.h"
#include "src/libs/lodepng/lodepng.h"
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#define PNG_MAX 600             /* Kantenlänge; ein PNG braucht beim Entpacken acht Byte je Bildpunkt */
#define JPEG_MAX 6000

typedef struct { const uint8_t *in; size_t left; uint8_t *rgb; int w, h; } job_t;

static UINT feed(JDEC *jd, BYTE *buf, UINT n) {
    job_t *j = jd->device;
    if (n > j->left) n = j->left;
    if (buf) memcpy(buf, j->in, n);
    j->in += n;
    j->left -= n;
    return n;
}
static UINT put(JDEC *jd, void *data, JRECT *r) {
    job_t *j = jd->device;
    const uint8_t *p = data;
    int n = r->right - r->left + 1;
    for (int y = r->top; y <= r->bottom; y++, p += n * 3)
        if (y < j->h && r->left < j->w) memcpy(j->rgb + (y * j->w + r->left) * 3, p, 3 * (r->right < j->w ? n : j->w - r->left));
    return 1;
}
static uint8_t *from_jpeg(const uint8_t *data, size_t len, int size, int *w, int *h) {
    const size_t work = 3100;                   /* so viel braucht der Decoder im ROM */
    void *m = malloc(work);
    JDEC jd;
    job_t j = {data, len};
    if (m && jd_prepare(&jd, feed, m, work, &j) == JDR_OK && jd.width && jd.height && jd.width <= JPEG_MAX && jd.height <= JPEG_MAX) {
        int s = 0, least = jd.width < jd.height ? jd.width : jd.height;
        while (s < 3 && least >> (s + 1) >= size) s++;
        *w = j.w = jd.width >> s;
        *h = j.h = jd.height >> s;
        if (j.w && j.h && (j.rgb = calloc(j.w * j.h, 3)) && jd_decomp(&jd, put, s) != JDR_OK) { free(j.rgb); j.rgb = NULL; }
    }
    free(m);
    return j.rgb;
}
static uint8_t *from_png(const uint8_t *data, size_t len, int *w, int *h) {
    unsigned a = (unsigned)data[16] << 24 | data[17] << 16 | data[18] << 8 | data[19], b = (unsigned)data[20] << 24 | data[21] << 16 | data[22] << 8 | data[23];
    if (!a || !b || a > PNG_MAX || b > PNG_MAX) return NULL;
    unsigned char *out = NULL;
    unsigned error = lodepng_decode32(&out, &a, &b, data, len);
    lv_draw_buf_t *px = (lv_draw_buf_t *)out;
    uint8_t *rgb = !error && px ? malloc(a * b * 3) : NULL;
    if (rgb) for (unsigned i = 0; i < a * b; i++) {     /* durchsichtige Stellen auf Weiß */
        const uint8_t *p = px->data + i * 4;
        for (int c = 0; c < 3; c++) rgb[i * 3 + c] = (p[c] * p[3] + 255 * (255 - p[3])) / 255;
    }
    if (px) lv_draw_buf_destroy(px);
    *w = a;
    *h = b;
    return rgb;
}

uint16_t *image_load(const uint8_t *data, size_t len, int size) {
    static const uint8_t bayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
    int w = 0, h = 0;
    uint8_t *rgb = NULL;
    if (len > 32 && data[0] == 0xff && data[1] == 0xd8) rgb = from_jpeg(data, len, size, &w, &h);
    else if (len > 32 && !memcmp(data, "\x89PNG\r\n\x1a\n", 8)) rgb = from_png(data, len, &w, &h);
    if (!rgb) return NULL;
    uint16_t *out = malloc(size * size * 2);
    int least = w < h ? w : h, step = least * 256 / size, x0 = (w - least) * 128 + step / 2 - 128, y0 = (h - least) * 128 + step / 2 - 128;
    if (out) for (int y = 0; y < size; y++) for (int x = 0; x < size; x++) {
        int fx = x0 + x * step, fy = y0 + y * step, c[3];
        fx = fx < 0 ? 0 : fx, fy = fy < 0 ? 0 : fy;
        int ix = fx >> 8, iy = fy >> 8, kx = fx & 255, ky = fy & 255;
        int nx = ix + 1 < w ? 3 : 0, ny = iy + 1 < h ? w * 3 : 0;
        const uint8_t *p = rgb + (iy * w + ix) * 3;
        for (int i = 0; i < 3; i++) c[i] = ((p[i] * (256 - kx) + p[i + nx] * kx) * (256 - ky) + (p[i + ny] * (256 - kx) + p[i + nx + ny] * kx) * ky) >> 16;
        int t = bayer[y & 3][x & 3], r = c[0] + t / 2, g = c[1] + t / 4, b = c[2] + t / 2;
        out[y * size + x] = __builtin_bswap16((r > 255 ? 31 : r >> 3) << 11 | (g > 255 ? 63 : g >> 2) << 5 | (b > 255 ? 31 : b >> 3));
    }
    free(rgb);
    return out;
}
