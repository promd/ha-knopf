/* Player aus Home Assistant, Mediathek und Warteschlange von Music Assistant, dazu die Bilder.
 * Alles nur mit core_lock benutzen. */
#pragma once
#include "core.h"
#include "music.h"
struct cJSON;
#define MAX_MEDIA 16
#define CELL 144                /* Kantenlänge der Cover in der Mediathek */

/* ---------- Player ---------- */
typedef struct {
    char id[96], art[400], title[128];
    music_t m;
    bool mass, own;             /* gehört zu Music Assistant; ist dieser Knopf */
    double pos, pos_at;         /* Sekunden, Zeit des Servers */
    bool holding;
    uint8_t rx_volume;
    uint32_t hold_ms, sent_ms;
    char loaded[400];           /* dieses Bild steckt in m.cover */
} media_t;
int media_index(const char *id);                    /* legt den Player bei Bedarf an; -1 = kein Platz */
media_t *media_at(int i);
void media_report(int i, const struct cJSON *attributes, const char *state);
void media_removed(int i, const char *attribute);
void media_tick(uint32_t now);
void media_offline(void);
bool media_command(command_t *c, uint32_t now);
/* Der gerade geöffnete Player; source -1 = dieser Knopf */
music_t *media_music(int source);
bool media_is_own(int source);
const char *media_target(int source);               /* Entität für Music Assistant, NULL = keine Mediathek */
const char *media_why(int source);                  /* NULL = Mediathek verfügbar, sonst der Grund */

/* ---------- Mediathek ---------- */
typedef enum { LIB_PLAYLISTS, LIB_ALBUMS, LIB_RADIO, LIB_RECENT, LIB_KINDS, LIB_ROOT = LIB_KINDS } lib_kind_t;
typedef enum { LIB_LOADING, LIB_READY, LIB_FAILED } lib_state_t;
typedef struct { char name[72], by[56], uri[160], image[256], type[12]; bool no_cover; } lib_item_t;
extern const char *const lib_name[LIB_KINDS];
void lib_open(lib_kind_t k);                        /* lädt die Liste, wenn sie noch nicht da ist */
lib_kind_t lib_kind(void);
lib_state_t lib_state(void);
int lib_count(void);
const lib_item_t *lib_item(int i);
void lib_look(int sel);                             /* sichtbare Stelle: lädt weitere Einträge und Cover nach */
const uint16_t *lib_cover(int i);                   /* CELL x CELL oder NULL */
uint32_t lib_revision(void);                        /* ändert sich mit Einträgen und Covern */
void lib_play(int i, const char *target);

void queue_open(const char *target);
lib_state_t queue_state(void);
int queue_count(void);                              /* der erste Eintrag läuft gerade */
const char *queue_title(int i);

/* ---------- für ha_proto.c ---------- */
typedef enum { RQ_NONE, RQ_LIBRARY, RQ_QUEUE, RQ_PLAY } request_t;
typedef struct { request_t kind; lib_kind_t lib; int offset, limit; char target[96], entry[64], uri[160], type[12]; } ask_t;
extern const char *const mass_template;             /* damit findet sich alles Nötige in Home Assistant */
void mass_info(const struct cJSON *result, uint32_t now);   /* Ergebnis der Vorlage */
void mass_reset(void);                              /* neue Verbindung */
bool mass_next(ask_t *a);                           /* was ist als Nächstes zu fragen? */
void mass_result(const ask_t *a, const struct cJSON *result, bool ok);

/* ---------- Bilder: eine Aufgabe außerhalb lädt und entpackt ---------- */
typedef struct { char url[400]; int size, slot; uint32_t gen; } art_t;
bool art_next(art_t *a);
void art_done(const art_t *a, uint16_t *px);        /* px mit malloc angelegt, wird übernommen; NULL = ging nicht */
