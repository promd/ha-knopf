/* Zustand und Bedienlogik des Knopfs. Reines C ohne ESP-IDF, läuft auch im Simulator.
 * Apps und Geräte kommen aus einem Home-Assistant-Dashboard (siehe config.c), nicht aus der Firmware.
 * Alle Funktionen setzen voraus, dass der Aufrufer die Sperre hält (core_lock/core_unlock). */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define MAX_APPS 12
#define MAX_ITEMS 160
#define MAX_DASH 16
#define MAX_FX 256             /* Effekte je Licht */
#define FX_NAME 48

typedef enum { VIEW_MENU, VIEW_DIAL, VIEW_LIST, VIEW_SETTINGS, VIEW_DASH, VIEW_FX, VIEW_NOW, VIEW_SPECTRUM, VIEW_LIB, VIEW_QUEUE } view_t;
/* Geräteart, bestimmt Darstellung und Bedienung */
typedef enum { E_COVER, E_AWNING, E_LIGHT, E_SWITCH, E_CLIMATE, E_SENSOR, E_TRIGGER, E_LOCK, E_MEDIA, E_KINDS } kind_t;
typedef enum { SYM_COVERS, SYM_LIGHT, SYM_AWNING, SYM_CLIMATE, SYM_ENERGY, SYM_POWER, SYM_PLAY, SYM_LOCK,
               SYM_HOME, SYM_SOFA, SYM_BED, SYM_LEAF, SYM_CAR, SYM_MUSIC, SYM_GEAR, SYM_COUNT } symbol_t;
/* Rückmeldung für die Vibration */
typedef enum { FB_NONE, FB_TICK, FB_LIMIT, FB_OK, FB_ERROR } feedback_t;

/* Ein Gerät. Mehrere Karten mit derselben Entität teilen es sich. */
typedef struct {
    char id[96], friendly[48], unit[12], text[24];
    kind_t kind;
    bool named_awning;      /* ID oder Kartenname enthält "Markise" */
    bool no_stop, no_position, dimmable, colored, risky;
    /* gemeldeter Zustand */
    bool avail, on;
    float value;            /* Position, Helligkeit in % oder Messwert */
    float hue, sat;         /* Farbe: 0..360 und 0..100 */
    float temp, tmin, tmax, tstep;
    int8_t dir;             /* +1 öffnet, -1 schließt, 0 steht */
    /* laufende Fahrt */
    bool has_goal, seen_moving;
    float goal;
    uint32_t goal_ms;
    /* ausstehende Befehle */
    bool want_value, want_switch, want_stop, want_color, want_effect, off_after, sent_any;
    uint32_t sent_ms;
    /* kurz nach eigener Bedienung gemeldete Werte zurückhalten */
    bool holding, rx_on;
    float rx_value, rx_temp, rx_hue, rx_sat;
    char effect[FX_NAME], rx_effect[FX_NAME];   /* "" = kein Effekt oder unbekannt */
    uint32_t hold_ms;
} entity_t;

typedef struct { char name[48]; uint8_t ent; bool confirm; } item_t;
typedef struct { char name[40]; symbol_t symbol; uint8_t first, count, sel; } app_t;
typedef struct { char path[64], title[48]; } dash_t;

typedef struct {
    view_t view;
    uint8_t app;            /* nach den Apps folgen Musik (nur mit Player) und Einstellungen */
    int8_t source;          /* Player der Musikansicht: -1 = dieser Knopf, sonst siehe media.h */
    uint16_t sel;           /* Auswahl in Listen */
    float want;             /* gewählte, noch nicht gestartete Position; <0 = keine */
    uint32_t want_ms;
    uint32_t armed_ms;      /* wartet auf die Bestätigung */
    bool armed;
    bool active;            /* Karte angetippt: der Ring stellt ein, sonst blättert er */
    uint32_t active_ms;
    bool coloring;          /* der Ring ändert gerade die Farbe */
    uint32_t color_ms;
    const char *hint;
    uint32_t hint_ms;
    bool online;
    uint32_t revision;      /* zählt mit jeder neuen Konfiguration hoch */
} nav_t;

/* Alles, was die Dial-Ansicht zeichnen muss */
typedef struct {
    char title[48], status[40], number[12], counter[12];
    kind_t kind;
    float frac;             /* 0..100, gefüllter Ring */
    float target;           /* 0..100, Marker; <0 = kein Marker */
    float tone;             /* 0..100, Farbton für Klima */
    bool hot, stars, active, engaged;   /* engaged: Karte ist zum Bedienen aktiviert */
    bool wheel, coloring;   /* Farbrad zeigen; Ring ändert die Farbe */
    float hue, sat;
    bool effects, effect_on; /* Effekt-Taste zeigen; ein Effekt läuft */
    uint32_t color;
} dial_t;

typedef struct {
    char domain[24], entity[96];
    const char *service, *key;
    float value;
    bool integer, fine, has_color;
    char effect[FX_NAME];   /* "" = nicht setzen */
    float hue, sat;
    int index;
} command_t;

/* Gemeldete Änderung; NULL, NAN und -1 heißen: nicht enthalten */
typedef struct {
    const char *state, *friendly, *unit, *device_class, *effect;
    const char *const *effects;     /* Namen aller Effekte */
    int effect_count;
    float position, brightness, temp, tmin, tmax, tstep, hue, sat;
    int features, dimmable, colored;
} report_t;
#define REPORT_NONE {.position = NAN, .brightness = NAN, .temp = NAN, .tmin = NAN, .tmax = NAN, .tstep = NAN, .hue = NAN, .sat = NAN, .features = -1, .dimmable = -1, .colored = -1}

typedef enum { ACT_NONE, ACT_LIST_DASHBOARDS, ACT_USE_DASHBOARD, ACT_WIFI_SETUP, ACT_SAVE_RECENT, ACT_PLAYER, ACT_UPDATE, ACT_BOOST, ACT_ROTATE } action_t;

void core_init(void);
void core_tick(uint32_t now);
const nav_t *core_nav(void);
int core_app_count(void);
int core_menu_count(void);                     /* Apps, Musik und Einstellungen */
bool core_menu_music(int i);                   /* ist dieser Menüpunkt die Musik? */
const app_t *core_app(int i);
/* Zeilen der aktuellen Liste (Geräte, Einstellungen oder Dashboards) */
int core_list_count(void);
const char *core_list_name(int i);
const char *core_app_title(void);              /* Name der gewählten Karte */
const char *core_list_head(void);              /* Überschrift, "" = keine */
void core_dial(dial_t *out);

feedback_t core_turn(int steps, uint32_t now);
feedback_t core_tap(uint32_t now);
feedback_t core_swipe(int dir);
feedback_t core_music_tap(int part);           /* 0 = Wiedergabe oder Pause, -1 und 1 = Titel zurück und weiter */
bool core_in_music(void);
int core_music_pages(int *at);                 /* so viele Seiten hat die Musik gerade, at = aktuelle */
void core_open_queue(uint32_t now);
/* Farbrad: gibt es eins, und wurde dort gerade eine Farbe gewählt? */
bool core_has_wheel(void);
feedback_t core_pick(float hue, float sat, uint32_t now);
uint32_t core_rgb(float hue, float sat);
void core_open_list(void);
void core_open_menu(void);
/* Effekte des aktuellen Lichts: Drehen zeigt sie nach kurzer Pause, Tippen übernimmt, Wischen nach rechts verwirft */
bool core_has_effects(void);
void core_open_effects(uint32_t now);
/* Zuletzt benutzte Effekte, durch Zeilenumbruch getrennt */
void core_get_recent(char *out, size_t size);
void core_set_recent(const char *text);
/* Einmal abholen, was außerhalb der Bedienlogik zu tun ist; path nur bei ACT_USE_DASHBOARD */
action_t core_take_action(char *path, size_t size);

int core_entity_count(void);
entity_t *core_entity(int i);
int core_find(const char *id);
void core_set_online(bool online);
void core_set_player(bool on, int boost_db);                  /* nur für die Beschriftung in den Einstellungen */
void core_set_rotation(int quarters);           /* Drehung der Anzeige in Vierteln im Uhrzeigersinn */
int core_rotation(void);
void core_report(int i, const report_t *r);
bool core_next_command(command_t *cmd, uint32_t now);
void core_command_failed(int i, uint32_t now);

/* ---------- Konfiguration (config.c) ---------- */
struct cJSON;
/* Übernimmt ein Dashboard. Rückgabe: Anzahl der Geräte; bei 0 bleibt die alte Konfiguration stehen. */
int core_load_dashboard(const struct cJSON *config);
/* Verdichtete Fassung im selben Format zum Speichern auf dem Gerät, mit malloc angelegt */
char *core_dump_dashboard(void);
void core_set_dashboards(const dash_t *list, int n);   /* n < 0: wird geladen */
void core_choose_dashboard(const char *why);           /* öffnet die Auswahl, why = Hinweis oder NULL */

/* Von der Plattform bereitgestellt */
void core_lock(void);
void core_unlock(void);
