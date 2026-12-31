#include "media.h"
#include "../components/board/rotate.h"
#include "music.h"
#include "ha_proto.h"
#include "cJSON.h"
#include "../components/net/settings.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int fails, checks;
#define OK(c) do { checks++; if (!(c)) { fails++; printf("FEHLER Zeile %d: %s\n", __LINE__, #c); } } while (0)
void core_lock(void) {}
void core_unlock(void) {}
static uint32_t T = 1000;
static dial_t d;
static const char *HOUSE =
    "{\"views\":[{\"title\":\"Rollos\",\"icon\":\"mdi:window-shutter\",\"sections\":[{\"type\":\"grid\",\"cards\":["
    "{\"type\":\"heading\",\"heading\":\"x\"},{\"type\":\"tile\",\"entity\":\"cover.a\",\"name\":\"Küche\"},"
    "{\"type\":\"tile\",\"entity\":\"cover.dach\"},{\"type\":\"tile\",\"entity\":\"script.sonne\",\"name\":\"Sonnenschutz\"}]}]},"
    "{\"title\":\"Leer\",\"cards\":[{\"type\":\"markdown\"},{\"entity\":\"weather.x\"},{\"entity\":\"light.__kaputt\"},{\"entity\":\"light.Gross\"},{\"entity\":\"light.a.b\"}]},"
    "{\"title\":\"Licht\",\"cards\":[{\"type\":\"vertical-stack\",\"cards\":[{\"type\":\"entities\",\"entities\":[\"light.l\",{\"entity\":\"switch.s\"},{\"type\":\"divider\"}]}]},"
    "{\"type\":\"conditional\",\"card\":{\"entity\":\"light.k\"}},{\"entity\":\"light.l\"}]},"
    "{\"title\":\"Markisen\",\"cards\":[{\"entity\":\"cover.markise\",\"name\":\"Links\"}]},"
    "{\"title\":\"Klima\",\"cards\":[{\"entity\":\"climate.h\",\"name\":\"Heizung\"}]},"
    "{\"title\":\"Hof\",\"cards\":[{\"entity\":\"switch.hof_garage_tor\"},{\"entity\":\"switch.pumpe\",\"name\":\"Pumpe!\"},{\"entity\":\"cover.g\"},{\"entity\":\"lock.t\"},"
    "{\"entity\":\"switch.licht\",\"tap_action\":{\"action\":\"toggle\",\"confirmation\":{\"text\":\"?\"}}}]},"
    "{\"cards\":[{\"entity\":\"sensor.a\"},{\"entity\":\"sensor.b\"},{\"entity\":\"sensor.w\"},{\"entity\":\"binary_sensor.f\"}]}]}";
static int load(const char *j) { cJSON *c = cJSON_Parse(j); int n = core_load_dashboard(c); cJSON_Delete(c); return n; }
static void rep(const char *id, const char *state, float pos, float br, float t) {
    report_t r = REPORT_NONE; r.state = state; r.position = pos; r.brightness = br; r.temp = t; core_report(core_find(id), &r);
}
static void feat(const char *id, int f, int dim, const char *dc, const char *unit) {
    report_t r = REPORT_NONE; r.features = f; r.dimmable = dim; r.device_class = dc; r.unit = unit; core_report(core_find(id), &r);
}
static entity_t *E(const char *id) { return core_entity(core_find(id)); }
static int drain(command_t *last) { command_t c; int n = 0; while (core_next_command(&c, T)) { *last = c; n++; } return n; }
static void go(const char *a, int item) {
    core_open_menu();
    for (int i = 0; core_nav()->app >= core_app_count() || strcmp(core_app(core_nav()->app)->name, a); i++) { if (i > 40) { printf("App %s fehlt\n", a); exit(1); } core_turn(1, T); }
    core_tap(T);
    while (core_app(core_nav()->app)->sel != item) core_swipe(1);
    if (!core_nav()->active) core_tap(T);
}
static void reset(void) {
    core_init(); core_set_online(true); load(HOUSE);
    feat("cover.a", 15, -1, NULL, NULL); feat("cover.dach", 7, -1, NULL, NULL); feat("cover.markise", 15, -1, NULL, NULL); feat("cover.g", 11, -1, "garage", NULL);
    feat("light.l", 32, 1, NULL, NULL); feat("light.k", 0, 0, NULL, NULL);
    rep("cover.a", "closed", 0, NAN, NAN); rep("cover.dach", "closed", 0, NAN, NAN); rep("cover.markise", "open", 100, NAN, NAN); rep("cover.g", "closed", NAN, NAN, NAN);
    const char *off[] = {"light.l", "light.k", "switch.s", "switch.hof_garage_tor", "switch.pumpe", "switch.licht", "script.sonne"};
    for (int i = 0; i < 7; i++) rep(off[i], "off", NAN, NAN, NAN);
    rep("climate.h", "auto", NAN, NAN, 21); rep("lock.t", "locked", NAN, NAN, NAN);
    T += 5000;
}
static void ev(const char *s) { ha_handle(s, strlen(s), T); }
static bool sends(const char *a, const char *b) { char *m = ha_next_message(T); bool ok = m && strstr(m, a) && strstr(m, b); if (!ok) printf("  erhalten: %s\n", m ? m : "nichts"); free(m); return ok; }
static bool silent(void) { char *m = ha_next_message(T); bool ok = !m; free(m); return ok; }

static char *send_next(void) { static char b[4000]; char *m = ha_next_message(T); snprintf(b, sizeof b, "%s", m ? m : ""); free(m); return b; }
static int id_of(const char *m) { const char *p = strstr(m, "\"id\":"); return p ? atoi(p + 5) : 0; }
static void evf(const char *f, int id) { static char b[60000]; snprintf(b, sizeof b, f, id); ev(b); }
static void media_tests(void) {
    core_init(); ha_reset("t"); ha_use_dashboard("d", false); strcpy(music_host, "knopf-ab12");
    music = (music_t){.volume = 30, .can_volume = true, .light = 1, .dark = 1};
    ev("{\"type\":\"auth_required\"}"); send_next(); ev("{\"type\":\"auth_ok\"}"); core_set_player(true, 0);
    char *m; int states = 0, info = 0;
    while (*(m = send_next())) {
        if (strstr(m, "lovelace/config")) evf("{\"id\":%d,\"type\":\"result\",\"success\":true,\"result\":{\"views\":[{\"title\":\"Klang\",\"cards\":[{\"entity\":\"media_player.bad\",\"name\":\"Bad\"},{\"entity\":\"media_player.knopf\"},{\"entity\":\"media_player.tv\"},{\"entity\":\"light.l\"}]},{\"title\":\"Nur Musik\",\"cards\":[\"media_player.bad\"]}]}}", id_of(m));
        if (strstr(m, "subscribe_entities")) states = id_of(m);
        if (strstr(m, "render_template")) info = id_of(m);
    }
    OK(states && info && core_app(1)->symbol == SYM_MUSIC && core_entity(0)->kind == E_MEDIA);
    evf("{\"id\":%d,\"type\":\"event\",\"event\":{\"a\":{\"media_player.bad\":{\"s\":\"playing\",\"a\":{\"supported_features\":21557,\"volume_level\":0.29,\"media_title\":\"Lied\",\"media_artist\":\"Wer\",\"media_duration\":200,\"media_position\":10,\"media_position_updated_at\":\"2026-12-31T12:00:00+00:00\",\"entity_picture\":\"/api/x?token=1\"}},"
        "\"media_player.knopf\":{\"s\":\"playing\",\"a\":{\"supported_features\":21557,\"volume_level\":0.5,\"media_title\":\"Fern\"}},\"media_player.tv\":{\"s\":\"off\",\"a\":{\"supported_features\":4}}}}}", states);
    core_open_menu(); while (core_nav()->app) core_swipe(-1); core_tap(T); core_dial(&d); OK(!strcmp(d.title, "Bad") && !strcmp(d.number, "29") && !strcmp(d.status, "Lied"));
    OK(core_turn(1, T) == FB_TICK && core_turn(-1, T) == FB_TICK); OK(core_tap(T) == FB_OK && core_nav()->view == VIEW_NOW && core_nav()->source == 0);
    int at; OK(core_music_pages(&at) == 1 && at == 0 && media_target(0) == NULL && media_why(0));
    evf("{\"id\":%d,\"type\":\"event\",\"event\":{\"result\":\"1798718460.5|media_player.bad,E1,Box|media_player.knopf,E1,ESP32-S3-Knob-Touch-LCD-1.8 knopf-ab12\"}}", info);
    OK(core_music_pages(&at) == 2 && !strcmp(media_target(0), "media_player.bad") && !strcmp(media_target(-1), "media_player.knopf") && !media_target(2) && !media_is_own(1));
    music.linked = true; OK(media_is_own(1) && media_music(1) == &music); music.linked = false; OK(media_music(1) != &music);
    core_tick(T); music_t *b = media_music(0); OK(b->playing && b->can_skip && abs((int)b->pos - 70500) < 50 && b->len == 200000);
    /* Lautstärke: eigene Eingabe hat Vorrang, 31 % kommt als 0.311 an */
    OK(core_turn(1, T) == FB_TICK && b->volume == 31); OK(sends("volume_set", "\"volume_level\":0.311")); core_tick(T);
    evf("{\"id\":%d,\"type\":\"event\",\"event\":{\"c\":{\"media_player.bad\":{\"+\":{\"a\":{\"volume_level\":0.3}}}}}}", states); OK(b->volume == 31);
    core_turn(1, T); OK(silent()); T += 300; OK(sends("volume_set", "0.331")); core_tick(T); for (int i = 0; i < 6; i++) core_tick(T += 1000); OK(b->volume == 30 && !b->volume_shown);
    OK(core_music_tap(0) == FB_OK && sends("media_pause", "media_player.bad")); OK(core_music_tap(1) == FB_OK && sends("media_next_track", "media_player.bad")); OK(silent());
    /* Radio ohne Künstler und Länge: Weggefallenes verschwindet */
    evf("{\"id\":%d,\"type\":\"event\",\"event\":{\"c\":{\"media_player.bad\":{\"+\":{\"a\":{\"media_title\":\"Funk\"}},\"-\":{\"a\":[\"media_artist\",\"media_duration\",\"entity_picture\"]}}}}}", states); OK(!strcmp(b->title, "Funk") && !b->artist[0] && !b->len);
    /* Warteschlange */
    core_open_queue(T); OK(core_nav()->view == VIEW_QUEUE && core_list_count() == 1 && !strcmp(core_list_name(0), "Lädt")); m = send_next(); OK(strstr(m, "get_queue") && strstr(m, "\"limit\":50") && strstr(m, "return_response"));
    evf("{\"id\":%d,\"type\":\"result\",\"success\":true,\"result\":{\"response\":{\"media_player.bad\":{\"current_index\":7,\"queue_items\":[{\"name\":\"alt\"}]}}}}", id_of(m)); m = send_next(); OK(strstr(m, "\"offset\":7"));
    evf("{\"id\":%d,\"type\":\"result\",\"success\":true,\"result\":{\"response\":{\"media_player.bad\":{\"current_index\":7,\"queue_items\":[{\"name\":\"x - Funk\",\"media_item\":{\"name\":\"Funk\"}},{\"name\":\"B\"},{\"name\":\"C\"}]}}}}", id_of(m));
    OK(core_list_count() == 3 && !strcmp(core_list_name(0), "Funk")); OK(core_turn(-1, T) == FB_LIMIT); core_turn(2, T); OK(core_tap(T) == FB_OK && core_nav()->view == VIEW_NOW); OK(sends("media_next_track", "bad") && sends("media_next_track", "bad") && silent());
    /* ältere Fassung ohne limit */
    core_open_queue(T); m = send_next(); evf("{\"id\":%d,\"type\":\"result\",\"success\":false,\"error\":{}}", id_of(m)); m = send_next(); OK(strstr(m, "get_queue") && !strstr(m, "limit"));
    evf("{\"id\":%d,\"type\":\"result\",\"success\":true,\"result\":{\"response\":{\"media_player.bad\":{\"current_index\":0,\"items\":2,\"current_item\":{\"name\":\"A\"},\"next_item\":{\"name\":\"B\"}}}}}", id_of(m)); OK(core_list_count() == 2); OK(core_swipe(-1) == FB_TICK && core_nav()->view == VIEW_NOW);
    /* Mediathek */
    OK(core_swipe(1) == FB_TICK && core_nav()->view == VIEW_LIB && core_list_count() == 4); core_turn(1, T); OK(core_tap(T) == FB_OK && lib_state() == LIB_LOADING && core_tap(T) == FB_LIMIT); m = send_next(); OK(strstr(m, "get_library") && strstr(m, "\"E1\"") && strstr(m, "\"album\""));
    static char big[60000]; int n = sprintf(big, "{\"id\":%d,\"type\":\"result\",\"success\":true,\"result\":{\"response\":{\"items\":[", id_of(m));
    for (int i = 0; i < 50; i++) n += sprintf(big + n, "%s{\"name\":\"Album %d\",\"uri\":\"library://album/%d\",\"media_type\":\"album\",\"image\":\"http://ma:8095/imageproxy/a%d?size=0\",\"artists\":[{\"name\":\"Band\"}]}", i ? "," : "", i, i, i);
    strcpy(big + n, "]}}}"); ev(big); OK(lib_count() == 50 && !strcmp(lib_item(3)->by, "Band") && silent());
    art_t a; core_tick(T); OK(art_next(&a) && a.slot == 0 && !strcmp(a.url, "http://ma:8095/imageproxy/a0?size=160&fmt=jpeg")); art_done(&a, malloc(8)); OK(lib_cover(0) && art_next(&a) && a.slot == 1); art_done(&a, NULL); OK(art_next(&a) && a.slot == 2); art_done(&a, malloc(8));
    OK(core_turn(-1, T) == FB_LIMIT); T += 500; core_turn(40, T); core_tick(T); OK(sends("get_library", "\"offset\":50")); for (int i = 0; i < 20 && art_next(&a); i++) art_done(&a, malloc(8)); OK(lib_cover(40) && lib_cover(43) && !art_next(&a));
    OK(core_tap(T) == FB_OK && core_nav()->view == VIEW_NOW); OK(sends("play_media", "library://album/40"));
    core_swipe(1); OK(lib_kind() == LIB_ROOT && core_swipe(1) == FB_LIMIT && core_swipe(-1) == FB_TICK); OK(core_swipe(-1) == FB_TICK && core_nav()->view == VIEW_DIAL);
    /* Cover des Players, Wechsel während des Ladens */
    core_tap(T); evf("{\"id\":%d,\"type\":\"event\",\"event\":{\"c\":{\"media_player.bad\":{\"+\":{\"a\":{\"entity_picture\":\"/api/1\"}}}}}}", states); OK(art_next(&a) && a.size == COVER && !strcmp(a.url, "/api/1"));
    art_t late = a; evf("{\"id\":%d,\"type\":\"event\",\"event\":{\"c\":{\"media_player.bad\":{\"+\":{\"a\":{\"entity_picture\":\"/api/2\"}}}}}}", states); art_done(&late, malloc(8)); OK(!b->cover && art_next(&a)); art_done(&a, calloc(COVER * COVER, 2)); OK(b->cover && !art_next(&a));
    /* Dashboard ohne den Player: zurück ins Menü; Verbindung weg: nichts nachholen */
    core_set_online(false); OK(core_turn(1, T) == FB_LIMIT && core_tap(T) == FB_LIMIT && silent()); core_set_online(true);
    load("{\"views\":[{\"title\":\"Klang\",\"cards\":[\"light.l\"]}]}"); OK(core_nav()->view == VIEW_MENU); art_done(&late, malloc(8));
    core_set_player(false, 0); music.linked = false; core_init();
}

static void rotate_tests(void) {
    enum { N = 360 };
    static uint16_t in[N * N], out[N * N], b[N * 36];
    for (int i = 0; i < N * N; i++) in[i] = i * 7 + i / N;
    for (int q = 0; q < 4; q++) {
        /* in Streifen wie auf dem Gerät, dazu ein kleines Stück außerhalb der Mitte */
        for (int part = 0; part < 11; part++) {
            int x1 = part < 10 ? 0 : 14, y1 = part < 10 ? part * 36 : 100, w = part < 10 ? N : 60, h = part < 10 ? 36 : 20, ax, ay, bx, by;
            static uint16_t px[N * 36];
            for (int y = 0; y < h; y++) memcpy(px + y * w, in + (y1 + y) * N + x1, w * 2);
            rotate_pixels(q, px, b, w, h);
            rotate_point(q, N, x1, y1, &ax, &ay); rotate_point(q, N, x1 + w - 1, y1 + h - 1, &bx, &by);
            int l = ax < bx ? ax : bx, t = ay < by ? ay : by, ow = abs(ax - bx) + 1, oh = abs(ay - by) + 1;
            for (int y = 0; y < oh; y++) memcpy(out + (t + y) * N + l, b + y * ow, ow * 2);
        }
        int bad = 0;
        for (int y = 0; y < N; y++) for (int x = 0; x < N; x++) {
            int ox, oy, rx, ry;
            rotate_point(q, N, x, y, &ox, &oy); rotate_point(4 - q, N, ox, oy, &rx, &ry);
            bad += out[oy * N + ox] != in[y * N + x] || rx != x || ry != y;
        }
        OK(!bad);
    }
    int x, y; rotate_point(1, N, 180, 0, &x, &y); OK(x == 359 && y == 180);      /* oben liegt nach 90 Grad rechts */
}

int main(void) {
    rotate_tests();
    command_t c;
    /* Dashboard übersetzen */
    reset();
    OK(core_app_count() == 6); OK(core_app(0)->count == 3 && core_app(0)->symbol == SYM_COVERS); OK(!strcmp(core_app(1)->name, "Licht") && core_app(1)->count == 3);
    OK(core_app(2)->symbol == SYM_AWNING && core_app(3)->symbol == SYM_CLIMATE); OK(!strcmp(core_app(5)->name, "Ansicht 7") && core_app(5)->symbol == SYM_ENERGY);
    OK(core_find("light.__kaputt") < 0 && core_find("light.Gross") < 0 && core_find("light.a.b") < 0 && core_find("weather.x") < 0);
    OK(load("{\"strategy\":{\"type\":\"x\"}}") == 0 && core_app_count() == 6); OK(load("[]") == 0 && load("{\"views\":[null,3,\"x\"]}") == 0);
    /* Verdichtete Fassung ergibt dasselbe */
    char *one = core_dump_dashboard(); core_init(); load(one); char *two = core_dump_dashboard(); OK(!strcmp(one, two)); OK(core_app_count() == 6); 
    reset(); go("Hof", 1); core_tap(T); OK(drain(&c) == 0); free(one); free(two);
    /* Sehr große Dashboards laufen nicht über */
    { char *big = malloc(400000), *p = big; p += sprintf(p, "{\"views\":[");
      for (int v = 0; v < 20; v++) { p += sprintf(p, "%s{\"title\":\"ÄÖÜäöüßÄÖÜäöüßÄÖÜäöüßÄÖÜäöüß%d\",\"cards\":[", v ? "," : "", v); for (int i = 0; i < 40; i++) p += sprintf(p, "%s{\"entity\":\"light.x%d_%d\",\"name\":\"ÄÖÜäöüßÄÖÜäöüßÄÖÜäöüßÄÖÜäöüßÄÖÜäöüß\"}", i ? "," : "", v, i); p += sprintf(p, "]}"); }
      strcpy(p, "]}"); OK(load(big) == MAX_ITEMS); OK(core_app_count() == 4); OK(strlen(core_app(0)->name) == 38); free(big); }
    /* Rollo: Drehen sendet nichts, erst Tippen */
    reset(); go("Rollos", 0); for (int i = 0; i < 6; i++) core_turn(1, T);
    core_dial(&d); OK(!strcmp(d.title, "Küche") && !strcmp(d.number, "30") && !strcmp(d.status, "Tippen zum Start")); OK(drain(&c) == 0);
    core_tap(T); OK(drain(&c) == 1 && !strcmp(c.service, "set_cover_position") && !strcmp(c.entity, "cover.a") && c.value == 30);
    core_dial(&d); OK(!strcmp(d.status, "Fährt hoch")); rep("cover.a", "opening", 5, NAN, NAN); T += 100;
    core_tap(T); OK(drain(&c) == 1 && !strcmp(c.service, "stop_cover"));
    /* Auswahl verfällt */
    reset(); go("Rollos", 0); core_turn(1, T); T += 16000; core_tick(T); OK(core_nav()->want < 0); core_tap(T); OK(drain(&c) == 0);
    /* Dachrollo ohne Stopp */
    go("Rollos", 1); core_turn(1, T); core_tap(T); OK(drain(&c) == 1); T += 50; OK(core_tap(T) == FB_ERROR); core_dial(&d); OK(!strcmp(d.status, "Kein Stopp möglich") && !strcmp(d.title, "dach"));
    /* Skript */
    go("Rollos", 2); core_tap(T); OK(drain(&c) == 1 && !strcmp(c.domain, "script") && !strcmp(c.service, "turn_on"));
    /* Markise: 100 = eingefahren */
    reset(); go("Markisen", 0); core_dial(&d); OK(!strcmp(d.number, "0") && !strcmp(d.status, "Eingefahren") && d.kind == E_AWNING);
    core_turn(1, T); core_turn(1, T); core_tap(T); OK(drain(&c) == 1 && c.value == 90); core_dial(&d); OK(!strcmp(d.status, "Fährt aus"));
    rep("cover.markise", "closing", 95, NAN, NAN); rep("cover.markise", "open", 90, NAN, NAN); core_dial(&d); OK(!strcmp(d.status, "Teils ausgefahren"));
    /* Licht: sofort, gedrosselt, letzter Wert gewinnt, Rückmeldung springt nicht */
    reset(); go("Licht", 0); core_turn(1, T); OK(drain(&c) == 1 && !strcmp(c.service, "turn_on") && c.value == 5);
    for (int i = 0; i < 9; i++) core_turn(1, T);
    OK(drain(&c) == 0); rep("light.l", "on", NAN, 13, NAN); core_dial(&d); OK(!strcmp(d.number, "50"));
    T += 300; OK(drain(&c) == 1 && c.value == 50); rep("light.l", "on", NAN, 128, NAN); T += 3000; core_tick(T); core_dial(&d); OK(!strcmp(d.number, "50"));
    core_tap(T); OK(drain(&c) == 1 && !strcmp(c.service, "turn_off"));
    rep("light.l", "off", NAN, NAN, NAN); T += 3000; core_tick(T); core_tap(T); OK(drain(&c) == 1 && !strcmp(c.service, "turn_on") && !c.key);
    go("Licht", 2); core_turn(1, T); OK(drain(&c) == 1 && !strcmp(c.entity, "light.k") && !c.key);          /* Licht ohne Dimmer */
    core_command_failed(core_find("light.k"), T); core_tick(T); OK(!E("light.k")->on);
    /* Erst antippen, dann bedienen */
    reset(); go("Licht", 0); core_open_menu(); core_tap(T); OK(core_nav()->view == VIEW_DIAL && !core_nav()->active); core_dial(&d); OK(!d.engaged && !strcmp(d.status, "Tippen zum Bedienen"));
    core_turn(1, T); OK(core_app(1)->sel == 1); core_turn(-1, T); core_swipe(1); core_swipe(-1); OK(core_app(1)->sel == 0 && drain(&c) == 0);
    core_tap(T); OK(core_nav()->active && drain(&c) == 0); core_dial(&d); OK(d.engaged && !strcmp(d.status, "Drehen zum Dimmen")); core_turn(1, T); OK(drain(&c) == 1 && core_app(1)->sel == 0);
    T += 7000; core_tick(T); OK(core_nav()->active); core_turn(1, T); OK(drain(&c) == 1); T += 7000; core_tick(T); OK(core_nav()->active); T += 1100; core_tick(T); OK(!core_nav()->active);     /* Pause zählt ab der letzten Bedienung */
    core_tap(T); core_swipe(1); OK(!core_nav()->active && core_app(1)->sel == 1); core_tap(T); core_tap(T); OK(drain(&c) == 1); rep("switch.s", "unavailable", NAN, NAN, NAN); rep("light.k", "unavailable", NAN, NAN, NAN);
    go("Klima", 0); OK(core_nav()->active && core_swipe(1) == FB_TICK && !core_nav()->active && core_swipe(1) == FB_LIMIT);      /* einziges Gerät der App */
    go("Rollos", 0); core_turn(4, T); T += 9000; core_tick(T); OK(core_nav()->active && core_nav()->want == 20); core_tap(T); OK(drain(&c) == 1); rep("cover.a", "opening", 5, NAN, NAN);
    T += 9000; core_tick(T); OK(!core_nav()->active); core_tap(T); OK(drain(&c) == 1 && !strcmp(c.service, "stop_cover"));       /* Anhalten braucht nur ein Tippen */
    go("Rollos", 2); core_turn(1, T); OK(!core_nav()->active && core_app(0)->sel == 0 && drain(&c) == 0);
    /* Farblicht: Rad nur bei Farbe, Tippen färbt, Ring dreht den Farbton, danach dimmt er wieder */
    reset(); go("Licht", 0); OK(!core_has_wheel() && core_pick(10, 10, T) == FB_NONE); core_dial(&d); OK(!d.wheel);
    { report_t r = REPORT_NONE; r.colored = 1; core_report(core_find("light.l"), &r); core_report(core_find("light.k"), &r); }
    OK(core_has_wheel()); core_pick(120, 80, T); OK(drain(&c) == 1 && !strcmp(c.service, "turn_on") && c.has_color && c.hue == 120 && c.sat == 80 && !c.key);
    core_dial(&d); OK(d.wheel && d.coloring && !d.number[0] && E("light.l")->on); core_turn(-13, T); OK(E("light.l")->hue == 350); core_turn(2, T); OK(E("light.l")->hue == 10);
    { report_t r = REPORT_NONE; r.state = "on"; r.brightness = 255; r.hue = 120; r.sat = 80; core_report(core_find("light.l"), &r); } OK(E("light.l")->hue == 10);  /* Echo springt nicht */
    OK(drain(&c) == 0); T += 300; OK(drain(&c) == 1 && c.hue == 10);
    { report_t r = REPORT_NONE; r.hue = 0; r.sat = 0; core_report(core_find("light.l"), &r); } T += 3000; core_tick(T); OK(E("light.l")->sat == 0 && E("light.l")->hue == 120);
    core_turn(1, T); OK(E("light.l")->sat == 100); T += 7000; core_tick(T); OK(drain(&c) == 1 && c.has_color); core_dial(&d); OK(!d.coloring); T += 300; core_turn(-1, T); OK(drain(&c) == 1 && !c.has_color && c.value == 95);
    core_pick(5, 5, T); core_tap(T); T += 300; OK(E("light.l")->on && !core_nav()->coloring && drain(&c) == 1); core_pick(9, 9, T); core_tap(T); core_tap(T); T += 300; OK(drain(&c) == 1 && !strcmp(c.service, "turn_off") && !c.has_color);
    core_pick(5, 5, T); core_swipe(1); OK(!core_nav()->coloring); core_set_online(false); OK(!core_has_wheel()); core_set_online(true); OK(drain(&c) == 0);
    OK(core_rgb(0, 100) == 0xff0000 && core_rgb(120, 100) == 0x00ff00 && core_rgb(240, 100) == 0x0000ff && core_rgb(360, 100) == 0xff0000 && core_rgb(77, 0) == 0xffffff);
    /* Effekte */
    reset(); go("Licht", 0); OK(!core_has_effects()); core_open_effects(T); OK(core_nav()->view == VIEW_DIAL);
    static const char *names[400]; static char many[400][16]; char rec[300];
    { const char *x[] = {"Solid", "Wipe", "RSVD", "-", "aurora", "Blink", "Ein viel zu langer Effektname, der nicht mehr in den Speicher passt"}; report_t r = REPORT_NONE; r.state = "on"; r.brightness = 255; r.effect = "Solid"; r.effects = x; r.effect_count = 7; core_report(core_find("light.l"), &r); }
    OK(core_has_effects()); core_dial(&d); OK(d.effects && !d.effect_on && !d.wheel); core_open_effects(T);
    OK(core_nav()->view == VIEW_FX && core_list_count() == 4 && !strcmp(core_list_name(0), "Kein Effekt") && !strcmp(core_list_name(1), "aurora") && !strcmp(core_list_name(3), "Wipe"));
    core_turn(1, T); core_tick(T + 300); OK(drain(&c) == 0); T += 700; core_tick(T); OK(drain(&c) == 1 && !strcmp(c.effect, "aurora") && !c.key && !c.has_color);     /* erst nach kurzer Pause */
    OK(core_swipe(1) == FB_LIMIT && core_nav()->view == VIEW_FX); core_swipe(-1); T += 300; OK(core_nav()->view == VIEW_DIAL && drain(&c) == 1 && !strcmp(c.effect, "Solid"));
    core_open_effects(T); core_turn(2, T); core_tap(T); T += 300; OK(core_nav()->view == VIEW_DIAL && drain(&c) == 1 && !strcmp(c.effect, "Blink")); core_dial(&d); OK(d.effect_on);
    OK(core_take_action(rec, 64) == ACT_SAVE_RECENT); core_get_recent(rec, sizeof rec); OK(!strcmp(rec, "Blink"));
    T += 5000; core_tick(T); core_open_effects(T); core_tap(T); OK(drain(&c) == 0 || !strcmp(c.effect, "Solid"));
    core_set_recent("Wipe\nGibtsNicht\naurora"); rep("light.l", "on", NAN, 255, NAN); core_open_effects(T); OK(core_list_count() == 6 && !strcmp(core_list_name(1), "Wipe") && !strcmp(core_list_name(2), "aurora"));
    /* war aus: Verwerfen stellt den alten Effekt her und schaltet wieder aus */
    core_open_menu(); drain(&c); T += 5000; core_tick(T); { report_t r = REPORT_NONE; r.state = "on"; r.effect = "Blink"; core_report(core_find("light.l"), &r); r.state = "off"; r.effect = ""; core_report(core_find("light.l"), &r); }
    go("Licht", 0); core_open_effects(T); OK(!strcmp(core_list_name(core_nav()->sel), "Blink")); core_turn(1, T); T += 700; core_tick(T); OK(drain(&c) == 1 && !strcmp(c.effect, "Wipe")); T += 300;
    core_open_menu(); OK(drain(&c) == 1 && !strcmp(c.effect, "Blink")); T += 300; OK(drain(&c) == 1 && !strcmp(c.service, "turn_off") && !c.effect[0]); OK(!E("light.l")->on);
    /* Neue Konfiguration, Ausfall und Trennung schließen die Liste; sehr viele Namen laufen nicht über */
    for (int i = 0; i < 400; i++) { sprintf(many[i], "Effekt %d", i); names[i] = many[i]; }
    { report_t r = REPORT_NONE; r.effects = names; r.effect_count = 400; core_report(core_find("light.l"), &r); }
    go("Licht", 0); core_open_effects(T); OK(core_list_count() == 1 + 256); for (int i = 0; i < 40; i++) { T += 40; core_turn(1, T); } OK(core_nav()->sel > 100); core_turn(-1000, T); OK(core_nav()->sel < 257 && core_list_name(core_nav()->sel)[0]);
    rep("light.l", "unavailable", NAN, NAN, NAN); core_tick(T); OK(core_nav()->view == VIEW_DIAL); rep("light.l", "on", NAN, 9, NAN); core_open_effects(T); load(HOUSE); OK(core_nav()->view == VIEW_DIAL);
    rep("light.l", "on", NAN, 9, NAN); core_open_effects(T); OK(core_nav()->view == VIEW_FX); core_set_online(false); OK(core_nav()->view == VIEW_DIAL); core_set_recent("");
    /* Heizung: Temperatur erst nach dem Drehen, Ausschalten nur mit Rückfrage */
    reset(); go("Klima", 0); core_turn(1, T); core_turn(1, T); OK(drain(&c) == 0); T += 800; OK(drain(&c) == 1 && c.value == 22 && !c.integer);
    core_tap(T); OK(drain(&c) == 0); core_dial(&d); OK(!strcmp(d.status, "Nochmal tippen")); T += 5000; core_tick(T); core_tap(T); OK(drain(&c) == 0); core_tap(T); OK(drain(&c) == 1 && !strcmp(c.service, "turn_off"));
    /* Tore, Schlösser und Karten mit Rückfrage */
    for (int i = 0; i < 5; i++) {
        if (i == 2) continue;
        reset(); go("Hof", i); core_turn(1, T); OK(!core_nav()->active && core_app(core_nav()->app)->sel == (i + 1) % 5 && drain(&c) == 0); go("Hof", i); core_tap(T); OK(drain(&c) == 0); T += 500; core_tap(T); OK(drain(&c) == 1);
        OK(!strcmp(c.service, i == 3 ? "unlock" : "turn_on"));
    }
    reset(); go("Hof", 0); core_tap(T); core_swipe(1); core_swipe(-1); core_tap(T); OK(drain(&c) == 0);       /* Rückfrage gilt nur für dieses Gerät */
    reset(); go("Hof", 2); core_turn(3, T); core_tap(T); OK(drain(&c) == 0); core_tap(T); OK(drain(&c) == 1 && !strcmp(c.service, "open_cover") && !c.key);
    rep("cover.g", "opening", NAN, NAN, NAN); T += 500; core_tap(T); OK(drain(&c) == 1 && !strcmp(c.service, "stop_cover"));  /* Stopp sofort */
    /* Sensoren */
    reset(); feat("sensor.a", -1, -1, NULL, "kWh"); feat("sensor.b", -1, -1, NULL, "kWh"); feat("sensor.w", -1, -1, NULL, "W");
    rep("sensor.a", "20.0", NAN, NAN, NAN); rep("sensor.b", "5.5", NAN, NAN, NAN); rep("sensor.w", "-3420", NAN, NAN, NAN); rep("binary_sensor.f", "on", NAN, NAN, NAN);
    go("Ansicht 7", 0); core_dial(&d); OK(!strcmp(d.number, "20,0") && d.frac == 100); core_turn(1, T); core_dial(&d); OK(!strcmp(d.number, "5,5") && fabsf(d.frac - 27.5f) < 0.1f && !strcmp(d.status, "kWh"));
    core_turn(1, T); core_dial(&d); OK(!strcmp(d.number, "-3,4") && !strcmp(d.status, "kW")); core_turn(1, T); core_dial(&d); OK(!strcmp(d.number, "An"));
    /* Offline: nichts wird nachgeholt */
    reset(); go("Rollos", 0); core_turn(1, T); core_tap(T); core_set_online(false); core_set_online(true); OK(drain(&c) == 0);
    core_set_online(false); core_dial(&d); OK(!strcmp(d.status, "Keine Verbindung")); OK(core_turn(1, T) == FB_TICK && core_tap(T) == FB_ERROR && !core_nav()->active);
    /* Neue Konfiguration: Ort und Zustand bleiben, laufende Auswahl nicht */
    reset(); rep("light.l", "on", NAN, 255, NAN); go("Licht", 0); load("{\"views\":[{\"title\":\"Neu\",\"cards\":[\"cover.a\"]},{\"title\":\"Licht\",\"cards\":[\"switch.s\",\"light.l\"]}]}");
    core_dial(&d); OK(core_nav()->view == VIEW_DIAL && !strcmp(d.title, "l") && !strcmp(d.number, "100"));
    load("{\"views\":[{\"title\":\"Neu\",\"cards\":[\"cover.a\"]}]}"); OK(core_nav()->view == VIEW_MENU && core_nav()->app == 0);
    /* Musik: eigener Menüpunkt vor den Einstellungen, nur mit Player */
    reset(); int apps = core_app_count(); OK(core_menu_count() == apps + 1); core_swipe(-1); OK(core_nav()->app == apps); core_tap(T); OK(core_nav()->view == VIEW_SETTINGS);
    core_set_player(true, 0); OK(core_menu_count() == apps + 2 && core_nav()->app == apps + 1 && core_nav()->view == VIEW_SETTINGS);
    { char p[64]; while (strcmp(core_list_name(core_nav()->sel), "Anzeige: 0°")) core_turn(1, T); OK(core_tap(T) == FB_OK && core_rotation() == 1 && core_take_action(p, 64) == ACT_ROTATE && !strcmp(core_list_name(core_nav()->sel), "Anzeige: 90°") && core_nav()->view == VIEW_SETTINGS);
      core_tap(T); OK(core_rotation() == 2 && !strcmp(core_list_name(core_nav()->sel), "Anzeige: 180°")); core_tap(T); core_tap(T); OK(core_rotation() == 0); core_take_action(p, 64); }
    core_open_menu();
    core_swipe(-1); OK(core_menu_music(core_nav()->app)); core_tap(T); OK(core_nav()->view == VIEW_NOW && core_in_music());
    OK(core_swipe(-1) == FB_LIMIT && core_swipe(1) == FB_TICK && core_nav()->view == VIEW_SPECTRUM && core_swipe(1) == FB_TICK && core_nav()->view == VIEW_LIB && core_swipe(1) == FB_LIMIT && core_tap(T) == FB_ERROR && core_swipe(-1) == FB_TICK);
    OK(core_tap(T) == FB_LIMIT && music_take(&music) == MC_NONE);
    music.volume = 30; core_turn(3, T); OK(music.volume == 36 && music.volume_shown && music_take(&music) == MC_VOLUME && music_take(&music) == MC_NONE);
    core_turn(99, T); OK(music.volume == 100 && core_turn(1, T) == FB_LIMIT); core_turn(-99, T); OK(music.volume == 0); core_tick(T + 1600); OK(!music.volume_shown); music_take(&music);
    music.linked = music.can_play = music.playing = true; strcpy(music.title, "x"); OK(core_tap(T) == FB_OK && music_take(&music) == MC_PAUSE); music.playing = false; core_tap(T); OK(music_take(&music) == MC_PLAY);
    OK(core_music_tap(1) == FB_LIMIT); music.can_skip = true; OK(core_music_tap(1) == FB_OK && music_take(&music) == MC_NEXT && core_music_tap(-1) == FB_OK && music_take(&music) == MC_PREVIOUS);
    load("{\"views\":[{\"title\":\"Neu\",\"cards\":[\"cover.a\"]}]}"); OK(core_nav()->view == VIEW_SPECTRUM && core_menu_music(core_nav()->app)); core_set_online(false); OK(core_turn(1, T) == FB_TICK); core_set_online(true);
    core_set_player(false, 0); OK(core_nav()->view == VIEW_MENU && core_nav()->app == 1); core_set_player(false, 0);
    core_init(); core_choose_dashboard(NULL); core_open_menu(); OK(core_nav()->view == VIEW_DASH); core_set_player(true, 0); core_open_menu(); OK(core_nav()->view == VIEW_MENU && core_menu_count() == 2); core_tick(T); core_tap(T); core_open_menu(); core_swipe(-1); core_tap(T); OK(core_nav()->view == VIEW_NOW); core_set_player(false, 0); core_init();
    {
        static uint16_t px[COVER * COVER]; uint32_t hi, lo; music_colors(px, &hi, &lo); OK(hi != 0 && lo != 0);
        uint16_t l[BANDS] = {0}; music_bands(l, BANDS); OK(!music.band[0]); for (int i = 0; i < BANDS; i++) l[i] = 65535; for (int i = 0; i < 60; i++) music_bands(l, BANDS); OK(music.band[BANDS - 1] > 240 && music.band[0] > 80);
    }
    media_tests();
    /* Protokoll: erster Start ohne Dashboard */
    core_init(); ha_reset("abc"); ha_use_dashboard("", false); OK(silent()); ev("{\"type\":\"auth_required\"}"); OK(sends("\"auth\"", "\"abc\"")); OK(silent());
    char path[64]; ev("{\"type\":\"auth_ok\"}"); OK(core_nav()->view == VIEW_DASH); OK(core_take_action(path, 64) == ACT_LIST_DASHBOARDS); ha_list_dashboards();
    OK(sends("lovelace_updated", "\"id\":1,")); OK(sends("lovelace/dashboards/list", "\"id\":2"));
    ev("{\"id\":2,\"type\":\"result\",\"success\":true,\"result\":[{\"url_path\":\"nur-admin\",\"title\":\"A\",\"require_admin\":true},{\"url_path\":\"mein-knopf\",\"title\":\"Knopf\",\"require_admin\":false}]}");
    OK(core_list_count() == 2 && !strcmp(core_list_name(0), "Knopf") && !strcmp(core_list_name(1), "Übersicht"));
    core_tap(T); OK(core_take_action(path, 64) == ACT_USE_DASHBOARD && !strcmp(path, "mein-knopf")); ha_use_dashboard(path, true); OK(sends("lovelace/config", "\"url_path\":\"mein-knopf\""));
    ev("{\"id\":3,\"type\":\"result\",\"success\":true,\"result\":{\"views\":[]}}"); OK(core_nav()->view == VIEW_DASH && !strcmp(core_nav()->hint, "Keine passenden Karten") && core_take_action(path, 64) == ACT_LIST_DASHBOARDS);
    ha_use_dashboard("mein-knopf", true); OK(sends("lovelace/config", "\"id\":4"));
    char *full = malloc(8000); sprintf(full, "{\"id\":4,\"type\":\"result\",\"success\":true,\"result\":%s}", HOUSE); OK(ha_handle(full, strlen(full), T) == HA_CONFIG); free(full);
    OK(core_nav()->view == VIEW_MENU); OK(sends("subscribe_entities", "cover.markise"));
    ev("{\"id\":5,\"type\":\"event\",\"event\":{\"a\":{\"cover.a\":{\"s\":\"open\",\"a\":{\"current_position\":40,\"supported_features\":15,\"friendly_name\":\"Küche\"}}}}}"); OK(E("cover.a")->value == 40);
    ev("{\"id\":5,\"type\":\"event\",\"event\":{\"c\":{\"cover.a\":{\"+\":{\"a\":{\"current_position\":70}}}}}}"); OK(E("cover.a")->value == 70);
    ev("{\"id\":5,\"type\":\"event\",\"event\":{\"r\":[\"cover.a\"]}}"); OK(!E("cover.a")->avail);
    /* Änderung am Dashboard; Störung lässt alles stehen */
    ev("{\"id\":1,\"type\":\"event\",\"event\":{\"event_type\":\"lovelace_updated\",\"data\":{\"url_path\":\"anderes\"}}}"); OK(sends("render_template", "music_assistant") && silent());
    ev("{\"id\":1,\"type\":\"event\",\"event\":{\"event_type\":\"lovelace_updated\",\"data\":{\"url_path\":\"mein-knopf\"}}}"); OK(sends("lovelace/config", "\"id\":7"));
    ev("{\"id\":7,\"type\":\"result\",\"success\":false,\"error\":{\"code\":\"config_not_found\"}}"); OK(core_app_count() == 6 && core_nav()->view == VIEW_MENU);
    OK(ha_handle("kaputt", 6, T) == HA_NOTHING);
    /* Einrichtung */
    char b[200], small[4];
    OK(settings_ws_url("http://192.168.1.10:8123/", b, sizeof b) && !strcmp(b, "ws://192.168.1.10:8123/api/websocket"));
    OK(settings_ws_url("homeassistant.local", b, sizeof b) && !strcmp(b, "ws://homeassistant.local:8123/api/websocket"));
    OK(settings_ws_url("https://ha.example.org/lovelace/0", b, sizeof b) && !strcmp(b, "wss://ha.example.org/api/websocket"));
    OK(!settings_ws_url("", b, sizeof b) && !settings_ws_url("ftp://x", b, sizeof b) && !settings_ws_url("http://a b", b, sizeof b));
    OK(form_field("xpass=1&pass=a%26b+c%C3%BC&url=", "pass", b, sizeof b) && !strcmp(b, "a&b cü"));
    OK(form_field("pass=x&url=", "url", b, sizeof b) && !b[0]);
    OK(!form_field("a=1", "b", b, sizeof b) && !form_field("a=12345", "a", small, sizeof small) && !form_field("a=%0", "a", b, sizeof b) && !form_field("a=%00", "a", b, sizeof b));
    html_escape("<a \"b\">", b, sizeof b); OK(!strcmp(b, "&#60;a &#34;b&#34;&#62;"));
    printf("%d Prüfungen, %d Fehler\n", checks, fails);
    return fails != 0;
}
