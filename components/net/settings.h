#pragma once
#include <stdbool.h>
#include <stddef.h>
#include "core.h"
typedef struct {
    char ssid[33], pass[65], url[128], token[320];
    char reserved[4][64];   /* bis v2 Energie-Sensoren; bleibt, damit Updates die Einstellungen behalten */
} settings_t;
void settings_load(settings_t *s);
bool settings_save(const settings_t *s);
/* Gewähltes Dashboard ("" = keins) und die zuletzt geladene Konfiguration */
void settings_load_dashboard(char *path, size_t size);
void settings_save_dashboard(const char *path);
char *settings_load_cache(void);              /* mit malloc angelegt oder NULL */
void settings_save_cache(const char *json);
/* Zuletzt benutzte Effekte, siehe core_get_recent */
void settings_load_recent(char *text, size_t size);
void settings_save_recent(const char *text);
bool settings_complete(const settings_t *s);
/* Macht aus der Adresse des Nutzers die WebSocket-Adresse; false = unbrauchbar */
bool settings_ws_url(const char *in, char *out, size_t size);
/* Dekodiert ein Formularfeld aus "a=1&b=2"; false = nicht enthalten oder zu lang */
bool form_field(const char *body, const char *key, char *out, size_t size);
void html_escape(const char *in, char *out, size_t size);
