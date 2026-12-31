#include "cover.h"
#include "music.h"
#include "rom/tjpgd.h"
#include <stdlib.h>
#include <string.h>

typedef struct { const uint8_t *in; size_t left; uint16_t *out; int dx, dy; } job_t;

static UINT feed(JDEC *jd, BYTE *buf, UINT n) {
    job_t *j = jd->device;
    if (n > j->left) n = j->left;
    if (buf) memcpy(buf, j->in, n);
    j->in += n;
    j->left -= n;
    return n;
}
static UINT put(JDEC *jd, void *data, JRECT *r) {
    static const uint8_t bayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
    job_t *j = jd->device;
    const uint8_t *p = data;
    for (int y = r->top + j->dy; y <= r->bottom + j->dy; y++) for (int x = r->left + j->dx; x <= r->right + j->dx; x++, p += 3) {
        if (x < 0 || y < 0 || x >= COVER || y >= COVER) continue;
        int t = bayer[y & 3][x & 3], R = p[0] + t / 2, G = p[1] + t / 4, B = p[2] + t / 2;
        R = R > 255 ? 31 : R >> 3, G = G > 255 ? 63 : G >> 2, B = B > 255 ? 31 : B >> 3;
        j->out[y * COVER + x] = __builtin_bswap16(R << 11 | G << 5 | B);
    }
    return 1;
}
bool cover_decode(const uint8_t *jpeg, size_t len, uint16_t *out) {
    const size_t work = 3100;                   /* so viel braucht der Decoder im ROM */
    void *w = malloc(work);
    JDEC jd;
    job_t j = {jpeg, len, out};
    bool ok = w && jd_prepare(&jd, feed, w, work, &j) == JDR_OK && jd.width && jd.height && jd.width <= 2 * COVER && jd.height <= 2 * COVER;
    if (ok) {
        memset(out, 0, COVER * COVER * 2);
        int s = jd.width > COVER || jd.height > COVER;
        j.dx = (COVER - (jd.width >> s)) / 2;
        j.dy = (COVER - (jd.height >> s)) / 2;
        ok = jd_decomp(&jd, put, s) == JDR_OK;
    }
    free(w);
    return ok;
}
