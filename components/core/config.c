/* Übersetzt ein Home-Assistant-Dashboard in Apps und Geräte.
 * Ansicht = App, Karte mit Entität = Gerät. Unbekannte Karten werden übersprungen. */
#include "cJSON.h"
#include "model.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

void core_copy(char *dst, size_t size, const char *src) {
    size_t n = strlen(src);
    if (n >= size) for (n = size - 1; n && ((unsigned char)src[n] & 0xC0) == 0x80;) n--;
    memcpy(dst, src, n);
    dst[n] = 0;
}
bool core_contains(const char *t, const char *w) {
    size_t n = strlen(w);
    for (; *t; t++) if (!strncasecmp(t, w, n)) return true;
    return false;
}

static const char *str(const cJSON *o, const char *k) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsString(v) ? v->valuestring : NULL;
}

/* Wie in Home Assistant geprüft: Eine einzige ungültige ID ließe das ganze Abo scheitern. */
static bool valid_id(const char *id) {
    const char *dot = strchr(id, '.');
    size_t n = strlen(id);
    return dot && dot != id && dot[1] && !strchr(dot + 1, '.') && n < sizeof ((entity_t *)0)->id && !strstr(id, "__") &&
           strspn(id, "abcdefghijklmnopqrstuvwxyz0123456789_.") == n && id[0] != '_' && dot[-1] != '_' && dot[1] != '_' && id[n - 1] != '_';
}

static bool kind_of(const char *id, kind_t *k) {
    static const struct { const char *domain; kind_t kind; } map[] = {
        {"cover.", E_COVER}, {"light.", E_LIGHT}, {"switch.", E_SWITCH}, {"input_boolean.", E_SWITCH}, {"fan.", E_SWITCH},
        {"climate.", E_CLIMATE}, {"sensor.", E_SENSOR}, {"binary_sensor.", E_SENSOR}, {"script.", E_TRIGGER},
        {"scene.", E_TRIGGER}, {"button.", E_TRIGGER}, {"input_button.", E_TRIGGER}, {"lock.", E_LOCK},
        {"media_player.", E_MEDIA},
    };
    for (size_t i = 0; i < sizeof map / sizeof *map; i++)
        if (!strncmp(id, map[i].domain, strlen(map[i].domain))) { *k = map[i].kind; return true; }
    return false;
}

/* Tore und Zäune hängen oft an einfachen Schaltern, die sich nicht von einer Lampe unterscheiden lassen. */
static bool risky_name(const char *id) {
    static const char *const words[] = {"tor", "garagentor", "hoftor", "gate", "door", "tuer", "haustuer", "zaun", "elektrozaun", "fence", "lock", "schloss"};
    char b[96];
    core_copy(b, sizeof b, id);
    char *save;
    for (char *t = strtok_r(b, "._", &save); t; t = strtok_r(NULL, "._", &save))
        for (size_t i = 0; i < sizeof words / sizeof *words; i++) if (!strcmp(t, words[i])) return true;
    return false;
}

static void add(model_t *m, const char *id, const char *name, bool confirm) {
    kind_t k;
    if (!valid_id(id) || !kind_of(id, &k) || m->items >= MAX_ITEMS) return;
    app_t *a = &m->app[m->apps];
    int e = 0;
    while (e < m->ents && strcmp(m->ent[e].id, id)) e++;
    entity_t *x = &m->ent[e];
    if (e == m->ents) {
        m->ents++;
        strcpy(x->id, id);
        x->kind = k;
        x->tmin = 7; x->tmax = 35; x->tstep = 0.5f;
        x->temp = NAN;
        x->risky = k == E_LOCK || (k == E_SWITCH && risky_name(id));
    }
    for (int i = a->first; i < m->items; i++) if (m->item[i].ent == e) return;    /* in dieser Ansicht schon da */
    item_t *it = &m->item[m->items++];
    it->ent = e;
    it->confirm = confirm;
    if (name && name[0]) {
        core_copy(it->name, sizeof it->name, name);
        size_t n = strlen(it->name);
        if (n > 1 && it->name[n - 1] == '!') {      /* "Hoftor!" verlangt eine Bestätigung */
            it->confirm = true;
            while (n && (it->name[n - 1] == '!' || it->name[n - 1] == ' ')) it->name[--n] = 0;
        }
    }
    if (k == E_COVER && (core_contains(id, "markise") || core_contains(id, "awning") || core_contains(it->name, "markise"))) {
        x->named_awning = true;
        x->kind = E_AWNING;
    }
    a->count++;
}

static bool has_confirmation(const cJSON *card) {
    const cJSON *c = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(card, "tap_action"), "confirmation");
    return c && !cJSON_IsFalse(c) && !cJSON_IsNull(c);
}

static void walk(model_t *m, const cJSON *card, int depth) {
    if (depth > 8) return;
    if (cJSON_IsString(card)) { add(m, card->valuestring, NULL, false); return; }
    if (!cJSON_IsObject(card)) return;
    const char *id = str(card, "entity");
    if (id) add(m, id, str(card, "name"), has_confirmation(card));
    static const char *const nested[] = {"sections", "cards", "entities"};
    const cJSON *c;
    for (int i = 0; i < 3; i++) cJSON_ArrayForEach(c, cJSON_GetObjectItemCaseSensitive(card, nested[i])) walk(m, c, depth + 1);
    walk(m, cJSON_GetObjectItemCaseSensitive(card, "card"), depth + 1);
}

/* Der Knopf kann keine MDI-Symbole zeichnen und sucht deshalb das passendste eigene. */
static bool symbol_for(const char *text, symbol_t *s) {
    static const struct { const char *word; symbol_t s; } map[] = {
        {"music", SYM_MUSIC}, {"musik", SYM_MUSIC}, {"speaker", SYM_MUSIC}, {"radio-tower", SYM_HOME}, {"mdi:radio", SYM_MUSIC}, {"playlist", SYM_MUSIC},
        {"automation", SYM_HOME}, {"thermo", SYM_CLIMATE}, {"garage", SYM_CAR}, {"mdi:car", SYM_CAR}, {"auto", SYM_CAR},
        {"awning", SYM_AWNING}, {"markise", SYM_AWNING}, {"storefront", SYM_AWNING},
        {"shutter", SYM_COVERS}, {"blind", SYM_COVERS}, {"curtain", SYM_COVERS}, {"window", SYM_COVERS}, {"rollo", SYM_COVERS}, {"rollläden", SYM_COVERS}, {"jalousie", SYM_COVERS},
        {"lightning", SYM_ENERGY}, {"flash", SYM_ENERGY}, {"solar", SYM_ENERGY}, {"energ", SYM_ENERGY}, {"strom", SYM_ENERGY}, {"battery", SYM_ENERGY}, {"meter", SYM_ENERGY}, {"chart", SYM_ENERGY}, {"plug", SYM_ENERGY},
        {"heiz", SYM_CLIMATE}, {"klima", SYM_CLIMATE}, {"radiator", SYM_CLIMATE}, {"heat", SYM_CLIMATE}, {"snowflake", SYM_CLIMATE},
        {"light", SYM_LIGHT}, {"licht", SYM_LIGHT}, {"lamp", SYM_LIGHT}, {"bulb", SYM_LIGHT},
        {"lock", SYM_LOCK}, {"shield", SYM_LOCK}, {"gate", SYM_LOCK}, {"schloss", SYM_LOCK},
        {"sofa", SYM_SOFA}, {"television", SYM_SOFA}, {"wohn", SYM_SOFA}, {"bed", SYM_BED}, {"schlaf", SYM_BED},
        {"leaf", SYM_LEAF}, {"flower", SYM_LEAF}, {"tree", SYM_LEAF}, {"grass", SYM_LEAF}, {"garten", SYM_LEAF}, {"terrasse", SYM_LEAF}, {"garden", SYM_LEAF},
        {"palette", SYM_PLAY}, {"script", SYM_PLAY}, {"play", SYM_PLAY}, {"szene", SYM_PLAY}, {"power", SYM_POWER}, {"toggle", SYM_POWER}, {"schalter", SYM_POWER},
        {"home", SYM_HOME}, {"haus", SYM_HOME},
    };
    if (text) for (size_t i = 0; i < sizeof map / sizeof *map; i++) if (core_contains(text, map[i].word)) { *s = map[i].s; return true; }
    return false;
}

static symbol_t majority(const model_t *m, const app_t *a) {
    static const symbol_t by_kind[E_KINDS] = {SYM_COVERS, SYM_AWNING, SYM_LIGHT, SYM_POWER, SYM_CLIMATE, SYM_ENERGY, SYM_PLAY, SYM_LOCK, SYM_MUSIC};
    int n[E_KINDS] = {0}, best = 0;
    for (int i = 0; i < a->count; i++) n[m->ent[m->item[a->first + i].ent].kind]++;
    for (int k = 1; k < E_KINDS; k++) if (n[k] > n[best]) best = k;
    return n[best] == a->count ? by_kind[best] : SYM_HOME;
}

int core_load_dashboard(const cJSON *config) {
    model_t *m = calloc(1, sizeof *m);
    if (!m) return 0;
    const cJSON *v;
    int number = 0;
    cJSON_ArrayForEach(v, cJSON_GetObjectItemCaseSensitive(config, "views")) {
        number++;
        if (m->apps >= MAX_APPS) break;
        app_t *a = &m->app[m->apps];
        *a = (app_t){.first = m->items};
        walk(m, v, 0);
        if (!a->count) continue;
        const char *title = str(v, "title"), *path = str(v, "path"), *icon = str(v, "icon");
        if (title && title[0]) core_copy(a->name, sizeof a->name, title);
        else if (path && path[0]) core_copy(a->name, sizeof a->name, path);
        else snprintf(a->name, sizeof a->name, "Ansicht %d", number);
        if (!symbol_for(icon, &a->symbol) && !symbol_for(title, &a->symbol)) a->symbol = majority(m, a);
        m->apps++;
    }
    int n = m->items;
    if (!n) { free(m); return 0; }
    model_t *old = g_m;
    /* Bekannte Zustände mitnehmen, damit nach einer Änderung nichts flackert */
    for (int i = 0; i < m->ents; i++) for (int k = 0; k < old->ents; k++) if (!strcmp(m->ent[i].id, old->ent[k].id)) {
        bool awning = m->ent[i].named_awning, risky = m->ent[i].risky;
        m->ent[i] = old->ent[k];
        m->ent[i].named_awning = awning;
        m->ent[i].risky |= risky;
        if (awning) m->ent[i].kind = E_AWNING;
    }
    g_m = m;
    core_model_changed(old);
    free(old);
    return n;
}

char *core_dump_dashboard(void) {
    cJSON *o = cJSON_CreateObject(), *views = cJSON_AddArrayToObject(o, "views");
    for (int i = 0; i < g_m->apps; i++) {
        const app_t *a = &g_m->app[i];
        static const char *const icon[SYM_COUNT] = {"shutter", "light", "awning", "thermo", "flash", "power", "play", "lock", "home", "sofa", "bed", "leaf", "garage", "music"};
        cJSON *v = cJSON_CreateObject();
        cJSON_AddItemToArray(views, v);
        cJSON_AddStringToObject(v, "title", a->name);
        cJSON_AddStringToObject(v, "icon", icon[a->symbol]);
        cJSON *cards = cJSON_AddArrayToObject(v, "cards");
        for (int k = 0; k < a->count; k++) {
            const item_t *it = &g_m->item[a->first + k];
            const entity_t *e = &g_m->ent[it->ent];
            const char *name = it->name[0] ? it->name : e->friendly;
            char b[52];
            snprintf(b, sizeof b, "%s%s", name[0] ? name : it->confirm ? e->id : "", it->confirm ? "!" : "");
            cJSON *c = cJSON_CreateObject();
            cJSON_AddItemToArray(cards, c);
            cJSON_AddStringToObject(c, "entity", e->id);
            if (b[0]) cJSON_AddStringToObject(c, "name", b);
        }
    }
    char *s = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    return s;
}
