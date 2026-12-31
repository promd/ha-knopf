/* Bedient die echte Oberfläche nach Skript (stdin) und speichert Bilder.
 * Befehle: turn N | tap | swipe l/r/d | hold | touch X Y | drag X Y X Y | wait MS | shot DATEI | online 0/1 | msg TITEL|TEXT | home */
#include "ui.h"
#include "ha_proto.h"
#include "media.h"
#include "music.h"
#include "lvgl.h"
#include "cJSON.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint16_t fb[360 * 360], buf[360 * 36];
static uint32_t ms;
static int px, py, pressed, frames;
void core_lock(void) {}
void core_unlock(void) {}
static uint32_t tick(void) { return ms; }
static void flush(lv_display_t *d, const lv_area_t *a, uint8_t *p) {
    int w = lv_area_get_width(a);
    for (int y = a->y1; y <= a->y2; y++) memcpy(&fb[y * 360 + a->x1], p + (y - a->y1) * w * 2, w * 2);
    if (lv_display_flush_is_last(d)) frames++;
    lv_display_flush_ready(d);
}
static void touch(lv_indev_t *i, lv_indev_data_t *d) {
    (void)i;
    d->point.x = px; d->point.y = py;
    d->state = pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}
static void report(int i, const char *state, float pos, float bright, float temp) {
    report_t r = REPORT_NONE;
    r.state = state; r.position = pos; r.brightness = bright; r.temp = temp;
    core_report(i, &r);
}
/* Kleines Haus: führt Befehle aus und meldet zurück */
static void house(void) {
    command_t c;
    while (core_next_command(&c, ms)) {
        entity_t *e = core_entity(c.index);
        printf("  -> %s.%s %s", c.domain, c.service, c.entity);
        if (c.key) printf(" %s=%g", c.key, c.value);
        if (c.effect[0]) printf(" effect=%s", c.effect);
        if (c.has_color) printf(" hs=%.0f/%.0f", c.hue, c.sat);
        printf("\n");
        if (e->kind == E_LIGHT || e->kind == E_SWITCH) report(c.index, e->on ? "on" : "off", NAN, e->on && e->dimmable ? e->value * 2.55f : NAN, NAN);
        if (c.effect[0]) { report_t r = REPORT_NONE; r.effect = c.effect; core_report(c.index, &r); }
        if (c.has_color) { report_t r = REPORT_NONE; r.hue = c.hue; r.sat = c.sat; core_report(c.index, &r); }
        if (e->kind == E_CLIMATE) report(c.index, e->on ? "auto" : "off", NAN, NAN, e->temp);
        if (e->kind == E_LOCK) report(c.index, !strcmp(c.service, "lock") ? "locked" : "unlocked", NAN, NAN, NAN);
    }
    static uint32_t last;
    if (ms - last < 60) return;
    last = ms;
    for (int i = 0; i < core_entity_count(); i++) {
        entity_t *e = core_entity(i);
        if (!e->has_goal) continue;
        float d = e->goal - e->value;
        if (fabsf(d) < 1) report(i, e->goal > 0 ? "open" : "closed", e->goal, NAN, NAN);
        else report(i, d > 0 ? "opening" : "closing", e->value + (d > 0 ? 1 : -1), NAN, NAN);
    }
}
static cJSON *read_json(const char *f) {
    static char b[1 << 20];
    FILE *i = fopen(f, "rb");
    if (!i) { fprintf(stderr, "%s fehlt\n", f); exit(1); }
    b[fread(b, 1, sizeof b - 1, i)] = 0;
    fclose(i);
    return cJSON_Parse(b);
}
static void load(const char *f) {
    cJSON *j = read_json(f);
    int n = core_load_dashboard(j);
    printf("%s: %d Geräte, %d Apps\n", f, n, core_app_count());
    cJSON_Delete(j);
    for (int i = 0; i < core_entity_count(); i++) {
        const entity_t *e = core_entity(i);
        report_t r = REPORT_NONE;
        r.state = "off";
        if (!strncmp(e->id, "cover", 5)) { bool o = strstr(e->id, "markise") || strstr(e->id, "schlafzimmer"); r.state = o ? "open" : "closed"; r.position = o ? 100 : 0; r.features = 15; r.device_class = strstr(e->id, "garage") ? "garage" : NULL; if (strstr(e->id, "garage")) r.features = 3; }
        else if (e->kind == E_CLIMATE) { r.state = strstr(e->id, "auto") ? "off" : "auto"; r.temp = 21; r.tmin = 5; r.tmax = 30; }
        else if (e->kind == E_LIGHT) { r.dimmable = 1; if (strstr(e->id, "wled")) { r.colored = 1; r.state = "on"; r.brightness = 220; r.hue = 210; r.sat = 80;
            static const char *some[] = {"Solid", "Blink", "Breathe", "Wipe", "Rainbow", "RSVD", "Fire 2012", "Colorwaves", "Pacifica", "Candle", "Aurora", "Meteor", "Twinklefox", "Sunrise", "Noise Pal", "Lake", "Plasma", "Ripple", "Fireworks 1D", "Dancing Shadows", "Washing Machine"};
            static const char *all[187]; static char gen[187][16];
            for (int k = 0; k < 187; k++) { snprintf(gen[k], 16, "Test %03d", k); all[k] = k < 21 ? some[k] : gen[k]; }
            r.effects = all; r.effect_count = 187; r.effect = "Solid"; } if (strstr(e->id, "kueche")) { r.state = "on"; r.brightness = 204; } }
        else if (e->kind == E_LOCK) r.state = "locked";
        else if (e->kind == E_SENSOR) { r.state = strstr(e->id, "solar") ? "2.0" : strstr(e->id, "leistung") ? "3420" : strstr(e->id, "wetter") ? "bewölkt" : "18.88"; r.unit = strstr(e->id, "leistung") ? "W" : strstr(e->id, "wetter") ? "" : "kWh"; r.friendly = "Sensor mit einem sehr langen Namen"; }
        core_report(i, &r);
    }
}
/* Statt aus dem Netz kommen Bilder aus sim/cover/N.rgb (360x360) oder als Farbverlauf */
static char covers[200];
static void art(void) {
    art_t a;
    if (!art_next(&a)) return;
    uint32_t h = 5381;
    for (char *c = a.url; *c; c++) h = h * 33 ^ (uint8_t)*c;
    char f[260];
    snprintf(f, sizeof f, "%s%u.rgb", covers, h % 5);
    FILE *i = covers[0] ? fopen(f, "rb") : NULL;
    static uint8_t in[360 * 360 * 3];
    if (i) { if (!fread(in, 1, sizeof in, i)) h = 0; fclose(i); }
    uint16_t *px = malloc(a.size * a.size * 2);
    for (int y = 0; y < a.size; y++) for (int x = 0; x < a.size; x++) {
        uint8_t *p = &in[(y * 360 / a.size * 360 + x * 360 / a.size) * 3];
        int r = i ? p[0] : (h & 255) * y / a.size, g = i ? p[1] : (h >> 8 & 255) * x / a.size, b = i ? p[2] : h >> 16 & 255;
        px[y * a.size + x] = __builtin_bswap16(r >> 3 << 11 | g >> 2 << 5 | b >> 3);
    }
    art_done(&a, px);
}
static void run(int t) { for (int i = 0; i < t; i += 8) { ms += 8; house(); art(); lv_timer_handler(); } }
static void shot(const char *f) {
    FILE *o = fopen(f, "wb");
    fprintf(o, "P6 360 360 255\n");
    for (int i = 0; i < 360 * 360; i++) {
        int x = i % 360 - 180, y = i / 360 - 180;
        uint16_t c = x * x + y * y < 180 * 180 ? __builtin_bswap16(fb[i]) : 0;
        fputc((c >> 11) * 255 / 31, o); fputc((c >> 5 & 63) * 255 / 63, o); fputc((c & 31) * 255 / 31, o);
    }
    fclose(o);
}
static void swipe(int dx, int dy) {
    px = py = 180; pressed = 1; run(40);
    for (int i = 0; i < 6; i++) { px += dx / 6; py += dy / 6; run(16); }
    pressed = 0; run(40);
}
int main(int argc, char **argv) {
    core_init();
    core_set_online(true);
    if (argc > 1) load(argv[1]); else core_choose_dashboard(NULL);
    lv_init();
    lv_tick_set_cb(tick);
    lv_display_t *d = lv_display_create(360, 360);
    lv_display_set_color_format(d, LV_COLOR_FORMAT_RGB565_SWAPPED);   /* wie auf dem Gerät */
    lv_display_set_buffers(d, buf, NULL, sizeof buf, LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(d, flush);
    lv_indev_t *in = lv_indev_create();
    lv_indev_set_type(in, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(in, touch);
    lv_indev_set_long_press_time(in, 500);
    ui_init(&(ui_hooks_t){.now = tick});
    run(100);
    static char l[1 << 16];
    while (fgets(l, sizeof l, stdin)) {
        l[strcspn(l, "\n")] = 0;
        if (!strncmp(l, "turn ", 5)) { int n = atoi(l + 5); for (int i = 0; i < abs(n); i++) { ui_turn(n > 0 ? 1 : -1); run(40); } }
        else if (!strcmp(l, "tap")) { px = py = 180; pressed = 1; run(60); pressed = 0; run(40); }
        else if (!strncmp(l, "touch ", 6)) { sscanf(l + 6, "%d %d", &px, &py); pressed = 1; run(60); pressed = 0; run(40); }
        else if (!strncmp(l, "drag ", 5)) { int x, y; sscanf(l + 5, "%d %d %d %d", &px, &py, &x, &y); pressed = 1; run(40); int sx = px, sy = py; for (int i = 1; i <= 12; i++) { px = sx + (x - sx) * i / 12; py = sy + (y - sy) * i / 12; run(16); } pressed = 0; run(40); }
        else if (!strncmp(l, "nudge ", 6)) { int dx = atoi(l + 6); px = py = 180; pressed = 1; run(40); px += dx; run(24); pressed = 0; run(40); }
        else if (!strcmp(l, "hold")) { px = py = 180; pressed = 1; run(700); pressed = 0; run(40); }
        else if (!strcmp(l, "swipe l")) swipe(-120, 0);
        else if (!strcmp(l, "swipe r")) swipe(120, 0);
        else if (!strcmp(l, "swipe d")) swipe(0, 120);
        else if (!strncmp(l, "wait ", 5)) run(atoi(l + 5));
        else if (!strncmp(l, "shot ", 5)) shot(l + 5);
        else if (!strncmp(l, "load ", 5)) load(l + 5);
        else if (!strcmp(l, "dashboards")) {
            dash_t t[] = {{"knopf-wohnen", "Knopf Wohnzimmer"}, {"knopf-schlafen", "Knopf Schlafzimmer"}, {"lovelace", "Übersicht"}};
            core_set_dashboards(t, 3);
        }
        else if (!strncmp(l, "music ", 6)) {      /* music TITEL|KUENSTLER|COVER.rgb: 360x360, je 3 Byte */
            static uint16_t px[COVER * COVER];
            char *t = strtok(l + 6, "|"), *by = strtok(NULL, "|"), *f = strtok(NULL, "|");
            music.linked = music.playing = music.can_play = music.can_skip = true;
            music.pos = 71000; music.len = 214000;
            core_copy(music.title, sizeof music.title, t); core_copy(music.artist, sizeof music.artist, by ? by : "");
            FILE *i = f ? fopen(f, "rb") : NULL;
            music.cover = i ? px : NULL;
            for (int k = 0; i && k < COVER * COVER; k++) { int r = fgetc(i), g = fgetc(i), b = fgetc(i); px[k] = __builtin_bswap16(r >> 3 << 11 | g >> 2 << 5 | b >> 3); }
            if (i) { fclose(i); music_colors(px, &music.light, &music.dark); }
            music.cover_rev++;
            run(100);
        }
        else if (!strcmp(l, "pause")) music.playing = false;
        else if (!strcmp(l, "nothing")) { music.title[0] = 0; music.cover = NULL; music.cover_rev++; music.playing = false; }
        else if (!strcmp(l, "bands")) for (int i = 0; i < BANDS; i++) music.band[i] = 255 * (0.15 + 0.8 * exp(-i / 7.0) + 0.35 * exp(-pow((i - 16) / 4.0, 2)) + 0.1 * sin(i * 1.9));
        else if (!strcmp(l, "cmd")) { int c = music_take(&music); printf("cmd %d vol %d\n", c, music.volume); }
        else if (!strncmp(l, "player ", 7)) { int on, db; if (sscanf(l + 7, "%d %d", &on, &db) == 2) core_set_player(on, db); run(100); }
        else if (!strncmp(l, "online ", 7)) core_set_online(atoi(l + 7));
        else if (!strncmp(l, "msg ", 4)) { char *t = strchr(l, '|'); if (t) *t++ = 0; for (char *q = t; q && *q; q++) if (*q == '~') *q = '\n'; ui_message(l[4] ? l + 4 : NULL, t); run(60); }
        else if (!strncmp(l, "covers ", 7)) core_copy(covers, sizeof covers, l + 7);
        else if (!strncmp(l, "ha ", 3)) { ha_handle(l + 3, strlen(l + 3), ms); run(40); }
        else if (!strcmp(l, "connect")) { ha_reset("t"); ha_use_dashboard("d", false); }
        else if (!strcmp(l, "next")) { char *m = ha_next_message(ms); printf("  => %s\n", m ? m : "nichts"); free(m); }
        else if (!strcmp(l, "frames")) { printf("frames %d\n", frames); frames = 0; }
    }
    return 0;
}
