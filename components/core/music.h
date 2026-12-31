/* Was gerade läuft, je Player eine music_t. Den Player im Knopf selbst füllt components/player, die anderen
 * kommen als media_player aus Home Assistant (media.c). Reines C, läuft auch im Simulator.
 * Alles außer band nur mit core_lock lesen und schreiben. */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define COVER 360               /* Kantenlänge in Bildpunkten */
#define BANDS 40
#define VOLUME_MS 1500          /* so lange bleibt die Lautstärke nach dem Drehen groß stehen */

typedef enum { MC_NONE, MC_PLAY, MC_PAUSE, MC_NEXT, MC_PREVIOUS, MC_VOLUME } music_cmd_t;
typedef struct {
    bool on;                    /* nur eigener Player: eingeschaltet */
    bool linked;                /* erreichbar */
    bool playing, can_play, can_skip, can_volume;
    char title[128], artist[128];
    uint32_t pos, len;          /* ms, len 0 = unbekannt, zum Beispiel beim Radio */
    uint8_t volume;
    bool volume_shown;
    uint32_t volume_ms;
    const uint16_t *cover;      /* COVER x COVER, RGB565 mit vertauschten Bytes; NULL = keins */
    uint32_t cover_rev;
    uint32_t light, dark;       /* zwei Farben des Covers für das Spektrum */
    volatile uint8_t band[BANDS];
    /* ausstehende Befehle */
    music_cmd_t want;
    bool want_volume;
    int8_t skip;                /* so viele Titel weiter (+) oder zurück (-) */
} music_t;
extern music_t music;           /* der Player im Knopf selbst */

/* aus core.h, hier auch für C++ */
void core_lock(void);
void core_unlock(void);
void core_copy(char *dst, size_t size, const char *src);

bool music_any(const music_t *m);                   /* gibt es etwas zu zeigen? */
bool music_turn(music_t *m, int steps, uint32_t now);   /* false = Anschlag */
bool music_tap(music_t *m);                         /* Wiedergabe oder Pause */
bool music_skip(music_t *m, int n);                 /* n Titel weiter oder zurück */
music_cmd_t music_take(music_t *m);                 /* nächster Befehl für den Player */
/* Zwei Farben, die zum Bild passen und auf dunklem Grund gut zu sehen sind */
void music_colors(const uint16_t *cover, uint32_t *light, uint32_t *dark);
/* Pegel wie von Music Assistant geliefert (0..65535 über 60 dB) in Strahlenlängen umrechnen */
void music_bands(const uint16_t *level, int n);
/* Unverwechselbarer Name dieses Geräts, daran findet sich der Knopf in Home Assistant wieder */
extern char music_host[16];
#ifdef __cplusplus
}
#endif
