#include "media.h"
#include "cJSON.h"
#include "model.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const cJSON *get(const cJSON *o, const char *k) { return cJSON_GetObjectItemCaseSensitive(o, k); }
static const char *str(const cJSON *o, const char *k) { const cJSON *v = get(o, k); return cJSON_IsString(v) ? v->valuestring : NULL; }

/* ---------- Player ---------- */

#define HOLD_MS 2500
static media_t *media;
static int medias;
static lib_kind_t kind = LIB_ROOT;
static struct { lib_item_t *item; int n; bool more; lib_state_t state; } lib;
static bool want_page;
static void mark(void);
static double server_offset;        /* Zeit des Servers minus eigene, in Sekunden */
static bool offset_known;
static uint32_t art_gen;

int media_index(const char *id) {
    if (!media) media = calloc(MAX_MEDIA, sizeof *media);
    if (!media) return -1;
    for (int i = 0; i < medias; i++) if (!strcmp(media[i].id, id)) return i;
    int i = medias;
    if (i < MAX_MEDIA) medias++;
    else {          /* Platz eines Players nehmen, den das Dashboard nicht mehr kennt */
        for (i = 0; i < MAX_MEDIA && core_find(media[i].id) >= 0; i++) ;
        if (i == MAX_MEDIA) return -1;
        free((void *)media[i].m.cover);
    }
    media[i] = (media_t){.m = {.light = 0xffffff, .dark = 0x4fd1b5}};
    core_copy(media[i].id, sizeof media[i].id, id);
    mark();
    return i;
}
media_t *media_at(int i) { return i >= 0 && i < medias ? &media[i] : NULL; }

/* "2026-12-31T12:00:00.123456+00:00" in Sekunden seit 1970 */
static double iso_time(const char *t) {
    int y, mo, d, h, mi, oh = 0, om = 0;
    float s;
    if (sscanf(t, "%d-%d-%dT%d:%d:%f", &y, &mo, &d, &h, &mi, &s) != 6) return 0;
    const char *z = strpbrk(t + 11, "+-");
    if (z) sscanf(z + 1, "%d:%d", &oh, &om);
    if (z && *z == '-') { oh = -oh; om = -om; }
    y -= mo <= 2;
    int era = y / 400, yoe = y - era * 400, doy = (153 * (mo + (mo > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    long days = era * 146097L + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
    return days * 86400.0 + (h - oh) * 3600 + (mi - om) * 60 + (double)s;
}
static const char *const seen[] = {"media_title", "media_artist", "media_duration", "media_position", "entity_picture", "entity_picture_local"};
void media_removed(int i, const char *a) {
    media_t *x = media_at(i);
    if (!x) return;
    if (!strcmp(a, seen[0])) x->title[0] = x->m.title[0] = 0;
    else if (!strcmp(a, seen[1])) x->m.artist[0] = 0;
    else if (!strcmp(a, seen[2])) x->m.len = 0;
    else if (!strcmp(a, seen[3])) x->pos = 0;
    else if (!strcmp(a, seen[4]) || !strcmp(a, seen[5])) x->art[0] = 0;
}
void media_report(int i, const cJSON *a, const char *state) {
    media_t *x = media_at(i);
    if (!x) return;
    music_t *m = &x->m;
    const cJSON *v;
    const char *t;
    if (state) {
        m->linked = strcmp(state, "unavailable") && strcmp(state, "unknown");
        m->playing = !strcmp(state, "playing") || !strcmp(state, "buffering");
        if (!strcmp(state, "off") || !strcmp(state, "idle") || !strcmp(state, "standby")) m->playing = false;
    }
    if (cJSON_IsNumber(v = get(a, "supported_features"))) {
        int f = v->valueint;
        m->can_volume = f & 4;
        m->can_skip = f & 32;
        m->can_play = f & 16384;
    }
    if (cJSON_IsNumber(v = get(a, "volume_level"))) {
        uint8_t level = lroundf((float)fmin(fmax(v->valuedouble, 0), 1) * 100);
        x->rx_volume = level;
        if (!x->holding) m->volume = level;
    }
    if ((v = get(a, "media_title"))) core_copy(x->title, sizeof x->title, cJSON_IsString(v) ? v->valuestring : "");
    if ((v = get(a, "media_artist"))) core_copy(m->artist, sizeof m->artist, cJSON_IsString(v) ? v->valuestring : "");
    if ((v = get(a, "media_duration"))) m->len = cJSON_IsNumber(v) && v->valuedouble > 0 ? (uint32_t)(fmin(v->valuedouble, 4e6) * 1000) : 0;
    if (cJSON_IsNumber(v = get(a, "media_position"))) x->pos = v->valuedouble;
    if ((t = str(a, "media_position_updated_at"))) x->pos_at = iso_time(t);
    /* Bilder von außerhalb gibt es auch über Home Assistant selbst, das erspart dem Knopf fremde Server */
    if ((t = str(a, "entity_picture_local")) || (t = str(a, "entity_picture"))) {
        if (strlen(t) < sizeof x->art) strcpy(x->art, t);
        else x->art[0] = 0;
    }
    /* Ein Fernseher zum Beispiel nennt oft keinen Titel */
    core_copy(m->title, sizeof m->title, x->title[0] ? x->title : m->playing ? "Wiedergabe" : "");
}
void media_tick(uint32_t now) {
    for (int i = 0; i < medias; i++) {
        media_t *x = &media[i];
        music_t *m = &x->m;
        if (m->want_volume || m->volume_shown) { x->holding = true; x->hold_ms = now; }
        else if (x->holding && now - x->hold_ms > HOLD_MS) { x->holding = false; m->volume = x->rx_volume; }
        double p = x->pos + (m->playing && x->pos_at && offset_known ? fmax(0, server_offset + now / 1000.0 - x->pos_at) : 0);
        m->pos = p > 0 ? (uint32_t)(fmin(p, 4e6) * 1000) : 0;
        if (m->len && m->pos > m->len) m->pos = m->len;
        if (m->volume_shown && now - m->volume_ms > VOLUME_MS) m->volume_shown = false;
    }
    if (music.volume_shown && now - music.volume_ms > VOLUME_MS) music.volume_shown = false;
}
void media_offline(void) {
    for (int i = 0; i < medias; i++) {
        music_t *m = &media[i].m;
        m->linked = m->playing = m->want_volume = false;
        m->want = MC_NONE;
        m->skip = 0;
    }
    offset_known = false;
}

/* ---------- Music Assistant in Home Assistant finden ---------- */

/* Eine Vorlage, die Home Assistant auswertet und danach jede Minute auffrischt:
 * Uhrzeit|Entität,Eintrag,Modell|Entität,Eintrag,Modell ... */
const char *const mass_template =
    "{{ utcnow().timestamp() }}{% for e in integration_entities('music_assistant') if e.startswith('media_player.') %}"
    "|{{ e }},{{ config_entry_id(e) }},{{ device_attr(e, 'model') }}{% endfor %}";
static char entry[64], own[96];
static char *info;
static bool busy;

static void mark(void) {
    char *b = info ? strdup(info) : NULL, *save, exact[96] = "", similar[96] = "";
    int others = 0;
    entry[0] = own[0] = 0;
    for (int i = 0; i < medias; i++) media[i].mass = media[i].own = false;
    if (!b) return;
    char *w = strtok_r(b, "|", &save);
    while (w && (w = strtok_r(NULL, "|", &save))) {
        char *e = strchr(w, ','), *model = e ? strchr(e + 1, ',') : NULL;
        if (!model) continue;
        *e++ = 0;
        *model++ = 0;
        if (strlen(w) >= sizeof own) continue;
        if (!entry[0]) core_copy(entry, sizeof entry, e);
        for (int i = 0; i < medias; i++) if (!strcmp(media[i].id, w)) media[i].mass = true;
        if (!strstr(model, "Knob-Touch-LCD")) continue;
        /* Das Modell enthält den Gerätenamen. Ohne ihn zählt es, wenn es nur einen Knopf gibt. */
        if (music_host[0] && strstr(model, music_host)) strcpy(exact, w);
        else if (!strstr(model, "knopf-")) { strcpy(similar, w); others++; }
    }
    free(b);
    if (exact[0]) strcpy(own, exact);
    else if (others == 1) strcpy(own, similar);
    for (int i = 0; i < medias; i++) media[i].own = own[0] && !strcmp(own, media[i].id);
}
void mass_info(const cJSON *result, uint32_t now) {
    double t = cJSON_IsNumber(result) ? result->valuedouble : cJSON_IsString(result) ? atof(result->valuestring) : 0;
    if (t < 1e9) return;
    server_offset = t - now / 1000.0;
    offset_known = true;
    free(info);
    info = strdup(cJSON_IsString(result) ? result->valuestring : "");
    mark();
}
void mass_reset(void) {
    busy = false;
    want_page |= kind != LIB_ROOT && lib.state == LIB_LOADING;
}

music_t *media_music(int s) { media_t *x = media_at(s); return !x || (x->own && music.linked) ? &music : &x->m; }
bool media_is_own(int s) { media_t *x = media_at(s); return !x || (x->own && music.linked); }
const char *media_target(int s) {
    media_t *x = media_at(s);
    if (!core_nav()->online || !entry[0]) return NULL;
    return x ? (x->mass ? x->id : NULL) : own[0] ? own : NULL;
}

const char *media_why(int s) {
    if (media_target(s)) return NULL;
    if (!core_nav()->online) return "Keine Verbindung";
    if (!info) return "Lädt";
    return entry[0] ? "Knopf nicht gefunden" : "Music Assistant nicht gefunden";
}

/* ---------- Mediathek ---------- */

#define PAGE 50
#define LIB_MAX 1000
#define RECENTS 30
#define CELLS 9
const char *const lib_name[LIB_KINDS] = {"Playlists", "Alben", "Radio", "Zuletzt gehört"};
static int look;
static uint32_t revision;
static struct { int item; uint16_t *px; } cell[CELLS];
static struct { bool on; char target[96], uri[160], type[12]; } play;
#define QUEUE_MAX 50
static struct { char target[96], (*title)[96]; int n, first; bool want, plain; lib_state_t state; } queue;

static void drop_cells(void) {
    for (int i = 0; i < CELLS; i++) { free(cell[i].px); cell[i].px = NULL; cell[i].item = -1; }
    art_gen++;
}
void lib_open(lib_kind_t k) {
    if (k == kind) return;
    kind = k;
    look = 0;
    revision++;
    drop_cells();
    if (k == LIB_ROOT) return;
    /* Immer frisch laden: Was gestern gehört wurde, ist heute nicht mehr das Neueste */
    lib.n = 0;
    lib.more = false;
    lib.state = LIB_LOADING;
    want_page = true;
}
lib_kind_t lib_kind(void) { return kind; }
lib_state_t lib_state(void) { return kind == LIB_ROOT ? LIB_READY : lib.state; }
int lib_count(void) { return kind == LIB_ROOT ? LIB_KINDS : lib.n; }
const lib_item_t *lib_item(int i) { return &lib.item[i]; }
uint32_t lib_revision(void) { return revision; }
void lib_look(int sel) {
    look = sel;
    if (kind != LIB_ROOT && lib.more && sel > lib.n - 15) want_page = true;
}
const uint16_t *lib_cover(int i) {
    for (int k = 0; k < CELLS; k++) if (cell[k].px && cell[k].item == i) return cell[k].px;
    return NULL;
}
void lib_play(int i, const char *target) {
    const lib_item_t *it = lib_item(i);
    play.on = true;
    core_copy(play.target, sizeof play.target, target);
    strcpy(play.uri, it->uri);
    strcpy(play.type, it->type);
}
static void on_library(const ask_t *a, const cJSON *r, bool ok) {
    const cJSON *items = get(get(r, "response"), "items"), *e, *by;
    int n = 0;
    if (a->lib != kind || a->offset != lib.n) return;                 /* inzwischen neu geöffnet */
    if (!ok || !cJSON_IsArray(items)) {
        if (!a->offset) lib.state = LIB_FAILED;
        lib.more = false;
        revision++;
        return;
    }
    if (!lib.item) lib.item = calloc(LIB_MAX, sizeof(lib_item_t));
    if (!lib.item) { lib.state = LIB_FAILED; revision++; return; }
    cJSON_ArrayForEach(e, items) {
        n++;
        const char *name = str(e, "name"), *uri = str(e, "uri"), *type = str(e, "media_type"), *img = str(e, "image");
        if (!name || !uri || !type || strlen(uri) >= sizeof ((lib_item_t *)0)->uri || lib.n >= LIB_MAX) continue;
        lib_item_t *it = &lib.item[lib.n++];
        memset(it, 0, sizeof *it);
        core_copy(it->name, sizeof it->name, name);
        strcpy(it->uri, uri);
        core_copy(it->type, sizeof it->type, type);
        if (img && strlen(img) < sizeof it->image) strcpy(it->image, img);
        by = get(e, "artists");
        const char *who = cJSON_IsArray(by) && by->child ? str(by->child, "name") : NULL;
        core_copy(it->by, sizeof it->by, who ? who : !strcmp(type, "radio") ? "Radio" : !strcmp(type, "playlist") ? "Playlist" : "");
    }
    lib.more = a->lib != LIB_RECENT && n >= a->limit && lib.n < LIB_MAX && lib.n > a->offset;
    lib.state = LIB_READY;
    revision++;
}

/* ---------- Warteschlange ---------- */

void queue_open(const char *target) {
    core_copy(queue.target, sizeof queue.target, target);
    queue.want = true;
    queue.plain = false;
    queue.first = queue.n = 0;
    queue.state = LIB_LOADING;
    revision++;
}
lib_state_t queue_state(void) { return queue.state; }
int queue_count(void) { return queue.n; }
const char *queue_title(int i) { return queue.title[i]; }
static void queue_add(const cJSON *e) {
    const char *n = str(e, "name"), *m = str(get(e, "media_item"), "name");
    if ((n || m) && queue.n < QUEUE_MAX) core_copy(queue.title[queue.n++], sizeof *queue.title, m ? m : n);
}
static void on_queue(const ask_t *a, const cJSON *r, bool ok) {
    if (strcmp(a->target, queue.target) || queue.want) return;
    const cJSON *q = get(get(r, "response"), a->target), *e, *items = get(q, "queue_items"), *cur = get(q, "current_index");
    if (!queue.title) queue.title = calloc(QUEUE_MAX, sizeof *queue.title);
    if (!queue.title) ok = false;
    /* Vor Home Assistant 2026.12 gibt es nur den laufenden und den nächsten Titel */
    if (!ok && a->limit) { queue.plain = queue.want = true; return; }
    if (!ok) { queue.state = LIB_FAILED; revision++; return; }
    int at = cJSON_IsNumber(cur) ? cur->valueint : 0;
    if (a->limit && at > a->offset) { queue.first = at; queue.want = true; return; }    /* ab dem laufenden Titel holen */
    queue.n = 0;
    if (cJSON_IsArray(items)) { cJSON_ArrayForEach(e, items) queue_add(e); }
    else { queue_add(get(q, "current_item")); queue_add(get(q, "next_item")); }
    queue.state = LIB_READY;
    revision++;
}

/* ---------- Anfragen ---------- */

bool mass_next(ask_t *a) {
    *a = (ask_t){0};
    if (play.on) {
        play.on = false;
        a->kind = RQ_PLAY;
        strcpy(a->target, play.target);
        strcpy(a->uri, play.uri);
        strcpy(a->type, play.type);
        return true;                /* darauf muss nichts warten */
    }
    if (busy) return false;
    if (queue.want) {
        queue.want = false;
        a->kind = RQ_QUEUE;
        a->limit = queue.plain ? 0 : QUEUE_MAX;
        a->offset = queue.plain ? 0 : queue.first;
        strcpy(a->target, queue.target);
    }
    else if (want_page && kind != LIB_ROOT && entry[0]) {
        want_page = false;
        a->kind = RQ_LIBRARY;
        a->lib = kind;
        a->offset = lib.n;
        a->limit = kind == LIB_RECENT ? RECENTS : PAGE;
        strcpy(a->entry, entry);
    }
    return busy = a->kind != RQ_NONE;
}
void mass_result(const ask_t *a, const cJSON *r, bool ok) {
    if (a->kind == RQ_PLAY) return;
    busy = false;
    if (a->kind == RQ_LIBRARY) on_library(a, r, ok);
    else on_queue(a, r, ok);
}

/* ---------- Befehle an die Player ---------- */

bool media_command(command_t *c, uint32_t now) {
    for (int i = 0; i < medias; i++) {
        media_t *x = &media[i];
        music_t *m = &x->m;
        if (m->want_volume && now - x->sent_ms < 250) continue;
        music_cmd_t w = music_take(m);
        if (w == MC_NONE) continue;
        *c = (command_t){.index = core_find(x->id)};
        strcpy(c->domain, "media_player");
        strcpy(c->entity, x->id);
        switch (w) {
        case MC_VOLUME:
            x->sent_ms = now;
            c->service = "volume_set";
            c->key = "volume_level";
            c->fine = true;
            c->value = m->volume / 100.0f + (m->volume > 0 && m->volume < 100 ? 0.001f : 0);   /* Music Assistant rundet ab */
            break;
        case MC_PLAY: c->service = "media_play"; break;
        case MC_PAUSE: c->service = "media_pause"; break;
        case MC_NEXT: c->service = "media_next_track"; break;
        default: c->service = "media_previous_track";
        }
        return true;
    }
    return false;
}

/* ---------- Bilder ---------- */

/* Der Bilddienst von Music Assistant verkleinert selbst und liefert auf Wunsch immer JPEG ohne Durchsichtigkeit */
static void image_url(char *out, size_t size, const char *in, int px) {
    const char *q = strstr(in, "/imageproxy/") ? strchr(in, '?') : NULL;
    if (q) snprintf(out, size, "%.*s?size=%d&fmt=jpeg", (int)(q - in), in, px);
    else snprintf(out, size, "%s", in);
}
#define SLOT_ART 1000           /* darunter: Eintrag der Mediathek */
bool art_next(art_t *a) {
    int s = core_nav()->source;
    media_t *x = media_at(s);
    if (core_in_music() && x && !media_is_own(s) && strcmp(x->art, x->loaded)) {
        if (!x->art[0]) {
            free((void *)x->m.cover);
            x->m.cover = NULL;
            x->m.cover_rev++;
            x->loaded[0] = 0;
        } else {
            image_url(a->url, sizeof a->url, x->art, 512);
            a->size = COVER;
            a->slot = SLOT_ART + s;
            a->gen = 0;
            return true;
        }
    }
    if (core_nav()->view != VIEW_LIB || kind == LIB_ROOT) return false;
    for (int d = 0; d <= 6; d++) {
        int i = look + (d & 1 ? (d + 1) / 2 : -d / 2);
        if (i < 0 || i >= lib.n || lib_cover(i)) continue;
        const lib_item_t *it = lib_item(i);
        if (it->no_cover || !it->image[0]) continue;
        image_url(a->url, sizeof a->url, it->image, 160);
        a->size = CELL;
        a->slot = i;
        a->gen = art_gen;
        return true;
    }
    return false;
}
void art_done(const art_t *a, uint16_t *px) {
    if (a->slot >= SLOT_ART) {
        media_t *x = media_at(a->slot - SLOT_ART);
        char url[400] = "";
        if (x) image_url(url, sizeof url, x->art, 512);
        if (!x || strcmp(url, a->url)) { free(px); return; }        /* inzwischen läuft etwas anderes */
        free((void *)x->m.cover);
        x->m.cover = px;
        if (px) music_colors(px, &x->m.light, &x->m.dark);
        x->m.cover_rev++;
        strcpy(x->loaded, x->art);
        /* Große Bilder nur für den geöffneten Player behalten */
        for (int i = 0; i < medias; i++) if (&media[i] != x && media[i].m.cover) {
            free((void *)media[i].m.cover);
            media[i].m.cover = NULL;
            media[i].m.cover_rev++;
            media[i].loaded[0] = 0;
        }
        return;
    }
    if (a->gen != art_gen || kind == LIB_ROOT || a->slot >= lib.n) { free(px); return; }
    if (!px) { lib.item[a->slot].no_cover = true; return; }
    int far = 0;
    for (int k = 0; k < CELLS; k++) {
        if (!cell[k].px) { far = k; break; }
        if (abs(cell[k].item - look) > abs(cell[far].item - look)) far = k;
    }
    free(cell[far].px);
    cell[far].px = px;
    cell[far].item = a->slot;
    revision++;
}
