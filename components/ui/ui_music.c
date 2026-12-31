/* Läuft gerade und Spektrum. Beide Hintergründe werden in eigene Bilder gerechnet, LVGL kopiert sie nur noch:
 * das Cover einmal je Titel, von den Strahlen nur die, die sich bewegt haben. */
#include "draw.h"
#include "media.h"
#include "music.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define RAYS (2 * BANDS)
#define RAY_IN 96           /* Beginn und größte Länge der Strahlen */
#define RAY_LEN 72
#define RAY_FROM 92         /* bis hierhin reicht die runde Kappe nach innen */
#define DISC 84             /* Halbmesser des Covers in der Mitte */
#define KEY_Y 266
#define SPEC_MS 30

static music_t *M = &music;     /* der gerade gezeigte Player */
static lv_obj_t *now_v, *spec_v, *vol_v, *n_title, *n_artist, *s_title, *s_artist, *v_number, *v_text, *n_room;
static uint16_t *now_px, *spec_px;
static lv_image_dsc_t now_img, spec_img;

/* Alle Bildpunkte eines Strahls: Lage im Bild, Abstand entlang (ab RAY_FROM) und quer, in Achteln */
typedef struct { uint32_t at : 17, along : 10, across : 5; } dot_t;
static dot_t *dots;
static uint32_t ray_at[RAYS + 1];
static uint8_t (*cap)[32], (*tip)[32];          /* Deckung 0..16 von Strahlende und Spitzenpunkt */
static uint32_t shade[BANDS];
static uint16_t (*tone)[17];

static float len[BANDS], peak[BANDS], slide = 1, dim;
static uint16_t last_len[BANDS], last_peak[BANDS];
static uint32_t cover_rev = UINT32_MAX, spec_ms;
static int side;                                /* 0 Läuft gerade, 1 Spektrum */
static struct { bool any, linked, playing, skip, has_cover, room; int turn, pages; uint8_t volume; } S;

static const uint8_t bayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
static uint16_t pack(int r, int g, int b, int x, int y) {
    int t = bayer[y & 3][x & 3];
    r = LV_MIN(255, r + t / 2) >> 3, g = LV_MIN(255, g + t / 4) >> 2, b = LV_MIN(255, b + t / 2) >> 3;
    return __builtin_bswap16(r << 11 | g << 5 | b);
}
static uint16_t flat(uint32_t c) { return __builtin_bswap16((c >> 19 & 31) << 11 | (c >> 10 & 63) << 5 | (c >> 3 & 31)); }
static uint32_t mix(uint32_t a, uint32_t b, int k, int n) {     /* k/n von b */
    uint32_t o = 0;
    for (int s = 0; s < 24; s += 8) o |= (uint32_t)(((int)(a >> s & 255) * (n - k) + (int)(b >> s & 255) * k) / n) << s;
    return o;
}
/* Bildpunkt des Covers über INK gelegt, op = Deckung des dunklen Schleiers 0..255 */
static uint16_t veil(uint16_t p, int op, int x, int y) {
    p = __builtin_bswap16(p);
    int r = p >> 11, g = p >> 5 & 63, b = p & 31, q = 255 - op;
    r = r << 3 | r >> 2, g = g << 2 | g >> 4, b = b << 3 | b >> 2;
    if (!op) return __builtin_bswap16(p);
    return pack((r * q + 0x10 * op) / 255, (g * q + 0x20 * op) / 255, (b * q + 0x2b * op) / 255, x, y);
}

static void image(lv_image_dsc_t *d, const uint16_t *px) {
    *d = (lv_image_dsc_t){.header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB565_SWAPPED, .w = SIZE, .h = SIZE, .stride = SIZE * 2},
                          .data_size = SIZE * SIZE * 2, .data = (const uint8_t *)px};
}
static void make_rays(void) {
    cap = malloc(2048);
    tip = cap + 32;
    tone = calloc(BANDS, sizeof *tone);
    if (!cap || !tone) return;
    for (int i = 0; i < 32; i++) for (int k = 0; k < 32; k++) {
        float d = sqrtf(i * i + k * k) / 8;
        cap[i][k] = 16 * LV_CLAMP(0, 3.5f - d, 1);
        tip[i][k] = 16 * LV_CLAMP(0, 2.7f - d, 1);
    }
    uint8_t *owner = malloc(SIZE * SIZE);
    if (!owner) return;
    for (int pass = 0; pass < 2; pass++) {
        static uint32_t fill[RAYS];
        for (int y = 0; y < SIZE; y++) for (int x = 0; x < SIZE; x++) {
            int at = y * SIZE + x;
            if (pass && owner[at] == 255) continue;
            float dx = x - MID + 0.5f, dy = y - MID + 0.5f, r2 = dx * dx + dy * dy;
            if (!pass) owner[at] = 255;
            if (r2 < RAY_FROM * RAY_FROM || r2 > 176 * 176) continue;
            float turn = atan2f(dy, dx) / 6.2831853f - 0.25f;       /* 0 = unten */
            if (turn < 0) turn += 1;
            int j = (int)(turn * RAYS) % RAYS;
            float t = 6.2831853f * (0.25f + (j + 0.5f) / RAYS), c = cosf(t), s = sinf(t);
            int along = lroundf((dx * c + dy * s - RAY_FROM) * 8), across = lroundf(fabsf(dy * c - dx * s) * 8);
            if (along < 0 || along > 1023 || across > 31) continue;
            if (!pass) { owner[at] = j; ray_at[j + 1]++; continue; }
            dots[ray_at[j] + fill[j]++] = (dot_t){at, along, across};
        }
        if (pass) break;
        for (int j = 0; j < RAYS; j++) ray_at[j + 1] += ray_at[j];
        dots = malloc(ray_at[RAYS] * sizeof *dots);
        if (!dots) break;
    }
    free(owner);
}
static void draw_ray(int j, int band) {
    int length = last_len[band], top = last_peak[band] + 5 * 8;
    for (uint32_t i = ray_at[j]; i < ray_at[j + 1]; i++) {
        dot_t d = dots[i];
        int pos = d.along - (RAY_IN - RAY_FROM) * 8;
        int off = pos < 0 ? -pos : pos > length ? pos - length : 0, up = abs(pos - top);
        int k = off < 32 ? cap[off][d.across] : 0, w = up < 32 ? tip[up][d.across] : 0;
        spec_px[d.at] = !w ? tone[band][k] : flat(mix(mix(INK, shade[band], k, 16), 0xffffff, w, 16));
    }
}
static void draw_disc(void) {
    for (int y = -DISC; y < DISC; y++) for (int x = -DISC; x < DISC; x++) {
        float r = sqrtf((x + 0.5f) * (x + 0.5f) + (y + 0.5f) * (y + 0.5f));
        if (r > DISC + 0.5f) continue;
        int edge = r > DISC - 0.5f ? 255 * (DISC + 0.5f - r) : 255;
        int cx = (x + DISC) * SIZE / (2 * DISC), cy = (y + DISC) * SIZE / (2 * DISC);
        uint16_t p = M->cover ? M->cover[cy * SIZE + cx] : flat(0x3a5566);
        spec_px[(y + MID) * SIZE + x + MID] = veil(p, 255 - (255 - 158) * edge / 255, x & 3, y & 3);
    }
}
/* Neues Cover oder neue Farben: beide Hintergründe neu rechnen. Der Aufrufer hält die Sperre. */
static void bake(void) {
    cover_rev = M->cover_rev;
    for (int y = 0; y < SIZE; y++) {
        int op = y < 90 ? 0 : y < 185 ? (y - 90) * 200 / 95 : y < 300 ? 200 + (y - 185) * 45 / 115 : 245;
        for (int x = 0; x < SIZE; x++) now_px[y * SIZE + x] = M->cover ? veil(M->cover[y * SIZE + x], op, x, y) : flat(INK);
    }
    draw_disc();
    for (int b = 0; b < BANDS; b++) {
        shade[b] = mix(M->dark, M->light, b, BANDS - 1);
        for (int k = 0; k <= 16; k++) tone[b][k] = flat(mix(INK, shade[b], k, 16));
        last_len[b] = UINT16_MAX;
    }
}

/* ---------- Zeichnen ---------- */

static void tri(lv_layer_t *l, float x, float y, float r, int dir) {
    lv_draw_triangle_dsc_t t;
    lv_draw_triangle_dsc_init(&t);
    t.color = lv_color_white();
    t.opa = LV_OPA_COVER;
    t.p[0].x = x - dir * r * 0.6f; t.p[0].y = y - r;
    t.p[1].x = x + dir * r; t.p[1].y = y;
    t.p[2].x = x - dir * r * 0.6f; t.p[2].y = y + r;
    lv_draw_triangle(l, &t);
}
static void background(lv_layer_t *l, const lv_image_dsc_t *img, int x) {
    lv_draw_image_dsc_t d;
    lv_draw_image_dsc_init(&d);
    d.src = img;
    lv_area_t ar = {x, 0, x + SIZE - 1, SIZE - 1};
    lv_draw_image(l, &d, &ar);
}
static void dots_row(lv_layer_t *l, int x, int at) {
    if (S.pages > 1) for (int i = 0; i < S.pages; i++) ui_circle(l, x + MID - 8 * (S.pages - 1) + i * 16, 322, i == at ? 4 : 3, 0xffffff, i == at ? 255 : 128);
}
static void now_draw(lv_event_t *e) {
    lv_layer_t *l = lv_event_get_layer(e);
    lv_area_t c;
    lv_obj_get_coords(now_v, &c);
    int x = c.x1;
    background(l, &now_img, x);
    if (!S.has_cover) {
        lv_draw_image_dsc_t d;
        lv_draw_image_dsc_init(&d);
        d.src = &icon_music;
        int y = S.room ? 50 : S.any ? 26 : 36;
        if (S.room) { d.scale_x = d.scale_y = 200; d.pivot.x = d.pivot.y = 64; }
        lv_area_t ar = {x + MID - 64, y, x + MID + 63, y + 127};
        lv_draw_image(l, &d, &ar);
    }
    if (S.room) {
        lv_point_t size;
        lv_text_get_size(&size, lv_label_get_text(n_room), &font_16, 0, 0, 170, LV_TEXT_FLAG_NONE);
        int w = LV_MIN(170, size.x) + 28;
        ui_rect(l, x + MID - w / 2, 28, w, 28, INK, 190, 14);
    }
    if (S.any) {
        if (S.playing) { ui_rect(l, x + 168, KEY_Y - 14, 9, 28, 0xffffff, LV_OPA_COVER, 3); ui_rect(l, x + 184, KEY_Y - 14, 9, 28, 0xffffff, LV_OPA_COVER, 3); }
        else tri(l, x + 177, KEY_Y, 15, 1);
        if (S.skip) for (int d = -1; d <= 1; d += 2) {
            int kx = x + MID + d * 76;
            tri(l, kx - d * 3, KEY_Y, 11, d);
            ui_rect(l, kx + d * 10 - 2, KEY_Y - 11, 4, 22, 0xffffff, LV_OPA_COVER, 2);
        }
        if (S.turn >= 0 && !x) {
            ui_arc(l, 176, 5, 0, 360, 0xffffff, 56);
            ui_arc(l, 176, 5, 270, 270 + S.turn / 2.0f, 0xffffff, LV_OPA_COVER);
        }
    }
    dots_row(l, x, 0);
}
static void spec_draw(lv_event_t *e) {
    lv_layer_t *l = lv_event_get_layer(e);
    lv_area_t c;
    lv_obj_get_coords(spec_v, &c);
    background(l, &spec_img, c.x1);
    if (!S.playing) tri(l, c.x1 + 178, 132, 12, 1);
}
static void vol_draw(lv_event_t *e) {
    lv_layer_t *l = lv_event_get_layer(e);
    lv_opa_t o = 255 * dim;
    ui_rect(l, 0, 0, SIZE, SIZE, INK, 248 * dim, 0);
    ui_arc(l, 169, 14, 135, 405, 0x2c4454, o);
    ui_arc(l, 169, 14, 135, 135 + 2.7f * S.volume, 0xff6a2b, o);
}

static void title(lv_obj_t *o, const char *t, int width, const lv_font_t *big, const lv_font_t *small) {
    if (small) {
        lv_point_t size;
        lv_text_get_size(&size, t, big, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        const lv_font_t *f = size.x > width ? small : big;
        if (lv_obj_get_style_text_font(o, 0) != f) { lv_obj_set_style_text_font(o, f, 0); ui_one_line(o, width, f); }
    }
    ui_set_text(o, t);
}

/* ---------- Mediathek ---------- */

/* Die Cover laufen als Kreise vorbei, das mittlere groß. Sie werden in einen eigenen Streifen gerechnet. */
#define STRIP_Y 58
#define STRIP_H 148
static lv_obj_t *lib_v, *l_name, *l_by, *l_kind;
static uint16_t *strip;
static lv_image_dsc_t strip_img;
static float lib_at, lib_to;

static void lib_draw(lv_event_t *e) {
    lv_layer_t *l = lv_event_get_layer(e);
    lv_draw_image_dsc_t d;
    if (lib_kind() != LIB_ROOT && lib_count() && strip) {
        lv_draw_image_dsc_init(&d);
        d.src = &strip_img;
        lv_area_t ar = {0, STRIP_Y, SIZE - 1, STRIP_Y + STRIP_H - 1};
        lv_draw_image(l, &d, &ar);
    }
    if (S.pages) dots_row(l, 0, S.pages - 1);
}
static void disc(int i, float d) {
    static const uint32_t tint[] = {0x3a5566, 0x4b4a6b, 0x2f5f5b, 0x6a4a4f};
    float m = LV_MIN(fabsf(d), 1), r = 72 - 34 * m, cx = MID + d * 112, cy = 132 + 12 * m - STRIP_Y;
    const uint16_t *px = lib_cover(i);
    uint16_t plain = flat(tint[i & 3]);
    float in = (r - 0.5f) * (r - 0.5f), out = (r + 0.5f) * (r + 0.5f), step = CELL / (2 * r);
    for (int y = LV_MAX(0, (int)(cy - r)); y <= LV_MIN(STRIP_H - 1, (int)(cy + r)); y++) for (int x = LV_MAX(0, (int)(cx - r)); x <= LV_MIN(SIZE - 1, (int)(cx + r)); x++) {
        float dx = x + 0.5f - cx, dy = y + 0.5f - cy, q = dx * dx + dy * dy;
        if (q > out) continue;
        int sx = (dx + r) * step, sy = (dy + r) * step;
        uint16_t p = px ? px[LV_CLAMP(0, sy, CELL - 1) * CELL + LV_CLAMP(0, sx, CELL - 1)] : plain;
        if (!px) {                              /* Schallplatte als Platzhalter */
            float k = q / (r * r);
            if (k < 0.012f) p = flat(INK);
            else if (k < 0.13f) p = flat(0xc9b6f2);
        }
        strip[y * SIZE + x] = q > in ? veil(p, 255 * LV_CLAMP(0, sqrtf(q) - r + 0.5f, 1), x, y) : p;
    }
}
void music_ui_library(int sel, int source, bool entered) {
    static uint32_t rev;
    static lib_kind_t last_kind;
    static bool off;
    const char *why = media_why(source), *name = "", *by = "";
    int n = lib_count(), at;
    bool list = lib_kind() != LIB_ROOT;
    S.pages = core_music_pages(&at);
    entered |= lib_kind() != last_kind || off != !!why;
    last_kind = lib_kind();
    off = why;
    if (list && n) { name = lib_item(sel)->name; by = lib_item(sel)->by; }
    else if (why) { name = "Mediathek"; by = why; }
    else if (list) name = lib_state() == LIB_LOADING ? "Lädt" : lib_state() == LIB_FAILED ? "Nicht verfügbar" : "Nichts gefunden";
    bool text = list || why;
    title(l_name, name, 290, &font_34, &font_22);
    title(l_by, by, 270, &font_18, NULL);
    title(l_kind, list ? lib_name[lib_kind()] : "", 200, &font_16, NULL);
    lv_obj_align(l_name, LV_ALIGN_CENTER, 0, n && list ? 56 : 0);
    lv_obj_align(l_by, LV_ALIGN_CENTER, 0, n && list ? 90 : 34);
    ui_show(l_name, text);
    ui_show(l_by, text);
    ui_show(l_kind, list);
    ui_show(lib_v, true);
    bool moved = entered || rev != lib_revision();
    rev = lib_revision();
    if (entered) lib_at = sel;
    lib_to = sel;
    if (fabsf(lib_to - lib_at) > 6) lib_at = lib_to - (lib_to > lib_at ? 6 : -6);
    moved |= ui_ease(&lib_at, lib_to, 0.25f);
    if (!moved) return;
    if (list && n && strip) {
        uint16_t bg = flat(INK);
        for (int i = 0; i < SIZE * STRIP_H; i++) strip[i] = bg;
        int near = lroundf(lib_at);
        for (int k = 2; k >= 0; k--) for (int s = -1; s <= (k ? 1 : -1); s += 2) {     /* das mittlere zuletzt */
            int i = near + s * k;
            if (i >= 0 && i < n && fabsf(i - lib_at) < 1.95f) disc(i, i - lib_at);
        }
    }
    lv_obj_invalidate(lib_v);
}

int music_ui_part(int x, int y, view_t view) {
    if (view != VIEW_NOW || !S.any || !S.skip || LV_ABS(y - KEY_Y) > 40) return 0;
    return LV_ABS(x - 104) < 38 ? -1 : LV_ABS(x - 256) < 38 ? 1 : 0;
}
void music_ui_hide(void) {
    ui_show(now_v, false);
    ui_show(spec_v, false);
    ui_show(vol_v, false);
    ui_show(lib_v, false);
}

static void frame_rays(uint32_t now) {
    float dt = LV_MIN(100, now - spec_ms);
    spec_ms = now;
    /* Schnell hoch, langsam fallen, unabhängig von der Bildrate */
    float up = 1 - expf(-dt / 28), down = 1 - expf(-dt / 110);
    bool moved = false;
    for (int b = 0; b < BANDS; b++) {
        float to = S.playing ? M->band[b] / 255.0f : 0;
        len[b] += (to - len[b]) * (to > len[b] ? up : down);
        peak[b] = LV_MAX(len[b], peak[b] - dt * 0.00045f);
        int a = lroundf(len[b] * RAY_LEN * 8), p = lroundf(peak[b] * RAY_LEN * 8);
        if (last_len[b] != UINT16_MAX && abs(a - last_len[b]) < 3 && abs(p - last_peak[b]) < 3 && (a || !last_len[b]) && (p || !last_peak[b])) continue;
        last_len[b] = a;
        last_peak[b] = p;
        draw_ray(b, b);
        draw_ray(RAYS - 1 - b, b);
        moved = true;
    }
    if (moved) lv_obj_invalidate(spec_v);
}

void music_ui_frame(view_t view, int source, bool entered, uint32_t now) {
    if (!now_px || !spec_px || !dots) return;
    ui_show(lib_v, false);
    if (M != media_music(source)) { M = media_music(source); entered = true; cover_rev = M->cover_rev - 1; }
    int to = view == VIEW_SPECTRUM;
    bool redraw = entered;
    if (cover_rev != M->cover_rev) { bake(); redraw = true; }
    typeof(S) was = S;
    S.any = music_any(M);
    S.linked = M->linked;
    S.playing = M->playing && S.any;
    S.skip = M->can_skip;
    S.has_cover = M->cover;
    S.volume = M->volume;
    S.turn = S.any && M->len ? LV_MIN(720, (uint64_t)M->pos * 720 / M->len) : -1;
    S.pages = core_music_pages(NULL);
    const media_t *far = media_is_own(source) ? NULL : media_at(source);
    S.room = far;
    redraw |= was.pages != S.pages || was.room != S.room || was.any != S.any || was.playing != S.playing || was.skip != S.skip || was.has_cover != S.has_cover || was.turn != S.turn;

    const char *t = S.any ? M->title : S.linked ? "Nichts läuft" : far ? "Nicht erreichbar" : "Nicht verbunden";
    const char *s = S.any ? M->artist : S.linked ? (media_target(source) ? "Tippen für die Mediathek" : far ? "" : "Starte etwas in Music Assistant") : far ? "" : "Suche Music Assistant";
    ui_set_text(n_room, far ? core_app_title() : "");
    ui_show(n_room, far);
    title(n_title, t, 296, &font_34, &font_22);
    title(n_artist, s, 270, &font_18, NULL);
    title(s_title, t, 146, &font_22, &font_18);
    title(s_artist, S.any ? s : "", 136, &font_16, NULL);

    if (entered) { slide = to; dim = 0; }
    if (side != to || entered) { side = to; spec_ms = now; }
    ui_ease(&slide, to, 0.28f);
    if (fabsf(slide - to) < 0.004f) slide = to;
    int x = -lroundf(slide * SIZE);
    if (lv_obj_get_x(now_v) != x) { lv_obj_set_x(now_v, x); lv_obj_set_x(spec_v, x + SIZE); }
    ui_show(now_v, x > -SIZE);
    ui_show(spec_v, x < 0);
    if (redraw) { lv_obj_invalidate(now_v); lv_obj_invalidate(spec_v); }
    if (x < 0 && (now - spec_ms >= SPEC_MS || entered)) frame_rays(now);

    bool moved = ui_ease(&dim, M->volume_shown, M->volume_shown ? 0.5f : 0.25f);
    ui_show(vol_v, dim > 0.01f);
    if (dim > 0.01f && (moved || was.volume != S.volume)) {
        char b[8];
        lv_snprintf(b, sizeof b, "%d", S.volume);
        ui_set_text(v_number, b);
        lv_obj_set_style_text_opa(v_number, 255 * dim, 0);
        lv_obj_set_style_text_opa(v_text, 255 * dim, 0);
        lv_obj_invalidate(vol_v);
    }
}

void music_ui_init(lv_obj_t *scr) {
    now_px = calloc(SIZE * SIZE, 2);
    spec_px = malloc(SIZE * SIZE * 2);
    if (spec_px) for (int i = 0; i < SIZE * SIZE; i++) spec_px[i] = flat(INK);
    make_rays();
    image(&now_img, now_px);
    image(&spec_img, spec_px);

    now_v = ui_plain(scr);
    lv_obj_add_event_cb(now_v, now_draw, LV_EVENT_DRAW_MAIN, NULL);
    n_title = ui_label(now_v, &font_34, 0xffffff, 188);
    ui_one_line(n_title, 296, &font_34);
    n_artist = ui_label(now_v, &font_18, 0xe4ebef, 221);
    ui_one_line(n_artist, 270, &font_18);

    n_room = ui_label(now_v, &font_16, 0xffffff, 42);
    ui_one_line(n_room, 170, &font_16);

    spec_v = ui_plain(scr);
    lv_obj_add_event_cb(spec_v, spec_draw, LV_EVENT_DRAW_MAIN, NULL);
    s_title = ui_label(spec_v, &font_22, 0xffffff, 174);
    ui_one_line(s_title, 146, &font_22);
    s_artist = ui_label(spec_v, &font_16, 0xe4ebef, 200);
    ui_one_line(s_artist, 136, &font_16);

    strip = malloc(SIZE * STRIP_H * 2);
    image(&strip_img, strip);
    strip_img.header.h = STRIP_H;
    strip_img.data_size = SIZE * STRIP_H * 2;
    lib_v = ui_plain(scr);
    lv_obj_add_event_cb(lib_v, lib_draw, LV_EVENT_DRAW_MAIN, NULL);
    l_name = ui_label(lib_v, &font_34, 0xffffff, 236);
    ui_one_line(l_name, 290, &font_34);
    l_by = ui_label(lib_v, &font_18, 0xc3d0d8, 270);
    ui_one_line(l_by, 270, &font_18);
    l_kind = ui_label(lib_v, &font_16, 0x8fa3af, 36);
    ui_one_line(l_kind, 200, &font_16);

    vol_v = ui_plain(scr);
    lv_obj_add_event_cb(vol_v, vol_draw, LV_EVENT_DRAW_MAIN, NULL);
    v_number = ui_label(vol_v, &font_96, 0xffffff, 166);
    v_text = ui_label(vol_v, &font_18, 0xc3d0d8, 236);
    lv_label_set_text(v_text, "Lautstärke");
    music_ui_hide();
}
