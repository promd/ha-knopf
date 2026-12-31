#include "ha_proto.h"
#include "cJSON.h"
#include "media.h"
#include "model.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Laufende Nummer -> Gerät, um Fehlermeldungen zuzuordnen */
#define SLOTS 32
static struct { int id, ent; } sent[SLOTS];
static int next_id, states_id, list_id, config_id, watch_id, info_id;
static struct { int id; ask_t what; } asked[4];
static bool want_auth, want_watch, want_list, want_config, want_unsub, want_states, want_info, authed, chosen;
static char token[320], path[64];

void ha_reset(const char *t) {
    core_lock();
    snprintf(token, sizeof token, "%s", t);
    next_id = 1;
    states_id = list_id = config_id = watch_id = info_id = 0;
    want_auth = want_watch = want_list = want_config = want_unsub = want_states = want_info = authed = false;
    memset(sent, 0, sizeof sent);
    memset(asked, 0, sizeof asked);
    mass_reset();
    core_unlock();
}
void ha_use_dashboard(const char *p, bool user_choice) {
    core_lock();
    snprintf(path, sizeof path, "%s", p);
    chosen = user_choice;
    want_config = path[0] != 0;
    core_unlock();
}
void ha_list_dashboards(void) { core_lock(); want_list = true; core_unlock(); }

void ha_dashboard(char *p, size_t size) { core_lock(); core_copy(p, size, path); core_unlock(); }

static const cJSON *get(const cJSON *o, const char *k) { return cJSON_GetObjectItemCaseSensitive(o, k); }
static const char *str(const cJSON *o, const char *k) { const cJSON *v = get(o, k); return cJSON_IsString(v) ? v->valuestring : NULL; }
static float num(const cJSON *o, const char *k) { const cJSON *v = get(o, k); return cJSON_IsNumber(v) ? (float)v->valuedouble : NAN; }

static void apply(const char *id, const cJSON *s) {
    int i = core_find(id);
    if (i < 0) return;
    const cJSON *a = get(s, "a"), *f = get(a, "supported_features"), *modes = get(a, "supported_color_modes"), *hs = get(a, "hs_color"), *m;
    report_t r = REPORT_NONE;
    r.state = str(s, "s");
    r.friendly = str(a, "friendly_name");
    r.unit = str(a, "unit_of_measurement");
    r.device_class = str(a, "device_class");
    r.position = num(a, "current_position");
    r.brightness = num(a, "brightness");
    r.temp = num(a, "temperature");
    r.tmin = num(a, "min_temp");
    r.tmax = num(a, "max_temp");
    r.tstep = num(a, "target_temp_step");
    if (cJSON_IsNumber(f)) r.features = f->valueint;
    if (cJSON_IsArray(modes)) {
        r.dimmable = r.colored = 0;
        cJSON_ArrayForEach(m, modes) if (cJSON_IsString(m)) {
            const char *n = m->valuestring;
            if (strcmp(n, "onoff")) r.dimmable = 1;
            if (!strcmp(n, "hs") || !strcmp(n, "xy") || !strncmp(n, "rgb", 3)) r.colored = 1;    /* auch rgbw, rgbww */
        }
    }
    const cJSON *fx = get(a, "effect"), *all = get(a, "effect_list");
    static const char *names[MAX_FX];
    if (fx) r.effect = cJSON_IsString(fx) ? fx->valuestring : "";
    if (cJSON_IsArray(all)) {
        r.effects = names;
        cJSON_ArrayForEach(m, all) if (cJSON_IsString(m) && r.effect_count < MAX_FX) names[r.effect_count++] = m->valuestring;
    }
    if (cJSON_GetArraySize(hs) == 2 && cJSON_IsNumber(hs->child) && cJSON_IsNumber(hs->child->next)) {
        r.hue = hs->child->valuedouble;
        r.sat = hs->child->next->valuedouble;
    }
    core_report(i, &r);
    if (core_entity(i)->kind == E_MEDIA) media_report(media_index(id), a, r.state);
}

static void states(const cJSON *ev) {
    const cJSON *e;
    cJSON_ArrayForEach(e, get(ev, "a")) apply(e->string, e);
    cJSON_ArrayForEach(e, get(ev, "c")) {
        /* Weggefallene Angaben zuerst, damit ein Titel ohne Künstler nicht den alten behält */
        const cJSON *gone;
        int i = core_find(e->string);
        if (i >= 0 && core_entity(i)->kind == E_MEDIA)
            cJSON_ArrayForEach(gone, get(get(e, "-"), "a")) if (cJSON_IsString(gone)) media_removed(media_index(e->string), gone->valuestring);
        if (get(e, "+")) apply(e->string, get(e, "+"));
    }
    cJSON_ArrayForEach(e, get(ev, "r")) if (cJSON_IsString(e)) {
        report_t gone = REPORT_NONE;
        gone.state = "unavailable";
        core_report(core_find(e->valuestring), &gone);
    }
}

static void dashboards(const cJSON *list) {
    dash_t d[MAX_DASH];
    int n = 0;
    const cJSON *e;
    cJSON_ArrayForEach(e, list) {
        const char *p = str(e, "url_path"), *t = str(e, "title");
        if (!p || !p[0] || strlen(p) >= sizeof d->path || !strcmp(p, "lovelace") || cJSON_IsTrue(get(e, "require_admin")) || n >= MAX_DASH - 1) continue;
        strcpy(d[n].path, p);
        core_copy(d[n++].title, sizeof d->title, t && t[0] ? t : p);
    }
    strcpy(d[n].path, "lovelace");
    strcpy(d[n++].title, "Übersicht");
    core_set_dashboards(d, n);
}

static ha_result_t config(const cJSON *result, bool ok) {
    int n = ok ? core_load_dashboard(result) : 0;
    if (n) {
        memset(sent, 0, sizeof sent);
        want_unsub = states_id != 0;
        want_states = true;
        chosen = false;
        return HA_CONFIG;
    }
    /* Ein schon genutztes Dashboard nicht wegen einer Störung verlieren, etwa während Home Assistant startet */
    if (!chosen && core_app_count()) return HA_NOTHING;
    chosen = false;
    path[0] = 0;
    core_choose_dashboard(!ok || get(result, "strategy") ? "Leer oder automatisch erzeugt" : "Keine passenden Karten");
    return HA_NOTHING;
}

static ha_result_t result(int id, const cJSON *m, uint32_t now) {
    bool ok = cJSON_IsTrue(get(m, "success"));
    if (id == config_id) { config_id = 0; return config(get(m, "result"), ok); }
    if (id == list_id) { list_id = 0; dashboards(ok ? get(m, "result") : NULL); return HA_NOTHING; }
    for (int k = 0; k < 4; k++) if (id && asked[k].id == id) { asked[k].id = 0; mass_result(&asked[k].what, get(m, "result"), ok); return HA_NOTHING; }
    if (!ok) for (int k = 0; k < SLOTS; k++) if (id && sent[k].id == id) core_command_failed(sent[k].ent, now);
    return HA_NOTHING;
}

ha_result_t ha_handle(const char *json, size_t len, uint32_t now) {
    cJSON *m = cJSON_ParseWithLength(json, len);
    if (!m) return HA_NOTHING;
    ha_result_t r = HA_NOTHING;
    const char *type = str(m, "type");
    const cJSON *idn = get(m, "id");
    int id = cJSON_IsNumber(idn) ? idn->valueint : 0;
    core_lock();
    if (!type) ;
    else if (!strcmp(type, "auth_required")) want_auth = true;
    else if (!strcmp(type, "auth_invalid")) r = HA_DENIED;
    else if (!strcmp(type, "auth_ok")) {
        authed = want_watch = want_info = true;
        want_config = path[0] != 0;
        want_states = core_entity_count() > 0;      /* gespeicherte Konfiguration sofort nutzen */
        core_set_online(true);
        if (!path[0]) core_choose_dashboard(NULL);
        r = HA_READY;
    } else if (!strcmp(type, "event") && id && id == states_id) states(get(m, "event"));
    else if (!strcmp(type, "event") && id && id == info_id) mass_info(get(get(m, "event"), "result"), now);
    else if (!strcmp(type, "event") && id && id == watch_id) {
        const char *p = str(get(get(m, "event"), "data"), "url_path");
        if (path[0] && !strcmp(p ? p : "lovelace", path)) want_config = true;
    } else if (!strcmp(type, "result")) r = result(id, m, now);
    core_unlock();
    cJSON_Delete(m);
    return r;
}

static cJSON *message(const char *type, int *id) {
    cJSON *o = cJSON_CreateObject();
    *id = next_id++;
    cJSON_AddNumberToObject(o, "id", *id);
    cJSON_AddStringToObject(o, "type", type);
    return o;
}

/* Mediathek und Warteschlange sind Dienste, die eine Antwort liefern */
static cJSON *ask(int k) {
    static const char *const kind[LIB_KINDS] = {"playlist", "album", "radio", "album"};
    const ask_t *a = &asked[k].what;
    cJSON *o = message("call_service", &asked[k].id), *d;
    cJSON_AddStringToObject(o, "domain", "music_assistant");
    cJSON_AddStringToObject(o, "service", a->kind == RQ_PLAY ? "play_media" : a->kind == RQ_QUEUE ? "get_queue" : "get_library");
    if (a->kind != RQ_PLAY) cJSON_AddTrueToObject(o, "return_response");
    if (a->target[0]) cJSON_AddStringToObject(cJSON_AddObjectToObject(o, "target"), "entity_id", a->target);
    d = cJSON_AddObjectToObject(o, "service_data");
    if (a->kind == RQ_PLAY) {
        cJSON_AddStringToObject(d, "media_id", a->uri);
        cJSON_AddStringToObject(d, "media_type", a->type);
        cJSON_AddStringToObject(d, "enqueue", "replace");
    } else {
        if (a->kind == RQ_LIBRARY) {
            cJSON_AddStringToObject(d, "config_entry_id", a->entry);
            cJSON_AddStringToObject(d, "media_type", kind[a->lib]);
            cJSON_AddStringToObject(d, "order_by", a->lib == LIB_RECENT ? "last_played_desc" : "sort_name");
        }
        if (a->limit) { cJSON_AddNumberToObject(d, "limit", a->limit); cJSON_AddNumberToObject(d, "offset", a->offset); }
    }
    return o;
}

static cJSON *next(uint32_t now) {
    cJSON *o;
    int id;
    if (want_auth) {
        want_auth = false;
        o = cJSON_CreateObject();
        cJSON_AddStringToObject(o, "type", "auth");
        cJSON_AddStringToObject(o, "access_token", token);
        return o;
    }
    if (!authed) return NULL;
    if (want_watch) {
        want_watch = false;
        o = message("subscribe_events", &watch_id);
        cJSON_AddStringToObject(o, "event_type", "lovelace_updated");
        return o;
    }
    if (want_unsub) {
        want_unsub = false;
        o = message("unsubscribe_events", &id);
        cJSON_AddNumberToObject(o, "subscription", states_id);
        states_id = 0;
        return o;
    }
    if (want_states) {
        want_states = false;
        o = message("subscribe_entities", &states_id);
        cJSON *a = cJSON_AddArrayToObject(o, "entity_ids");
        for (int i = 0; i < core_entity_count(); i++) cJSON_AddItemToArray(a, cJSON_CreateString(core_entity(i)->id));
        return o;
    }
    if (want_list) { want_list = false; return message("lovelace/dashboards/list", &list_id); }
    if (want_config && !config_id) {
        want_config = false;
        o = message("lovelace/config", &config_id);
        if (strcmp(path, "lovelace")) cJSON_AddStringToObject(o, "url_path", path);
        return o;
    }
    if (want_info) {
        want_info = false;
        o = message("render_template", &info_id);
        cJSON_AddStringToObject(o, "template", mass_template);
        return o;
    }
    for (int k = 0; k < 4; k++) if (!asked[k].id) {
        if (mass_next(&asked[k].what)) return ask(k);
        break;
    }
    command_t c;
    if (!media_command(&c, now) && !core_next_command(&c, now)) return NULL;
    o = message("call_service", &id);
    sent[id % SLOTS].id = id;
    sent[id % SLOTS].ent = c.index;
    cJSON_AddStringToObject(o, "domain", c.domain);
    cJSON_AddStringToObject(o, "service", c.service);
    cJSON_AddStringToObject(cJSON_AddObjectToObject(o, "target"), "entity_id", c.entity);
    cJSON *data = c.key || c.has_color || c.effect[0] ? cJSON_AddObjectToObject(o, "service_data") : NULL;
    if (c.key) cJSON_AddNumberToObject(data, c.key, c.fine ? round(c.value * 1000) / 1000 : c.integer ? round(c.value) : round(c.value * 10) / 10);
    if (c.effect[0]) cJSON_AddStringToObject(data, "effect", c.effect);
    if (c.has_color) {
        cJSON *hs = cJSON_AddArrayToObject(data, "hs_color");
        cJSON_AddItemToArray(hs, cJSON_CreateNumber(round(c.hue)));
        cJSON_AddItemToArray(hs, cJSON_CreateNumber(round(c.sat)));
    }
    return o;
}

char *ha_next_message(uint32_t now) {
    core_lock();
    cJSON *o = next(now);
    core_unlock();
    char *s = o ? cJSON_PrintUnformatted(o) : NULL;
    cJSON_Delete(o);
    return s;
}
