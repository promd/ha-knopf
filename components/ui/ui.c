#include "ui.h"
#include "draw.h"
#include "media.h"
#include "music.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern const lv_image_dsc_t icon_covers, icon_light, icon_awning, icon_climate, icon_energy, icon_power, icon_play,
    icon_lock, icon_home, icon_sofa, icon_bed, icon_leaf, icon_car, icon_gear;

#define FRAME_MS 16
#define SWIPE_PX 28
#define TAP_PX 14        /* mehr Bewegung ist kein Tippen mehr */
#define LIST_N 7
/* Farbrad: innen Weiß, außen kräftig, Rot oben */
#define WHEEL_R 153
#define SAT_IN 106
#define SAT_OUT 138
#define FX_Y 326        /* Mitte der Effekt-Taste */

static ui_hooks_t hooks;
static lv_obj_t *menu, *list, *dial, *msg;
static lv_obj_t *icons[MAX_APPS + 2], *menu_name, *menu_hint;
static lv_obj_t *rows[LIST_N], *list_head;
static lv_obj_t *d_title, *d_number, *d_status, *d_counter;
static lv_obj_t *m_title, *m_text;

/* Animierte Größen: laufen jeden Frame weich auf ihr Ziel zu */
static struct {
    float menu, menu_to, sel, sel_to;
    float frac, mark, cover, glow, level, intro, slide, engage;
    lv_color_t warm;
} a;
static nav_t shown_nav = {.view = VIEW_MENU};
static dial_t D;                /* zuletzt gezeichneter Stand */
static kind_t scene;
static bool first = true;

static char pending_title[32], pending_text[200];
static bool pending_msg, msg_on;

static uint32_t now(void) { return hooks.now ? hooks.now() : lv_tick_get(); }

bool ui_ease(float *v, float to, float k) {
    float d = to - *v;
    if (fabsf(d) < 0.002f) { if (d == 0) return false; *v = to; return true; }
    *v += d * k;
    return true;
}

/* ---------- Zeichnen ---------- */

void ui_rect(lv_layer_t *l, int x, int y, int w, int h, uint32_t c, lv_opa_t opa, int radius) {
    if (w <= 0 || h <= 0 || opa < 3) return;
    lv_draw_rect_dsc_t r;
    lv_draw_rect_dsc_init(&r);
    r.bg_color = lv_color_hex(c);
    r.bg_opa = opa;
    r.radius = radius;
    lv_area_t ar = {x, y, x + w - 1, y + h - 1};
    lv_draw_rect(l, &r, &ar);
}
void ui_circle(lv_layer_t *l, float x, float y, float r, uint32_t c, lv_opa_t opa) {
    ui_rect(l, lroundf(x - r), lroundf(y - r), lroundf(2 * r), lroundf(2 * r), c, opa, LV_RADIUS_CIRCLE);
}
void ui_arc(lv_layer_t *l, int r_out, int width, float from, float to, uint32_t c, lv_opa_t opa) {
    if (to - from < 0.3f) return;
    lv_draw_arc_dsc_t d;
    lv_draw_arc_dsc_init(&d);
    d.color = lv_color_hex(c);
    d.opa = opa;
    d.width = width;
    d.center.x = d.center.y = MID;
    d.radius = r_out;
    d.start_angle = from;
    d.end_angle = to;
    lv_draw_arc(l, &d);
}

static void draw_window(lv_layer_t *l, bool awning) {
    int edge = lroundf(a.cover * SIZE / 100);      /* Unterkante von Rollo oder Markise */
    if (edge < 330) {
        ui_rect(l, 0, 0, SIZE, SIZE, 0x6cc3f5, LV_OPA_COVER, 0);
        ui_circle(l, 262, 88, 26, 0xffe27a, LV_OPA_COVER);
        ui_circle(l, 70, 420, 200, 0x3fa37c, LV_OPA_COVER);
        ui_circle(l, 300, 440, 225, 0x3fa37c, LV_OPA_COVER);
        ui_circle(l, 170, 520, 240, 0x1f6f5b, LV_OPA_COVER);
    }
    if (edge <= 0) return;
    if (awning) {
        ui_rect(l, 0, 0, SIZE, edge, 0xfff6ea, LV_OPA_COVER, 0);
        for (int x = 0; x < SIZE; x += 48) ui_rect(l, x, 0, 24, edge, 0xff8a5c, LV_OPA_COVER, 0);
        ui_rect(l, 0, edge - 12, SIZE, 12, 0xb8502a, LV_OPA_COVER, 0);
    } else {
        ui_rect(l, 0, 0, SIZE, edge, 0xf3efe6, LV_OPA_COVER, 0);
        for (int y = edge - 32; y > 0; y -= 22) ui_rect(l, 0, y, SIZE, 3, 0xc4bcab, LV_OPA_COVER, 0);
        ui_rect(l, 0, edge - 10, SIZE, 10, 0x8f8672, LV_OPA_COVER, 0);
    }
}

static void draw_stars(lv_layer_t *l, lv_opa_t opa) {
    uint32_t s = 7;
    for (int i = 0; i < 38; i++) {
        s = s * 1103515245u + 12345u;
        float ang = (s >> 16 & 1023) * 0.0061359f;
        s = s * 1103515245u + 12345u;
        float r = 102 + (s >> 16 & 1023) * 0.044f;
        ui_circle(l, MID + r * cosf(ang), MID + r * sinf(ang), 1.5f + (i % 3) * 0.75f, 0xffffff, opa);
    }
}

static uint16_t *wheel_px;
static lv_image_dsc_t wheel_img;
static void polar(float dx, float dy, float *hue, float *sat) {
    *hue = atan2f(dx, -dy) * 57.29578f;
    if (*hue < 0) *hue += 360;
    *sat = LV_CLAMP(0, (sqrtf(dx * dx + dy * dy) - SAT_IN) * 100 / (SAT_OUT - SAT_IN), 100);
}
/* Einmal beim Start rechnen, danach nur noch kopieren */
static void make_wheel(void) {
    static const uint8_t bayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
    int n = 2 * WHEEL_R;
    wheel_px = calloc(n * n, 2);
    if (!wheel_px) return;
    for (int y = 0; y < n; y++) for (int x = 0; x < n; x++) {
        float dx = x - WHEEL_R + 0.5f, dy = y - WHEEL_R + 0.5f, r = dx * dx + dy * dy, h, s;
        if (r < 55 * 55 || r > (WHEEL_R + 1) * (WHEEL_R + 1)) continue;     /* liegt unter Mitte oder Ring */
        polar(dx, dy, &h, &s);
        uint32_t c = core_rgb(h, s);
        int t = bayer[y & 3][x & 3];                                        /* gegen sichtbare Farbstufen */
        int R = LV_MIN(255, (c >> 16) + t / 2) >> 3, G = LV_MIN(255, (c >> 8 & 255) + t / 4) >> 2, B = LV_MIN(255, (c & 255) + t / 2) >> 3;
        uint16_t p = R << 11 | G << 5 | B;
        wheel_px[y * n + x] = p << 8 | p >> 8;
    }
    wheel_img = (lv_image_dsc_t){.header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB565_SWAPPED, .w = n, .h = n, .stride = n * 2},
                                 .data_size = n * n * 2, .data = (const uint8_t *)wheel_px};
}
static void draw_wheel(lv_layer_t *l) {
    if (!wheel_px) return;
    lv_draw_image_dsc_t d;
    lv_draw_image_dsc_init(&d);
    d.src = &wheel_img;
    lv_area_t ar = {MID - WHEEL_R, MID - WHEEL_R, MID + WHEEL_R - 1, MID + WHEEL_R - 1};
    lv_draw_image(l, &d, &ar);
    /* Dunkler mit der Lampe, die Farben bleiben aber auch bei ausgeschaltetem Licht erkennbar */
    ui_rect(l, ar.x1, ar.y1, 2 * WHEEL_R, 2 * WHEEL_R, INK, 175 * (1 - a.glow), 0);
}

static void ray(lv_layer_t *l, float x, float y, float dx, float dy, uint32_t c) {     /* Spitze eines Sterns */
    lv_draw_triangle_dsc_t t;
    lv_draw_triangle_dsc_init(&t);
    t.color = lv_color_hex(c);
    t.opa = LV_OPA_COVER;
    t.p[0].x = x + dx; t.p[0].y = y + dy;
    t.p[1].x = x - dy * 0.27f; t.p[1].y = y + dx * 0.27f;
    t.p[2].x = x + dy * 0.27f; t.p[2].y = y - dx * 0.27f;
    lv_draw_triangle(l, &t);
}
static void star(lv_layer_t *l, float x, float y, float r, uint32_t c) {
    ray(l, x, y, r, 0, c); ray(l, x, y, -r, 0, c); ray(l, x, y, 0, r, c); ray(l, x, y, 0, -r, c);
    ui_circle(l, x, y, r * 0.3f, c, LV_OPA_COVER);
}
static void draw_effect_button(lv_layer_t *l) {
    uint32_t c = D.effect_on ? INK : 0xffffff;
    ui_circle(l, MID, FX_Y, 29, INK, LV_OPA_COVER);
    ui_circle(l, MID, FX_Y, 25, D.effect_on ? 0xffc94d : 0x2c4454, LV_OPA_COVER);
    star(l, MID - 4, FX_Y + 3, 14, c);
    star(l, MID + 10, FX_Y - 10, 7, c);
}

static void dial_draw(lv_event_t *e) {
    lv_layer_t *l = lv_event_get_layer(e);
    switch (scene) {
    case E_COVER: draw_window(l, false); break;
    case E_AWNING: draw_window(l, true); break;
    case E_LIGHT:
    case E_SWITCH: {
        if (D.wheel) { draw_wheel(l); break; }
        lv_color_t c = lv_color_mix(lv_color_hex(0xffd27a), lv_color_hex(0x1c2540), D.stars ? 0 : a.glow * 255);
        ui_rect(l, 0, 0, SIZE, SIZE, lv_color_to_u32(c) & 0xffffff, LV_OPA_COVER, 0);
        if (D.stars) draw_stars(l, a.glow * 255);
        break;
    }
    case E_CLIMATE:
        ui_rect(l, 0, 0, SIZE, SIZE, lv_color_to_u32(a.warm) & 0xffffff, LV_OPA_COVER, 0);
        ui_arc(l, 115, 5, 0, 360, 0xffffff, 120);
        ui_arc(l, 133, 5, 0, 360, 0xffffff, 70);
        break;
    default: {
        int y = 336 - lroundf(a.level * 3.12f);
        ui_rect(l, 0, 0, SIZE, y, 0x263b4a, LV_OPA_COVER, 0);
        ui_rect(l, 0, y, SIZE, SIZE - y, D.color, LV_OPA_COVER, 0);
    }
    }
    ui_arc(l, 184, 32, 0, 360, INK, LV_OPA_COVER);
    /* Schmaler Ring: blättern. Breiter Ring mit Griff: einstellen. */
    int w = 4 + lroundf(6 * a.engage), out = 168 + lroundf(3 * a.engage);
    ui_arc(l, out, w, 135, 405, 0x3a4f5c, LV_OPA_COVER);
    ui_arc(l, out, w, 135, 135 + 2.7f * a.frac * a.intro, D.color, LV_OPA_COVER);
    if (D.effects) draw_effect_button(l);
    if (D.target >= 0) {
        float r = (135 + 2.7f * a.mark * a.intro) * 0.0174533f;
        float x = MID + 166 * cosf(r), y = MID + 166 * sinf(r);
        ui_circle(l, x, y, 13 * a.engage, 0xffffff, LV_OPA_COVER);
        ui_circle(l, x, y, 9 * a.engage, 0xff6b35, LV_OPA_COVER);
    }
    ui_circle(l, MID, MID, 60 + 38 * a.intro, 0xff6b35, 255 * a.engage);
    ui_circle(l, MID, MID, 60 + 34 * a.intro, INK, LV_OPA_COVER);
    if (D.wheel && a.intro > 0.9f) {
        uint32_t c = core_rgb(D.hue, D.sat);
        float t = D.hue * 0.0174533f, r = SAT_IN + (SAT_OUT - SAT_IN) * D.sat / 100;
        float x = MID + r * sinf(t), y = MID - r * cosf(t);
        ui_circle(l, x, y, D.coloring ? 15 : 12, INK, 150);
        ui_circle(l, x, y, D.coloring ? 14 : 11, 0xffffff, LV_OPA_COVER);
        ui_circle(l, x, y, D.coloring ? 10 : 8, c, LV_OPA_COVER);
        if (D.coloring) ui_circle(l, MID, 172, 28, c, LV_OPA_COVER);          /* Farbprobe statt der Zahl */
    }
}

/* ---------- Aufbau ---------- */

lv_obj_t *ui_plain(lv_obj_t *parent) {
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, SIZE, SIZE);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    return o;
}
lv_obj_t *ui_label(lv_obj_t *p, const lv_font_t *f, uint32_t c, int y) {
    lv_obj_t *o = lv_label_create(p);
    lv_obj_set_style_text_font(o, f, 0);
    lv_obj_set_style_text_color(o, lv_color_hex(c), 0);
    lv_obj_set_style_text_align(o, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(o, "");
    lv_obj_align(o, LV_ALIGN_CENTER, 0, y - MID);
    return o;
}
/* feste Breite, zu lange Texte enden mit Punkten */
void ui_one_line(lv_obj_t *o, int width, const lv_font_t *f) {
    lv_label_set_long_mode(o, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_size(o, width, lv_font_get_line_height(f));
}
/* Setzt nur geänderten Text. LVGL ersetzt das Ende gekürzter Texte durch Punkte, deshalb zählt eine eigene Prüfsumme. */
void ui_set_text(lv_obj_t *o, const char *t) {
    uint32_t h = 2166136261u;
    for (const char *p = t; *p; p++) h = (h ^ (uint8_t)*p) * 16777619u;
    if ((uint32_t)(uintptr_t)lv_obj_get_user_data(o) == h) return;
    lv_obj_set_user_data(o, (void *)(uintptr_t)h);
    /* Emojis kennt keine der Schriften, statt leerer Kästchen fallen sie weg */
    char b[200];
    if (strlen(t) < sizeof b) {
        char *w = b;
        for (const char *p = t; *p;) {
            if ((uint8_t)*p >= 0xf0) { for (p++; ((uint8_t)*p & 0xc0) == 0x80;) p++; if (*p == ' ' && w == b) p++; }
            else if (!strncmp(p, "\xef\xb8\x8f", 3) || ((uint8_t)*p == 0xe2 && (uint8_t)p[1] >= 0x98 && (uint8_t)p[1] <= 0x9e)) p += 3;
            else *w++ = *p++;
        }
        *w = 0;
        t = b;
    }
    lv_label_set_text(o, t);
}
void ui_show(lv_obj_t *o, bool on) {
    if (on == !lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return;
    if (on) lv_obj_remove_flag(o, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
}

/* ---------- Eingabe ---------- */

static bool gate(void) { bool awake = !hooks.activity || hooks.activity(); return awake && !msg_on; }
static void feedback(feedback_t f) { if (hooks.feedback && f != FB_NONE) hooks.feedback(f); }

void ui_turn(int steps) {
    if (!steps || !gate()) return;
    core_lock();
    feedback_t f = core_turn(steps, now());
    core_unlock();
    feedback(f);
}

static void on_touch(lv_event_t *e) {
    static lv_point_t start;
    static bool used, on_wheel, on_fx, pulling;
    lv_point_t p;
    lv_event_code_t code = lv_event_get_code(e);
    lv_indev_get_point(lv_indev_active(), &p);
    if (code == LV_EVENT_PRESSED) {
        int x = p.x - MID, y = p.y - MID, r = x * x + y * y;
        start = p;
        used = !gate();
        on_fx = LV_ABS(x) <= 38 && p.y >= FX_Y - 32;
        on_wheel = r > 97 * 97 && !on_fx;
        pulling = false;
        return;
    }
    if (code == LV_EVENT_LONG_PRESSED && msg_on && hooks.hold_message) { hooks.hold_message(); return; }
    if (used) return;
    feedback_t f = FB_NONE;
    int dx = p.x - start.x, dy = p.y - start.y;
    core_lock();
    if (code == LV_EVENT_RELEASED && !pulling && (LV_ABS(dx) > TAP_PX || LV_ABS(dy) > TAP_PX)) {
        /* Kurzer Wischer: zählt in seine Richtung, aber nie als Tippen */
        if (LV_ABS(dx) > LV_ABS(dy)) f = core_swipe(dx < 0 ? 1 : -1);
        else if (dy > 0) { core_open_menu(); f = FB_TICK; }
        core_unlock();
        feedback(f);
        return;
    }
    /* Antippen wählt eine Farbe. Danach lässt sie sich mit dem Finger ziehen, statt zu wischen. */
    if (on_wheel && core_has_wheel() && core_nav()->active) {
        bool moved = LV_ABS(dx) + LV_ABS(dy) > 10;
        if (code == LV_EVENT_PRESSING && core_nav()->coloring && moved) pulling = true;
        if (pulling ? code != LV_EVENT_LONG_PRESSED : code == LV_EVENT_RELEASED) {
            float h, s;
            polar(p.x - MID, p.y - MID, &h, &s);
            f = core_pick(h, s, now());
        }
        if (pulling || code == LV_EVENT_RELEASED) { core_unlock(); feedback(f); return; }
    }
    if (code == LV_EVENT_PRESSING) {
        if (LV_ABS(dx) >= SWIPE_PX && LV_ABS(dx) > LV_ABS(dy)) { f = core_swipe(dx < 0 ? 1 : -1); used = true; }
        else if (dy >= SWIPE_PX && dy > LV_ABS(dx)) { core_open_menu(); f = FB_TICK; used = true; }
        else if (dy <= -SWIPE_PX) used = true;
    } else if (code == LV_EVENT_LONG_PRESSED) {
        if (core_nav()->view == VIEW_DIAL) { core_open_list(); f = FB_OK; used = true; }
        else if (core_nav()->view == VIEW_NOW || core_nav()->view == VIEW_SPECTRUM) {
            core_open_queue(now());
            f = core_nav()->view == VIEW_QUEUE ? FB_OK : FB_LIMIT;
            used = true;
        }
    } else if (code == LV_EVENT_RELEASED) {
        if (on_fx && core_has_effects()) { core_open_effects(now()); f = FB_OK; }
        else if (core_nav()->view == VIEW_NOW || core_nav()->view == VIEW_SPECTRUM) f = core_music_tap(music_ui_part(p.x, p.y, core_nav()->view));
        else f = core_tap(now());
    }
    core_unlock();
    feedback(f);
}

/* ---------- Jeder Frame ---------- */

static lv_color_t warm_color(float frac) {
    static const uint32_t stop[] = {0x3f8fe0, 0x2fae9f, 0xf0b429, 0xff8a3d, 0xee4f35};
    float t = frac / 25;
    int i = t >= 4 ? 3 : (int)t;
    return lv_color_mix(lv_color_hex(stop[i + 1]), lv_color_hex(stop[i]), (t - i) * 255);
}

static const lv_image_dsc_t *const symbols[SYM_COUNT] = {
    &icon_covers, &icon_light, &icon_awning, &icon_climate, &icon_energy, &icon_power, &icon_play,
    &icon_lock, &icon_home, &icon_sofa, &icon_bed, &icon_leaf, &icon_car, &icon_music, &icon_gear};

static void frame_menu(const nav_t *n) {
    static uint32_t revision = UINT32_MAX;
    bool fresh = revision != n->revision;               /* auch wenn das Menü beim Wechsel nicht zu sehen war */
    revision = n->revision;
    int apps = core_app_count(), count = core_menu_count();     /* am Ende Musik und Einstellungen */
    bool loop = count >= 4;
    if (fresh) {
        a.menu = a.menu_to = n->app;
        for (int i = 0; i <= MAX_APPS + 1; i++) {
            if (i < count) lv_image_set_src(icons[i], symbols[i < apps ? core_app(i)->symbol : core_menu_music(i) ? SYM_MUSIC : SYM_GEAR]);
            else ui_show(icons[i], false);
        }
    }
    int d = (int)n->app - (((int)lroundf(a.menu_to) % count) + count) % count;
    if (loop && d > count / 2) d -= count;
    if (loop && d < -(count / 2)) d += count;
    a.menu_to += d;
    char hint[160] = "Tippen zum Öffnen";
    if (core_menu_music(n->app) && music_any(&music)) snprintf(hint, sizeof hint, "%s: %s", music.playing ? "Läuft" : "Pause", music.title);
    ui_set_text(menu_hint, hint);
    if (!ui_ease(&a.menu, a.menu_to, 0.22f) && !d && !fresh) return;
    for (int i = 0; i < count; i++) {
        float o = loop ? fmodf(i - a.menu, count) : i - a.menu;
        if (loop && o > count / 2.0f) o -= count;
        if (loop && o < -count / 2.0f) o += count;
        float m = fabsf(o), k = m > 1 ? 1 : m;
        lv_obj_set_pos(icons[i], lroundf(MID + o * 104) - 64, lroundf(148 + 12 * k) - 64);
        lv_image_set_scale(icons[i], 256 - lroundf(122 * k));
        ui_show(icons[i], m < 1.95f);
        lv_obj_set_style_image_opa(icons[i], m <= 1 ? 255 : LV_MAX(0, (int)(255 * (1.95f - m) / 0.95f)), 0);
        if (m < 0.5f) lv_obj_move_foreground(icons[i]);
    }
    ui_set_text(menu_name, n->app < apps ? core_app(n->app)->name : core_menu_music(n->app) ? "Musik" : "Einstellungen");
}

static void frame_list(const nav_t *n, bool fresh) {
    int count = core_list_count();
    bool media = n->view == VIEW_LIB || n->view == VIEW_QUEUE, loop = count >= 5 && !media;
    static int last_count;
    static uint32_t last_rev;
    fresh |= count != last_count || (media && last_rev != lib_revision());
    last_rev = lib_revision();
    last_count = count;
    bool head = media || n->view == VIEW_DASH || n->view == VIEW_FX;
    ui_set_text(list_head, core_list_head());
    if (n->view == VIEW_DASH) ui_set_text(rows[LIST_N / 2], core_list_name(n->sel));
    if (fresh) a.sel = a.sel_to = n->sel;
    int d = (int)n->sel - (((int)lroundf(a.sel_to) % count) + count) % count;
    if (loop && d > count / 2) d -= count;
    if (loop && d < -(count / 2)) d += count;
    a.sel_to += d;
    if (!ui_ease(&a.sel, a.sel_to, 0.25f) && !d && !fresh) return;
    int base = lroundf(a.sel);
    for (int k = 0; k < LIST_N; k++) {
        int j = base + k - LIST_N / 2;
        float o = j - a.sel, m = fabsf(o);
        bool on = m < 2.6f && (loop || (j >= 0 && j < count));
        if (head && o < -1.5f) on = false;      /* Platz für die Überschrift */
        ui_show(rows[k], on);
        if (!on) continue;
        const char *name = core_list_name(((j % count) + count) % count);
        ui_set_text(rows[k], name);
        const lv_font_t *f = m < 0.5f ? &font_34 : m < 1.5f ? &font_22 : &font_18;
        lv_point_t size;
        lv_text_get_size(&size, name, f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        if (size.x > 280 && f == &font_34) f = &font_22;
        lv_obj_set_style_text_font(rows[k], f, 0);
        lv_obj_set_size(rows[k], m < 1.5f ? 284 : 220, lv_font_get_line_height(f));
        lv_obj_set_style_text_color(rows[k], lv_color_hex(m < 0.5f ? 0xffffff : m < 1.5f ? 0xc3d0d8 : 0x8fa3af), 0);
        lv_obj_align(rows[k], LV_ALIGN_CENTER, 0, lroundf(o * (58 - 3 * m)));
    }
}

static void frame_dial(const nav_t *n, const dial_t *d, bool entered) {
    static int last_item;
    int item = core_app(n->app)->sel, count = core_app(n->app)->count, dir = item - last_item;
    bool other = entered || dir;
    if (dir > 1) dir = item == count - 1 ? -1 : 1;
    if (dir < -1) dir = item == 0 ? 1 : -1;
    last_item = item;
    bool redraw = memcmp(&D, d, sizeof D) != 0;
    if (entered || scene != d->kind) {
        a.intro = entered ? 0 : 1;
        a.cover = d->kind == E_COVER ? 100 : 0;
        a.glow = a.level = a.frac = a.mark = 0;
        redraw = true;
    }
    if (other) a.slide = entered ? 0 : dir * 40.0f;
    bool fresh_color = entered || scene != d->kind;
    D = *d;
    scene = d->kind;
    float frac = d->active || d->kind == E_CLIMATE ? d->frac : 0;
    redraw |= ui_ease(&a.intro, 1, 0.2f);
    redraw |= ui_ease(&a.engage, d->engaged, 0.3f);
    redraw |= ui_ease(&a.frac, frac, 0.25f);
    redraw |= ui_ease(&a.mark, d->target < 0 ? 0 : d->target, 0.35f);
    if (scene == E_COVER) redraw |= ui_ease(&a.cover, d->active ? 100 - d->frac : 100, 0.12f);
    else if (scene == E_AWNING) redraw |= ui_ease(&a.cover, d->active ? d->frac : 0, 0.12f);
    else if (scene == E_LIGHT || scene == E_SWITCH) redraw |= ui_ease(&a.glow, frac / 100, 0.2f);
    else if (scene != E_CLIMATE) redraw |= ui_ease(&a.level, frac, 0.12f);
    else {
        lv_color_t to = d->active ? warm_color(d->tone) : lv_color_hex(0x5b6c77);
        lv_color_t c = fresh_color ? to : lv_color_mix(to, a.warm, 60);
        if (lv_color_eq(c, a.warm)) c = to;
        redraw |= !lv_color_eq(c, a.warm);
        a.warm = c;
    }
    if (redraw) lv_obj_invalidate(dial);

    ui_set_text(d_title, d->title);
    ui_set_text(d_number, d->number);
    ui_set_text(d_status, d->status);
    ui_set_text(d_counter, d->counter);
    lv_obj_set_style_text_color(d_status, lv_color_hex(d->hot ? 0xffb08f : 0xb9c8d1), 0);
    if (ui_ease(&a.slide, 0, 0.25f) || a.intro < 1 || other) {
        int x = lroundf(a.slide);
        lv_opa_t op = LV_CLAMP(0, (int)(255 * (a.intro * 1.6f - 0.6f)) - LV_ABS(x) * 5, 255);
        lv_obj_t *all[] = {d_title, d_number, d_status, d_counter};
        for (int i = 0; i < 4; i++) {
            lv_obj_set_style_translate_x(all[i], x, 0);
            lv_obj_set_style_text_opa(all[i], op, 0);
        }
    }
}

static void frame(lv_timer_t *t) {
    (void)t;
    static dial_t d;
    core_lock();
    core_tick(now());
    nav_t n = *core_nav();
    if (n.view == VIEW_DIAL) core_dial(&d);
    if (pending_msg) {
        pending_msg = false;
        msg_on = pending_title[0] != 0;
        lv_label_set_text(m_title, pending_title);
        lv_label_set_text(m_text, pending_text);
    }
    bool lib_root = n.view == VIEW_LIB && lib_kind() == LIB_ROOT && !media_why(n.source);
    ui_show(msg, msg_on);
    ui_show(menu, !msg_on && n.view == VIEW_MENU);
    ui_show(list, !msg_on && (n.view == VIEW_LIST || n.view == VIEW_SETTINGS || n.view == VIEW_DASH || n.view == VIEW_FX || n.view == VIEW_QUEUE || lib_root));
    ui_show(dial, !msg_on && n.view == VIEW_DIAL);
    if (!msg_on) {
        /* Die Sperre bleibt bis zum Schluss: Eine neue Konfiguration tauscht alle Namen aus. */
        bool entered = first || n.view != shown_nav.view || n.revision != shown_nav.revision;
        bool in_music = n.view == VIEW_NOW || n.view == VIEW_SPECTRUM;
        if (in_music) music_ui_frame(n.view, n.source, entered && shown_nav.view != VIEW_NOW && shown_nav.view != VIEW_SPECTRUM, now());
        else music_ui_hide();
        static bool was_root;
        if (n.view == VIEW_LIB) music_ui_library(n.sel, n.source, entered);
        entered |= was_root != lib_root;
        was_root = lib_root;
        if (n.view == VIEW_MENU) frame_menu(&n);
        else if (n.view == VIEW_DIAL) frame_dial(&n, &d, entered);
        else if (!in_music && (n.view != VIEW_LIB || lib_root)) frame_list(&n, entered);
        shown_nav = n;
        first = false;
    } else music_ui_hide();
    core_unlock();
}

void ui_message(const char *title, const char *text) {
    core_lock();
    snprintf(pending_title, sizeof pending_title, "%s", title ? title : "");
    snprintf(pending_text, sizeof pending_text, "%s", text ? text : "");
    pending_msg = true;
    core_unlock();
}

void ui_init(const ui_hooks_t *h) {
    hooks = *h;
    make_wheel();
    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, lv_color_hex(INK), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_remove_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(scr, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_PRESS_LOCK);

    menu = ui_plain(scr);
    for (int i = 0; i <= MAX_APPS + 1; i++) {
        icons[i] = lv_image_create(menu);
        lv_image_set_src(icons[i], &icon_gear);
        lv_image_set_antialias(icons[i], true);
    }
    menu_name = ui_label(menu, &font_34, 0xffffff, 246);
    ui_one_line(menu_name, 270, &font_34);
    menu_hint = ui_label(menu, &font_18, 0xb9c8d1, 282);
    ui_one_line(menu_hint, 236, &font_18);

    list = ui_plain(scr);
    lv_obj_t *pill = lv_obj_create(list);
    lv_obj_remove_style_all(pill);
    lv_obj_remove_flag(pill, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(pill, 312, 60);
    lv_obj_center(pill);
    lv_obj_set_style_radius(pill, 30, 0);
    lv_obj_set_style_bg_color(pill, lv_color_hex(0x2c4454), 0);
    lv_obj_set_style_bg_opa(pill, LV_OPA_COVER, 0);
    for (int i = 0; i < LIST_N; i++) {
        rows[i] = ui_label(list, &font_22, 0xffffff, MID);
        ui_one_line(rows[i], 284, &font_22);
    }
    list_head = ui_label(list, &font_18, 0xffc94d, 62);

    dial = ui_plain(scr);
    lv_obj_add_event_cb(dial, dial_draw, LV_EVENT_DRAW_MAIN, NULL);
    d_title = ui_label(dial, &font_18, 0xffffff, 123);
    ui_one_line(d_title, 156, &font_18);
    d_number = ui_label(dial, &font_64, 0xffffff, 174);
    d_status = ui_label(dial, &font_16, 0xb9c8d1, 219);
    ui_one_line(d_status, 166, &font_16);
    d_counter = ui_label(dial, &font_16, 0x8fa3af, 245);

    music_ui_init(scr);

    msg = ui_plain(scr);
    m_title = ui_label(msg, &font_34, 0xffffff, 92);
    m_text = ui_label(msg, &font_18, 0xc3d0d8, 200);
    lv_obj_set_width(m_text, 280);

    static const lv_event_code_t ev[] = {LV_EVENT_PRESSED, LV_EVENT_PRESSING, LV_EVENT_RELEASED, LV_EVENT_LONG_PRESSED};
    for (unsigned i = 0; i < sizeof ev / sizeof *ev; i++) lv_obj_add_event_cb(scr, on_touch, ev[i], NULL);
    a.intro = 1;
    frame(NULL);        /* schon das erste Bild zeigt nur die aktive Ansicht */
    lv_timer_create(frame, FRAME_MS, NULL);
}
