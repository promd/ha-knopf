#include "model.h"
#include "media.h"
#include "music.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define HOLD_MS 2500          /* eigene Eingabe hat so lange Vorrang vor Rückmeldungen */
#define SEND_GAP_MS 250       /* Mindestabstand zwischen Befehlen an dasselbe Gerät */
#define TEMP_SETTLE_MS 700    /* Temperatur erst senden, wenn das Drehen aufhört */
#define TRAVEL_MS 120000      /* spätestens dann gilt eine Fahrt als beendet */
#define START_MS 8000         /* so lange darf der Fahrtbeginn auf sich warten lassen */
#define WANT_MS 15000         /* nicht gestartete Auswahl verfällt */
#define ARM_MS 4000           /* so lange gilt "Nochmal tippen" */
#define HINT_MS 2500
#define FX_SETTLE_MS 600      /* so lange stehen bleiben, dann zeigt die Lampe den Effekt */
#define FX_LIGHTS 8
#define RECENT 5
#define ACTIVE_MS 8000        /* ohne Bedienung wird eine aktivierte Karte wieder zum Blättern frei */
#define COLOR_MS 6000         /* so lange ändert der Ring nach dem Antippen des Farbrads die Farbe */

model_t *g_m;
static nav_t nav;
static dash_t dash[MAX_DASH];
static int dash_n = -1;
static action_t action;
static char action_path[64];

/* Effektnamen je Licht, einmal am Stück angelegt (landet auf dem Gerät im großen Speicher) */
typedef struct { char id[96], names[5400]; uint16_t off[MAX_FX]; int n; } fx_t;
static fx_t *fx;
static char queue_for[128];     /* Titel, zu dem die Warteschlange geladen wurde */
static char recent[RECENT][FX_NAME];
static struct {
    int16_t row[MAX_FX + RECENT + 1];       /* -1 = kein Effekt, sonst Nummer in fx_t */
    int rows, recents, ent, streak;
    bool dirty, tried, was_on;
    char before[FX_NAME];
    uint32_t ms;
} pick;

static float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
static int wrap(int v, int n) { return ((v % n) + n) % n; }
static app_t *app(void) { return &g_m->app[nav.app]; }
static const item_t *cur(void) { return &g_m->item[app()->first + app()->sel]; }
static entity_t *cur_ent(void) { return &g_m->ent[cur()->ent]; }
static bool is_cover(const entity_t *e) { return e->kind == E_COVER || e->kind == E_AWNING; }
static void hint(const char *h, uint32_t now) { nav.hint = h; nav.hint_ms = now; }
static void calm(void) { nav.want = -1; nav.hint = NULL; nav.armed = nav.coloring = nav.active = false; }
static void engage(uint32_t now) { nav.active = true; nav.active_ms = now; }

/* Markisen: Home Assistant meldet 100 = eingefahren, angezeigt wird "wie weit ausgefahren" */
static float shown(const entity_t *e, float pos) { return e->kind == E_AWNING ? 100 - pos : pos; }

static const char *title(const item_t *it) {
    const entity_t *e = &g_m->ent[it->ent];
    return it->name[0] ? it->name : e->friendly[0] ? e->friendly : strchr(e->id, '.') + 1;
}

void core_init(void) {
    free(g_m);
    free(fx);
    g_m = calloc(1, sizeof *g_m);
    fx = calloc(FX_LIGHTS, sizeof *fx);
    memset(&nav, 0, sizeof nav);
    nav.want = -1;
    nav.source = -1;
    dash_n = -1;
    action = ACT_NONE;
}

const nav_t *core_nav(void) { return &nav; }
int core_app_count(void) { return g_m->apps; }
static bool player_on;
int core_menu_count(void) { return g_m->apps + player_on + 1; }
bool core_menu_music(int i) { return player_on && i == g_m->apps; }
bool core_in_music(void) { return nav.view == VIEW_NOW || nav.view == VIEW_SPECTRUM || nav.view == VIEW_LIB || nav.view == VIEW_QUEUE; }
static music_t *playing(void) { return media_music(nav.source); }
const app_t *core_app(int i) { return &g_m->app[i]; }
int core_entity_count(void) { return g_m->ents; }
entity_t *core_entity(int i) { return &g_m->ent[i]; }

int core_find(const char *id) {
    for (int i = 0; i < g_m->ents; i++) if (!strcmp(g_m->ent[i].id, id)) return i;
    return -1;
}

/* Nach einem Wechsel der Konfiguration möglichst dort bleiben, wo man war */
void core_model_changed(const model_t *old) {
    int found = -1;
    if (nav.view == VIEW_FX) nav.view = VIEW_DIAL;
    for (int i = 0; i < g_m->apps; i++) {
        app_t *a = &g_m->app[i];
        for (int k = 0; k < old->apps; k++) {
            const app_t *b = &old->app[k];
            if (strcmp(a->name, b->name)) continue;
            if (k == nav.app) found = i;
            const char *id = old->ent[old->item[b->first + b->sel].ent].id;
            for (int j = 0; j < a->count; j++) if (!strcmp(g_m->ent[g_m->item[a->first + j].ent].id, id)) a->sel = j;
        }
    }
    calm();
    nav.revision++;
    int extra = nav.app - old->apps;            /* Musik oder Einstellungen */
    if (core_in_music() && nav.source < 0) nav.app = g_m->apps;
    else if (core_in_music() && found >= 0 && core_find(media_at(nav.source)->id) >= 0) nav.app = found;
    else if (!old->apps || (nav.view == VIEW_DASH && dash_n < 0)) { nav.view = VIEW_MENU; nav.app = 0; }
    else if (nav.view == VIEW_DASH) nav.app = core_menu_count() - 1;
    else if (extra >= 0) nav.app = g_m->apps + extra;
    else if (found >= 0 && !core_in_music()) { nav.app = found; if (nav.view == VIEW_LIST) nav.sel = app()->sel; }
    else { nav.view = VIEW_MENU; nav.app = 0; }
}

static void drop_commands(entity_t *e) {
    e->want_value = e->want_switch = e->want_stop = e->want_color = e->want_effect = e->off_after = false;
    e->has_goal = e->holding = false;
}

void core_set_online(bool online) {
    if (nav.online == online) return;
    nav.online = online;
    calm();
    if (nav.view == VIEW_FX) nav.view = VIEW_DIAL;
    /* Nichts nachholen: Ein Rollo soll nicht Minuten später überraschend losfahren. */
    for (int i = 0; i < g_m->ents; i++) {
        drop_commands(&g_m->ent[i]);
        if (!online) g_m->ent[i].avail = false;
    }
    if (!online) media_offline();
    if (nav.view == VIEW_QUEUE) nav.view = VIEW_NOW;
}

/* ---------- Dashboard-Auswahl ---------- */

void core_set_dashboards(const dash_t *list, int n) {
    dash_n = n > MAX_DASH ? MAX_DASH : n;
    if (n > 0) memcpy(dash, list, dash_n * sizeof *dash);
    if (nav.view == VIEW_DASH) nav.sel = 0;
}
void core_choose_dashboard(const char *why) {
    calm();
    nav.view = VIEW_DASH;
    nav.sel = 0;
    dash_n = -1;
    nav.hint = why;
    nav.hint_ms = 0;            /* bleibt stehen, bis gewählt wird */
    action = ACT_LIST_DASHBOARDS;
}
action_t core_take_action(char *path, size_t size) {
    action_t r = action;
    action = ACT_NONE;
    if (r == ACT_USE_DASHBOARD) core_copy(path, size, action_path);
    return r;
}

/* ---------- Effekte ---------- */

static fx_t *fx_of(const entity_t *e) {
    for (int i = 0; fx && i < FX_LIGHTS; i++) if (fx[i].n && !strcmp(fx[i].id, e->id)) return &fx[i];
    return NULL;
}
static const char *fx_name(const fx_t *f, int i) { return f->names + f->off[i]; }
static bool is_none(const char *n) { return !n[0] || !strcasecmp(n, "solid") || !strcasecmp(n, "off") || !strcasecmp(n, "none"); }
/* Der Name, mit dem dieses Licht "kein Effekt" meint: bei WLED "Solid", sonst "off" */
static const char *none_name(const fx_t *f) {
    for (int i = 0; i < f->n; i++) if (is_none(fx_name(f, i))) return fx_name(f, i);
    return "off";
}
static void learn_effects(const entity_t *e, const char *const *names, int count) {
    fx_t *f = fx_of(e);
    for (int i = 0; !f && fx && i < FX_LIGHTS; i++) if (!fx[i].n || core_find(fx[i].id) < 0) f = &fx[i];
    if (!f) return;
    /* Eine offene Liste zeigt noch auf die alten Namen */
    if (nav.view == VIEW_FX && cur_ent() == e) nav.view = VIEW_DIAL;
    strcpy(f->id, e->id);
    f->n = 0;
    for (size_t i = 0, used = 0; i < (size_t)count && f->n < MAX_FX; i++) {
        size_t len = strlen(names[i]);
        /* Gekürzte Namen würde das Licht nicht kennen, "RSVD" und "-" sind bei WLED leere Plätze */
        if (!len || len >= FX_NAME || used + len + 1 > sizeof f->names || !strcmp(names[i], "RSVD") || !strcmp(names[i], "-")) continue;
        strcpy(f->names + used, names[i]);
        f->off[f->n++] = used;
        used += len + 1;
    }
}
bool core_has_effects(void) {
    if (nav.view != VIEW_DIAL || !nav.online || nav.app >= g_m->apps) return false;
    const entity_t *e = cur_ent();
    return e->kind == E_LIGHT && e->avail && !e->risky && !cur()->confirm && fx_of(e);
}
static const fx_t *sorting;
static int by_name(const void *a, const void *b) {
    return strcasecmp(fx_name(sorting, *(const int16_t *)a), fx_name(sorting, *(const int16_t *)b));
}
void core_open_effects(uint32_t now) {
    if (!core_has_effects()) return;
    const entity_t *e = cur_ent();
    const fx_t *f = fx_of(e);
    calm();
    memset(&pick, 0, sizeof pick);
    pick.ent = cur()->ent;
    pick.was_on = e->on;
    pick.ms = now;
    core_copy(pick.before, sizeof pick.before, e->effect);
    pick.row[pick.rows++] = -1;
    for (int k = 0; k < RECENT; k++)
        for (int i = 0; recent[k][0] && i < f->n; i++) if (!strcmp(recent[k], fx_name(f, i))) { pick.row[pick.rows++] = i; pick.recents++; break; }
    int first = pick.rows;
    for (int i = 0; i < f->n; i++) if (!is_none(fx_name(f, i))) pick.row[pick.rows++] = i;
    sorting = f;
    qsort(pick.row + first, pick.rows - first, sizeof *pick.row, by_name);
    nav.view = VIEW_FX;
    nav.sel = 0;
    for (int i = pick.rows - 1; i > 0; i--) if (!strcmp(fx_name(f, pick.row[i]), e->effect)) nav.sel = i;
}
static void hold(entity_t *e, uint32_t now);
static void set_effect(entity_t *e, const char *name, uint32_t now) {
    hold(e, now);
    if (!e->on) { e->on = true; if (e->value < 1) e->value = 100; }
    core_copy(e->effect, sizeof e->effect, name);
    e->want_effect = true;
    e->off_after = false;
}
static void try_effect(uint32_t now) {
    entity_t *e = &g_m->ent[pick.ent];
    const fx_t *f = fx_of(e);
    pick.dirty = false;
    if (!f) return;
    int r = pick.row[nav.sel];
    const char *name = r < 0 ? none_name(f) : fx_name(f, r);
    if (e->on && (!strcmp(name, e->effect) || (r < 0 && is_none(e->effect)))) return;
    set_effect(e, name, now);
    pick.tried = true;
}
static void cancel_effect(uint32_t now) {
    entity_t *e = &g_m->ent[pick.ent];
    const fx_t *f = fx_of(e);
    nav.view = VIEW_DIAL;
    engage(now);
    if (!pick.tried || !f) return;
    set_effect(e, pick.before[0] ? pick.before : none_name(f), now);
    e->off_after = !pick.was_on;
}
static feedback_t accept_effect(uint32_t now) {
    try_effect(now);
    int r = pick.row[nav.sel];
    nav.view = VIEW_DIAL;
    engage(now);
    if (r < 0) return FB_OK;
    char name[FX_NAME];
    core_copy(name, sizeof name, fx_name(fx_of(&g_m->ent[pick.ent]), r));
    int k = 0;
    while (k < RECENT - 1 && strcmp(recent[k], name)) k++;
    if (!k && !strcmp(recent[0], name)) return FB_OK;
    memmove(recent[1], recent[0], k * sizeof recent[0]);
    strcpy(recent[0], name);
    action = ACT_SAVE_RECENT;
    return FB_OK;
}
void core_get_recent(char *out, size_t size) {
    size_t n = 0;
    out[0] = 0;
    for (int k = 0; k < RECENT && recent[k][0]; k++) n += snprintf(out + n, size > n ? size - n : 0, "%s%s", k ? "\n" : "", recent[k]);
}
void core_set_recent(const char *t) {
    memset(recent, 0, sizeof recent);
    for (int k = 0; k < RECENT && *t; ) {
        size_t n = strcspn(t, "\n");
        if (n && n < FX_NAME) memcpy(recent[k++], t, n);
        t += n + (t[n] != 0);
    }
}

static int player_boost_db;
void core_set_player(bool on, int boost_db) {
    if (on != player_on || boost_db != player_boost_db) nav.revision++;      /* Liste neu zeichnen */
    if (on != player_on) {              /* der Menüpunkt "Musik" kommt oder geht */
        if (core_in_music() && nav.source < 0) nav.view = VIEW_MENU;
        if (!on && nav.app > g_m->apps) nav.app--;
        if (on && nav.app >= g_m->apps) nav.app++;
    }
    player_on = music.on = on;
    player_boost_db = boost_db;
}
static int rotation;
int core_rotation(void) { return rotation; }
void core_set_rotation(int q) {
    rotation = q & 3;
    nav.revision++;                         /* Liste neu zeichnen */
}
enum { SET_DASH, SET_PLAYER, SET_BOOST, SET_ROTATE, SET_UPDATE, SET_WIFI, SET_BACK, SET_COUNT };
static const char *setting(int i) {
    static const char *const names[] = {"Dashboard wählen", "", "", "", "Update über WLAN", "WLAN einrichten", "Zurück"};
    if (i == SET_BOOST) return player_boost_db >= 10 ? "Ausgang: +10 dB" : player_boost_db ? "Ausgang: +6 dB" : "Ausgang: normal";
    static const char *const turned[] = {"Anzeige: 0°", "Anzeige: 90°", "Anzeige: 180°", "Anzeige: 270°"};
    if (i == SET_ROTATE) return turned[rotation];
    return i != SET_PLAYER ? names[i] : player_on ? "Player ausschalten" : "Player einschalten";
}
int core_list_count(void) {
    switch (nav.view) {
    case VIEW_LIST: return app()->count;
    case VIEW_SETTINGS: return SET_COUNT;
    case VIEW_DASH: return dash_n > 0 ? dash_n : 1;
    case VIEW_FX: return pick.rows;
    case VIEW_LIB: return lib_count();
    case VIEW_QUEUE: return queue_state() == LIB_READY && queue_count() ? queue_count() : 1;
    default: return 0;
    }
}
const char *core_list_name(int i) {
    if (nav.view == VIEW_LIB) return lib_kind() == LIB_ROOT ? lib_name[i] : lib_item(i)->name;
    if (nav.view == VIEW_QUEUE) return queue_state() == LIB_LOADING ? "Lädt" : queue_state() == LIB_FAILED ? "Nicht verfügbar" : !queue_count() ? "Leer" : queue_title(i);
    if (nav.view == VIEW_LIST) return title(&g_m->item[app()->first + i]);
    if (nav.view == VIEW_SETTINGS) return setting(i);
    if (nav.view == VIEW_FX) { const fx_t *f = fx_of(&g_m->ent[pick.ent]); return pick.row[i] < 0 || !f ? "Kein Effekt" : fx_name(f, pick.row[i]); }
    return dash_n > 0 ? dash[i].title : !nav.online ? "Verbinde" : dash_n < 0 ? "Lädt" : "Keine gefunden";
}

const char *core_app_title(void) { return nav.app < g_m->apps ? title(cur()) : ""; }
const char *core_list_head(void) {
    if (nav.view == VIEW_DASH) return nav.hint ? nav.hint : "Dashboard wählen";
    if (nav.view == VIEW_LIB) return "Mediathek";
    if (nav.view == VIEW_QUEUE) return "Als Nächstes";
    if (nav.view != VIEW_FX) return "";
    return nav.sel > 0 && nav.sel <= pick.recents ? "Zuletzt benutzt" : "Tippen übernimmt";
}

/* ---------- Rückmeldungen aus Home Assistant ---------- */

static void finish_goal(entity_t *e) { e->has_goal = e->seen_moving = false; }

static void describe(entity_t *e, const report_t *r) {
    if (r->friendly) core_copy(e->friendly, sizeof e->friendly, r->friendly);
    if (r->unit) core_copy(e->unit, sizeof e->unit, r->unit);
    if (r->features >= 0 && is_cover(e)) { e->no_position = !(r->features & 4); e->no_stop = !(r->features & 8); }
    if (r->dimmable >= 0) e->dimmable = r->dimmable;
    if (r->colored >= 0) e->colored = r->colored;
    if (r->effects && e->kind == E_LIGHT) learn_effects(e, r->effects, r->effect_count);
    if (r->device_class && is_cover(e)) {
        const char *c = r->device_class;
        e->kind = e->named_awning || !strcmp(c, "awning") ? E_AWNING : E_COVER;
        e->risky = !strcmp(c, "garage") || !strcmp(c, "gate") || !strcmp(c, "door");
    }
    if (!isnan(r->tmin)) e->tmin = r->tmin;
    if (!isnan(r->tmax) && r->tmax > e->tmin) e->tmax = r->tmax;
    if (!isnan(r->tstep) && r->tstep >= 0.1f) e->tstep = r->tstep;
}

void core_report(int i, const report_t *r) {
    if (i < 0 || i >= g_m->ents) return;
    entity_t *e = &g_m->ent[i];
    const char *state = r->state;
    describe(e, r);
    if (state) {
        e->avail = strcmp(state, "unavailable") && (e->kind == E_TRIGGER || strcmp(state, "unknown"));
        if (!e->avail) { drop_commands(e); return; }
    }
    switch (e->kind) {
    case E_COVER:
    case E_AWNING:
        if (state) {
            e->dir = !strcmp(state, "opening") ? 1 : !strcmp(state, "closing") ? -1 : 0;
            if (isnan(r->position) && (e->no_position || !strcmp(state, "closed")))
                e->value = !strcmp(state, "closed") ? 0 : !strcmp(state, "open") ? 100 : e->value;
        }
        if (!isnan(r->position)) e->value = clampf(r->position, 0, 100);
        if (e->has_goal) {
            if (e->dir) e->seen_moving = true;
            else if (fabsf(e->value - e->goal) <= 2 || e->seen_moving) finish_goal(e);
        }
        break;
    case E_LIGHT:
    case E_SWITCH: {
        bool on = state ? !strcmp(state, "on") : (e->holding ? e->rx_on : e->on);
        float v = e->holding ? e->rx_value : e->value;
        if (!isnan(r->brightness)) v = clampf(roundf(r->brightness * 100 / 255), on ? 1 : 0, 100);
        else if (on && (v < 1 || !e->dimmable)) v = 100;
        /* Weiß hat keinen Farbton, der zuletzt gewählte bleibt dann stehen */
        if (!isnan(r->hue) && !isnan(r->sat)) {
            float *h = e->holding ? &e->rx_hue : &e->hue, *s = e->holding ? &e->rx_sat : &e->sat;
            *s = clampf(r->sat, 0, 100);
            if (*s >= 1) *h = clampf(r->hue, 0, 360);
        }
        /* Ausgeschaltet meldet Home Assistant keinen Effekt, die Lampe merkt ihn sich trotzdem */
        if (r->effect && on) core_copy(e->holding ? e->rx_effect : e->effect, FX_NAME, r->effect);
        if (e->holding) { e->rx_on = on; e->rx_value = v; }
        else { e->on = on; e->value = v; }
        break;
    }
    case E_CLIMATE: {
        bool on = state ? strcmp(state, "off") != 0 : (e->holding ? e->rx_on : e->on);
        float t = !isnan(r->temp) ? r->temp : (e->holding ? e->rx_temp : e->temp);
        if (state) core_copy(e->text, sizeof e->text, state);
        if (e->holding) { e->rx_on = on; e->rx_temp = t; }
        else { e->on = on; e->temp = t; }
        break;
    }
    case E_SENSOR:
        if (state) {
            char *end;
            e->value = strtof(state, &end);
            if (end == state || *end) { e->value = NAN; core_copy(e->text, sizeof e->text, state); }
            e->on = !strcmp(state, "on");
        }
        break;
    case E_LOCK:
        if (state) {
            e->on = !strcmp(state, "locked");
            core_copy(e->text, sizeof e->text, state);
            if (strcmp(state, "locking") && strcmp(state, "unlocking")) e->holding = false;
        }
        break;
    default:
        if (state) e->on = !strcmp(state, "on");
    }
}

/* Ab jetzt gilt die eigene Eingabe; der zuletzt gemeldete Stand wird gemerkt. */
static void hold(entity_t *e, uint32_t now) {
    if (!e->holding) { e->rx_on = e->on; e->rx_value = e->value; e->rx_temp = e->temp; e->rx_hue = e->hue; e->rx_sat = e->sat; strcpy(e->rx_effect, e->effect); }
    e->holding = true;
    e->hold_ms = now;
}

void core_tick(uint32_t now) {
    media_tick(now);
    if (nav.view == VIEW_LIB) lib_look(nav.sel);
    if (nav.view == VIEW_SPECTRUM && !media_is_own(nav.source)) nav.view = VIEW_NOW;
    if (nav.view == VIEW_QUEUE) {           /* mit dem nächsten Titel rückt auch die Liste weiter */
        if (strcmp(queue_for, playing()->title)) core_open_queue(now);
        if (nav.sel >= core_list_count()) nav.sel = 0;
    }
    if (nav.hint && nav.view != VIEW_DASH && now - nav.hint_ms > HINT_MS) nav.hint = NULL;
    if (nav.armed && now - nav.armed_ms > ARM_MS) nav.armed = false;
    if (nav.view == VIEW_FX) {
        if (!g_m->ent[pick.ent].avail) nav.view = VIEW_DIAL;
        else if (pick.dirty && now - pick.ms > FX_SETTLE_MS) try_effect(now);
    }
    if (nav.coloring && now - nav.color_ms > COLOR_MS) nav.coloring = false;
    if (nav.want >= 0 && now - nav.want_ms > WANT_MS) nav.want = -1;
    if (nav.active && (!cur_ent()->avail || (now - nav.active_ms > ACTIVE_MS && nav.want < 0 && !nav.armed && !nav.coloring))) nav.active = false;
    for (int i = 0; i < g_m->ents; i++) {
        entity_t *e = &g_m->ent[i];
        if (e->has_goal && !e->want_value) {
            uint32_t t = now - e->goal_ms;
            if (t > TRAVEL_MS || (!e->seen_moving && t > START_MS && fabsf(e->value - e->goal) <= 2)) finish_goal(e);
        }
        if (e->holding && !e->want_value && !e->want_switch && !e->want_color && !e->want_effect && now - e->hold_ms > HOLD_MS) {
            e->holding = false;
            if (e->kind == E_LOCK) continue;
            e->on = e->rx_on;
            if (e->kind != E_CLIMATE) e->value = e->rx_value;
            e->temp = e->rx_temp;
            e->hue = e->rx_hue;
            e->sat = e->rx_sat;
            strcpy(e->effect, e->rx_effect);
        }
    }
}

/* ---------- Befehle ---------- */

bool core_next_command(command_t *c, uint32_t now) {
    if (!nav.online) return false;
    for (int i = 0; i < g_m->ents; i++) {
        entity_t *e = &g_m->ent[i];
        if (!e->want_value && !e->want_switch && !e->want_stop && !e->want_color && !e->want_effect) continue;
        if (!e->want_stop && e->sent_any && now - e->sent_ms < SEND_GAP_MS) continue;
        *c = (command_t){.index = i, .integer = true};
        strcpy(c->entity, e->id);
        snprintf(c->domain, sizeof c->domain, "%.*s", (int)strcspn(e->id, "."), e->id);
        switch (e->kind) {
        case E_COVER:
        case E_AWNING:
            if (e->want_stop) { c->service = "stop_cover"; e->want_stop = false; }
            else {
                if (e->no_position) c->service = e->goal > 50 ? "open_cover" : "close_cover";
                else { c->service = "set_cover_position"; c->key = "position"; c->value = e->goal; }
                e->goal_ms = now;
            }
            e->want_value = false;
            break;
        case E_LIGHT:
        case E_SWITCH:
            c->service = e->on ? "turn_on" : "turn_off";
            if (e->on && e->want_value && e->dimmable) { c->key = "brightness_pct"; c->value = e->value; }
            if (e->on && e->want_color) { c->has_color = true; c->hue = e->hue; c->sat = e->sat; }
            if (e->on && e->want_effect) strcpy(c->effect, e->effect);
            e->want_value = e->want_switch = e->want_color = e->want_effect = false;
            if (e->off_after) { e->off_after = e->on = false; e->want_switch = true; }     /* war vor der Vorschau aus */
            break;
        case E_CLIMATE:
            if (e->want_switch) { c->service = e->on ? "turn_on" : "turn_off"; e->want_switch = false; }
            else {
                if (now - e->hold_ms < TEMP_SETTLE_MS) continue;
                c->service = "set_temperature"; c->key = "temperature"; c->value = e->temp; c->integer = false;
                e->want_value = false;
            }
            break;
        case E_TRIGGER:
            c->service = strstr(c->domain, "button") ? "press" : "turn_on";
            e->want_switch = false;
            break;
        case E_LOCK:
            c->service = e->rx_on ? "unlock" : "lock";
            e->want_switch = false;
            break;
        default:
            e->want_value = e->want_switch = e->want_stop = e->want_color = e->want_effect = false;
            continue;
        }
        e->sent_any = true;
        e->sent_ms = now;
        if (e->holding) e->hold_ms = now;
        return true;
    }
    return false;
}

void core_command_failed(int i, uint32_t now) {
    if (i < 0 || i >= g_m->ents) return;
    finish_goal(&g_m->ent[i]);
    g_m->ent[i].hold_ms = now - HOLD_MS - 1;   /* gemeldeten Stand sofort wieder zeigen */
    if (nav.view == VIEW_DIAL) hint("Fehlgeschlagen", now);
}

/* ---------- Bedienung ---------- */

static float step5(float v, int n) {
    float b = n > 0 ? floorf(v / 5 + 0.001f) : ceilf(v / 5 - 0.001f);
    return clampf((b + n) * 5, 0, 100);
}
static feedback_t select_item(int i) {
    if (app()->count < 2) return FB_LIMIT;
    app()->sel = wrap(i, app()->count);
    calm();
    return FB_TICK;
}
/* Das Karussell läuft erst ab vier Einträgen im Kreis, darunter stößt es an. */
static feedback_t move_menu(int n) {
    int count = core_menu_count(), to = nav.app + n;
    if (count >= 4) nav.app = wrap(to, count);
    else {
        to = to < 0 ? 0 : to >= count ? count - 1 : to;
        if (to == nav.app) return FB_LIMIT;
        nav.app = to;
    }
    return FB_TICK;
}
static feedback_t move_list(int n) {
    int count = core_list_count();
    if (count < 2) return FB_LIMIT;
    if (count >= 5 && !(nav.view == VIEW_LIB || nav.view == VIEW_QUEUE)) { nav.sel = wrap(nav.sel + n, count); return FB_TICK; }
    int to = nav.sel + n;
    to = to < 0 ? 0 : to >= count ? count - 1 : to;
    if (to == nav.sel) return FB_LIMIT;
    nav.sel = to;
    return FB_TICK;
}

/* Karten mit Rückfrage bleiben ohne Farbrad, dort soll nichts sofort schalten. */
bool core_has_wheel(void) {
    if (nav.view != VIEW_DIAL || !nav.online) return false;
    const entity_t *e = cur_ent();
    return e->kind == E_LIGHT && e->colored && e->avail && !e->risky && !cur()->confirm;
}
feedback_t core_pick(float hue, float sat, uint32_t now) {
    if (!core_has_wheel() || !nav.active) return FB_NONE;
    engage(now);
    entity_t *e = cur_ent();
    bool tick = !nav.coloring || (int)(hue / 30) != (int)(e->hue / 30);
    nav.hint = NULL;
    nav.coloring = true;
    nav.color_ms = now;
    hold(e, now);
    if (!e->on) { e->on = true; if (e->value < 1) e->value = 100; }
    e->off_after = false;
    e->hue = clampf(hue, 0, 360);
    e->sat = clampf(sat, 0, 100);
    e->want_color = true;
    return tick ? FB_TICK : FB_NONE;
}
uint32_t core_rgb(float hue, float sat) {
    uint32_t c = 0;
    for (int i = 5; i > 0; i -= 2) {            /* Rot, Grün, Blau mit voller Helligkeit */
        float k = fmodf(i + hue / 60, 6), x = clampf(fminf(k, 4 - k), 0, 1);
        c = c << 8 | (uint32_t)lroundf(255 * (1 - sat / 100 * x));
    }
    return c;
}

feedback_t core_turn(int n, uint32_t now) {
    if (!n) return FB_NONE;
    if (nav.view == VIEW_MENU) return move_menu(n);
    if (nav.view == VIEW_NOW || nav.view == VIEW_SPECTRUM) return music_turn(playing(), n, now) ? FB_TICK : FB_LIMIT;
    if (nav.view == VIEW_FX) {              /* zügiges Drehen überspringt Einträge, die Liste ist lang */
        pick.streak = now - pick.ms < 90 ? pick.streak + 1 : 0;
        pick.ms = now;
        pick.dirty = true;
        if (pick.rows > 30) n *= pick.streak > 14 ? 6 : pick.streak > 5 ? 3 : 1;
    }
    if (nav.view == VIEW_LIB) {             /* ebenso in langen Mediatheken */
        static uint32_t last;
        static int streak;
        streak = now - last < 90 ? streak + 1 : 0;
        last = now;
        if (lib_count() > 30) n *= streak > 14 ? 5 : streak > 5 ? 2 : 1;
    }
    if (nav.view != VIEW_DIAL) return move_list(n);

    const item_t *it = cur();
    entity_t *e = cur_ent();
    /* Blättern, solange die Karte nicht angetippt ist oder der Ring dort nichts einzustellen hat */
    if (!nav.active || e->kind == E_TRIGGER || e->kind == E_LOCK || (!is_cover(e) && e->kind != E_CLIMATE && (e->risky || it->confirm)))
        return select_item(app()->sel + n);
    engage(now);
    nav.hint = NULL;
    nav.armed = false;
    if (!e->avail) return FB_ERROR;
    if (is_cover(e)) {
        float old = nav.want >= 0 ? nav.want : roundf(shown(e, e->value));
        nav.want = e->no_position ? (n > 0 ? 100 : 0) : step5(old, n);
        nav.want_ms = now;
        return nav.want == old ? FB_LIMIT : FB_TICK;
    }
    if (e->kind == E_CLIMATE) {
        if (isnan(e->temp)) return FB_NONE;
        float t = clampf((roundf(e->temp / e->tstep) + n) * e->tstep, e->tmin, e->tmax);
        if (fabsf(t - e->temp) < 0.01f) return FB_LIMIT;
        hold(e, now);
        e->temp = t;
        e->want_value = true;
        return FB_TICK;
    }
    if (nav.coloring && core_has_wheel())       /* aus Weiß heraus gleich in die kräftige Farbe */
        return core_pick(fmodf(e->hue + n * 10 + 720, 360), e->sat < 5 ? 100 : e->sat, now), FB_TICK;
    float old = e->on ? e->value : 0;
    float v = e->dimmable ? step5(old, n) : n > 0 ? 100 : 0;
    if (v == old) return FB_LIMIT;
    hold(e, now);
    e->on = v > 0;
    if (v > 0) e->value = v;
    e->want_value = true;
    return FB_TICK;
}

/* true = es darf losgehen; sonst wird erst einmal nachgefragt */
static bool confirmed(bool needed, uint32_t now) {
    if (!needed) return true;
    if (nav.armed) { nav.armed = false; return true; }
    nav.armed = true;
    nav.armed_ms = now;
    nav.want_ms = now;
    return false;
}

static feedback_t tap_cover(entity_t *e, bool ask, uint32_t now) {
    if (nav.want < 0) {
        if (!e->has_goal && !e->dir) return FB_NONE;
        if (e->no_stop) { hint("Kein Stopp möglich", now); return FB_ERROR; }
        e->want_stop = true;                /* Anhalten geht immer ohne Rückfrage */
        e->want_value = false;
        finish_goal(e);
        return FB_OK;
    }
    if (!confirmed(ask, now)) return FB_LIMIT;
    float pos = shown(e, nav.want);
    nav.want = -1;
    if (!e->has_goal && !e->dir && fabsf(e->value - pos) < 1) return FB_OK;
    e->goal = pos;
    e->has_goal = e->want_value = true;
    e->seen_moving = e->want_stop = false;
    e->goal_ms = now;
    return FB_OK;
}

static feedback_t tap_list(uint32_t now) {
    if (nav.view == VIEW_FX) return accept_effect(now);
    if (nav.view == VIEW_LIST) { app()->sel = nav.sel; calm(); nav.view = VIEW_DIAL; return FB_OK; }
    if (nav.view == VIEW_SETTINGS) {
        if (nav.sel == SET_DASH) core_choose_dashboard(NULL);
        else if (nav.sel == SET_PLAYER) action = ACT_PLAYER;
        else if (nav.sel == SET_BOOST) action = ACT_BOOST;
        else if (nav.sel == SET_ROTATE) { core_set_rotation(rotation + 1); action = ACT_ROTATE; }
        else if (nav.sel == SET_UPDATE) action = ACT_UPDATE;
        else if (nav.sel == SET_WIFI) action = ACT_WIFI_SETUP;
        else core_open_menu();
        return FB_OK;
    }
    if (dash_n == 0) { core_choose_dashboard(nav.hint); return FB_OK; }
    if (dash_n < 0) return FB_NONE;
    core_copy(action_path, sizeof action_path, dash[nav.sel].path);
    action = ACT_USE_DASHBOARD;
    dash_n = -1;                            /* zeigt "Lädt", bis die Konfiguration da ist */
    nav.sel = 0;
    nav.hint = NULL;
    return FB_OK;
}

static feedback_t tap_library(void) {
    if (lib_kind() == LIB_ROOT) {
        if (!media_target(nav.source)) return FB_ERROR;
        lib_open(nav.sel);
        nav.sel = 0;
        return FB_OK;
    }
    const char *target = media_target(nav.source);
    if (!target) return FB_ERROR;
    if (nav.sel >= lib_count()) return FB_LIMIT;
    lib_play(nav.sel, target);
    nav.view = VIEW_NOW;
    return FB_OK;
}

feedback_t core_tap(uint32_t now) {
    if (nav.view == VIEW_MENU) {
        calm();
        nav.view = nav.app < g_m->apps ? VIEW_DIAL : core_menu_music(nav.app) ? VIEW_NOW : VIEW_SETTINGS;
        nav.sel = 0;
        if (nav.view == VIEW_NOW) nav.source = -1;
        return FB_OK;
    }
    if (nav.view == VIEW_LIB) return tap_library();
    if (nav.view == VIEW_QUEUE) {
        if (queue_state() != LIB_READY || !queue_count()) return FB_LIMIT;
        if (nav.sel && !music_skip(playing(), nav.sel)) return FB_LIMIT;
        nav.view = VIEW_NOW;
        return FB_OK;
    }
    if (core_in_music()) return core_music_tap(0);
    if (nav.view != VIEW_DIAL) return tap_list(now);
    if (nav.coloring) { nav.coloring = false; engage(now); return FB_OK; }
    if (!nav.online) { hint("Keine Verbindung", now); return FB_ERROR; }

    entity_t *e = cur_ent();
    if (e->kind == E_SENSOR) return FB_NONE;
    if (!e->avail) return FB_ERROR;
    if (e->kind == E_MEDIA) {
        int m = media_index(e->id);     /* -1 = mehr Player als Plätze */
        if (m < 0) return FB_ERROR;
        calm();
        nav.source = m;
        nav.view = VIEW_NOW;
        return FB_OK;
    }
    bool ask = e->risky || cur()->confirm;
    if (!nav.active) {
        engage(now);
        /* Nur Anhalten geht sofort, darauf soll man nicht zweimal tippen müssen */
        if (!is_cover(e) || (!e->has_goal && !e->dir)) return FB_OK;
    }
    engage(now);
    if (is_cover(e)) return tap_cover(e, ask, now);
    /* Eine Heizung schaltet man selten und besser nicht aus Versehen. */
    if (!confirmed(ask || (e->kind == E_CLIMATE && e->on), now)) return FB_LIMIT;
    if (e->kind == E_TRIGGER) { e->want_switch = true; hint("Gestartet", now); return FB_OK; }
    hold(e, now);
    e->want_switch = true;
    if (e->kind == E_LOCK) return FB_OK;    /* Anzeige wartet auf das Schloss selbst */
    e->on = !e->on;
    if (e->on && e->value < 1) e->value = 100;
    if (e->kind != E_CLIMATE) e->want_value = e->want_color = e->want_effect = e->off_after = false;
    return FB_OK;
}

feedback_t core_music_tap(int part) {
    music_t *m = playing();
    m->volume_shown = false;
    if (!part && !music_any(m) && media_target(nav.source)) {       /* nichts da: etwas aussuchen */
        lib_open(LIB_ROOT);
        nav.view = VIEW_LIB;
        nav.sel = 0;
        return FB_OK;
    }
    return (part ? music_skip(m, part) : music_tap(m)) ? FB_OK : FB_LIMIT;
}

/* Seiten nebeneinander: Läuft gerade, Spektrum (nur dieser Knopf), Mediathek (nur Music Assistant) */
int core_music_pages(int *at) {
    bool own = media_is_own(nav.source), lib = nav.source < 0 || media_target(nav.source);
    if (at) *at = nav.view == VIEW_SPECTRUM ? 1 : nav.view == VIEW_LIB ? 1 + own : 0;
    return 1 + own + lib;
}
static feedback_t swipe_music(int dir) {
    if (nav.view == VIEW_QUEUE) { if (dir > 0) return FB_LIMIT; nav.view = VIEW_NOW; return FB_TICK; }
    if (nav.view == VIEW_LIB && lib_kind() != LIB_ROOT) {
        if (dir > 0) return FB_LIMIT;
        nav.sel = lib_kind();
        lib_open(LIB_ROOT);
        return FB_TICK;
    }
    int at, n = core_music_pages(&at);
    if (at + dir < 0 && nav.source >= 0 && nav.app < g_m->apps) { nav.view = VIEW_DIAL; calm(); return FB_TICK; }
    if (at + dir < 0 || at + dir >= n) return FB_LIMIT;
    at += dir;
    nav.view = !at ? VIEW_NOW : at == 1 && media_is_own(nav.source) ? VIEW_SPECTRUM : VIEW_LIB;
    if (nav.view == VIEW_LIB) { lib_open(LIB_ROOT); nav.sel = 0; }
    return FB_TICK;
}
void core_open_queue(uint32_t now) {
    const char *target = media_target(nav.source);
    (void)now;
    if (!target || !music_any(playing()) || !core_in_music() || nav.view == VIEW_LIB) return;
    if (nav.view != VIEW_QUEUE) nav.sel = 0;
    strcpy(queue_for, playing()->title);
    playing()->volume_shown = false;
    queue_open(target);
    nav.view = VIEW_QUEUE;
}

feedback_t core_swipe(int dir) {
    if (nav.view == VIEW_MENU) return move_menu(dir);
    if (core_in_music()) return swipe_music(dir);
    if (nav.view == VIEW_FX) { if (dir < 0) cancel_effect(pick.ms); return dir < 0 ? FB_OK : FB_LIMIT; }
    if (nav.view != VIEW_DIAL) return move_list(dir);
    if (nav.active && app()->count < 2) { calm(); return FB_TICK; }     /* sonst käme man hier nur durch Warten heraus */
    return select_item(app()->sel + dir);
}

void core_open_list(void) {
    if (nav.view != VIEW_DIAL) return;
    nav.view = VIEW_LIST;
    nav.sel = app()->sel;
    calm();
}

void core_open_menu(void) {
    if (!g_m->apps && !player_on) return;   /* ohne Dashboard und Player gibt es nichts zu öffnen */
    if (nav.view == VIEW_DASH) nav.app = core_menu_count() - 1;
    if (nav.view == VIEW_FX) cancel_effect(pick.ms);
    nav.view = VIEW_MENU;
    calm();
}

/* ---------- Anzeige ---------- */

static void number(dial_t *d, float v, bool one, const char *suffix) {
    char b[24];
    snprintf(b, sizeof b, one ? "%.1f%s" : "%.0f%s", v, suffix);
    char *p = strchr(b, '.');
    if (p) *p = ',';
    core_copy(d->number, sizeof d->number, b);
}
#define STATUS(s) core_copy(d->status, sizeof d->status, s)

static void sensor_dial(dial_t *d, const entity_t *e) {
    if (isnan(e->value)) {
        if (!strncmp(e->id, "binary", 6)) { strcpy(d->number, e->on ? "An" : "Aus"); d->frac = e->on ? 100 : 0; }
        else STATUS(e->text);
        return;
    }
    float v = e->value, top = fabsf(v);
    char unit[16];
    core_copy(unit, sizeof unit, e->unit);
    if (!strcmp(unit, "%")) top = 100;
    else for (int i = 0; i < app()->count; i++) {       /* Vergleich mit den Nachbarn gleicher Einheit */
        const entity_t *o = &g_m->ent[g_m->item[app()->first + i].ent];
        if (o->kind == E_SENSOR && o->avail && !isnan(o->value) && !strcmp(o->unit, e->unit) && fabsf(o->value) > top) top = fabsf(o->value);
    }
    d->frac = top > 0 ? clampf(fabsf(v) / top * 100, 0, 100) : 0;
    if (fabsf(v) >= 1000 && (!strcmp(unit, "W") || !strcmp(unit, "Wh"))) { v /= 1000; snprintf(unit, sizeof unit, "k%s", e->unit); }
    else if (fabsf(v) >= 10000) { v /= 1000; snprintf(unit, sizeof unit, "Tsd. %s", e->unit); }
    number(d, v, fabsf(v) < 100 && (v != roundf(v) || unit[0] == 'k'), "");
    STATUS(unit);
}

void core_dial(dial_t *d) {
    static const uint32_t color[E_KINDS] = {0x6cc3f5, 0xff8a5c, 0xffc94d, 0xffc94d, 0x8fd6b4, 0x6cc3f5, 0xc9b6f2, 0x8fd6b4, 0xc9b6f2};
    static const uint32_t palette[] = {0x6cc3f5, 0xffc94d, 0xff8a5c, 0x8fd6b4, 0xc9b6f2};
    memset(d, 0, sizeof *d);
    d->target = -1;
    if (nav.app >= g_m->apps) return;
    const item_t *it = cur();
    const entity_t *e = cur_ent();
    core_copy(d->title, sizeof d->title, title(it));
    d->kind = e->kind;
    d->color = e->kind == E_SENSOR ? palette[app()->sel % 5] : color[e->kind];
    d->stars = e->kind == E_LIGHT && (core_contains(d->title, "stern") || core_contains(e->id, "sternen"));
    snprintf(d->counter, sizeof d->counter, "%d von %d", app()->sel + 1, app()->count);
    strcpy(d->number, "–");
    if (!nav.online || !e->avail) { STATUS(nav.online ? "Nicht erreichbar" : "Keine Verbindung"); return; }
    d->active = true;
    d->engaged = nav.active;

    switch (e->kind) {
    case E_COVER:
    case E_AWNING: {
        bool aw = e->kind == E_AWNING, moving = e->has_goal || e->dir;
        int dir = e->dir ? e->dir : e->goal > e->value ? 1 : -1;
        float p = shown(e, e->value);
        d->frac = p;
        d->target = nav.want >= 0 ? nav.want : e->has_goal ? shown(e, e->goal) : p;
        number(d, nav.want >= 0 ? nav.want : p, false, "");
        d->hot = nav.want >= 0;
        if (d->hot) STATUS("Tippen zum Start");
        else if (moving) STATUS(aw ? (dir > 0 ? "Fährt ein" : "Fährt aus") : (dir > 0 ? "Fährt hoch" : "Fährt runter"));
        else if (p < 1) STATUS(aw ? "Eingefahren" : "Geschlossen");
        else if (p > 99) STATUS(aw ? "Ausgefahren" : "Offen");
        else STATUS(aw ? "Teils ausgefahren" : "Teils offen");
        break;
    }
    case E_LIGHT:
    case E_SWITCH:
        d->frac = e->on ? (e->dimmable ? e->value : 100) : 0;
        if (e->dimmable) d->target = d->frac;
        if (e->on && e->dimmable) number(d, e->value, false, ""); else strcpy(d->number, e->on ? "An" : "Aus");
        d->effects = core_has_effects();
        d->effect_on = d->effects && e->on && !is_none(e->effect);
        if (core_has_wheel()) {
            d->wheel = true;
            d->hue = e->hue;
            d->sat = e->sat;
            if (e->on) d->color = core_rgb(e->hue, e->sat);
            if (nav.coloring) { d->coloring = true; d->number[0] = 0; STATUS("Drehen für Farbe"); break; }
        }
        STATUS(e->dimmable ? (e->on ? "% Helligkeit" : "Drehen zum Dimmen") : e->on ? "Tippen für aus" : "Tippen für an");
        break;
    case E_CLIMATE:
        d->active = e->on;
        if (!isnan(e->temp)) {
            d->frac = d->target = clampf((e->temp - e->tmin) / (e->tmax - e->tmin) * 100, 0, 100);
            d->tone = clampf((e->temp - 15) * 10, 0, 100);
            number(d, e->temp, true, "°");
        }
        STATUS(!e->on ? "Aus" : !strcmp(e->text, "auto") ? "Automatik" : !strcmp(e->text, "cool") ? "Kühlen" : !strcmp(e->text, "heat") ? "Heizen" : "An");
        break;
    case E_SENSOR: sensor_dial(d, e); break;
    case E_MEDIA: {
        const music_t *m = media_music(media_index(e->id));
        d->frac = m->can_volume ? m->volume : 0;
        if (m->can_volume) number(d, m->volume, false, ""); else strcpy(d->number, m->playing ? "An" : "Aus");
        STATUS(music_any(m) ? m->title : m->playing ? "Läuft" : "Nichts läuft");
        if (music_any(m) && !m->playing) snprintf(d->status, sizeof d->status, "Pause");
        break;
    }
    case E_TRIGGER:
        strcpy(d->number, "Start");
        d->frac = e->on ? 100 : 0;
        STATUS(e->on ? "Läuft" : "Tippen zum Start");
        break;
    default:
        strcpy(d->number, e->on ? "Zu" : "Auf");
        d->frac = e->on ? 100 : 0;
        STATUS(!strcmp(e->text, "jammed") ? "Klemmt" : e->holding || strstr(e->text, "ing") ? "Bewegt sich" : e->on ? "Verriegelt" : "Entriegelt");
    }
    /* Hinweise zum Bedienen gelten erst nach dem Aktivieren */
    if (!nav.active && (!strncmp(d->status, "Tippen", 6) || !strncmp(d->status, "Drehen", 6))) STATUS("Tippen zum Bedienen");
    if (nav.hint) { STATUS(nav.hint); d->hot = true; }
    if (nav.armed) { STATUS("Nochmal tippen"); d->hot = true; }
}
