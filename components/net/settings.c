#include "settings.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

bool settings_complete(const settings_t *s) { return s->ssid[0] && s->url[0] && s->token[0]; }

bool settings_ws_url(const char *in, char *out, size_t size) {
    const char *scheme = "ws", *h = in;
    bool given = true;
    if (!strncasecmp(h, "https://", 8) || !strncasecmp(h, "wss://", 6)) { scheme = "wss"; h = strstr(h, "://") + 3; }
    else if (!strncasecmp(h, "http://", 7) || !strncasecmp(h, "ws://", 5)) h = strstr(h, "://") + 3;
    else { given = false; if (strstr(h, "://")) return false; }
    int n = strcspn(h, "/?#");
    if (!n || strcspn(h, " \t@") < (size_t)n) return false;
    bool port = memchr(h, ':', n) != NULL;
    int w = snprintf(out, size, "%s://%.*s%s/api/websocket", scheme, n, h, port || given ? "" : ":8123");
    return w > 0 && (size_t)w < size;
}

static int hex(char c) { return c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1; }

bool form_field(const char *body, const char *key, char *out, size_t size) {
    size_t k = strlen(key), n = 0;
    const char *p = body;
    while (p && !(strncmp(p, key, k) == 0 && p[k] == '=')) { p = strchr(p, '&'); if (p) p++; }
    if (!p) return false;
    for (p += k + 1; *p && *p != '&'; p++) {
        char c = *p;
        if (c == '+') c = ' ';
        else if (c == '%') {
            if (hex(p[1]) < 0 || hex(p[2]) < 0) return false;
            c = hex(p[1]) << 4 | hex(p[2]);
            p += 2;
        }
        if (!c || n + 1 >= size) return false;
        out[n++] = c;
    }
    out[n] = 0;
    return true;
}

void html_escape(const char *in, char *out, size_t size) {
    size_t n = 0;
    out[0] = 0;
    for (; *in; in++) {
        char t[8];
        if (strchr("<>&\"'", *in)) snprintf(t, sizeof t, "&#%d;", *in); else { t[0] = *in; t[1] = 0; }
        size_t l = strlen(t);
        if (n + l >= size) return;
        memcpy(out + n, t, l + 1);
        n += l;
    }
}

#ifdef ESP_PLATFORM
#include "nvs.h"
void settings_load(settings_t *s) {
    memset(s, 0, sizeof *s);
    nvs_handle_t h;
    if (nvs_open("knopf", NVS_READONLY, &h) != ESP_OK) return;
    size_t n = sizeof *s;
    if (nvs_get_blob(h, "cfg", s, &n) != ESP_OK || n != sizeof *s) memset(s, 0, sizeof *s);
    nvs_close(h);
}
bool settings_save(const settings_t *s) {
    nvs_handle_t h;
    if (nvs_open("knopf", NVS_READWRITE, &h) != ESP_OK) return false;
    bool ok = nvs_set_blob(h, "cfg", s, sizeof *s) == ESP_OK && nvs_commit(h) == ESP_OK;
    nvs_close(h);
    return ok;
}
#define CACHE_MAX 7000      /* der Einstellungsspeicher hat nur 24 KB */
static void load_str(const char *key, char *out, size_t size) {
    nvs_handle_t h;
    out[0] = 0;
    if (nvs_open("knopf", NVS_READONLY, &h) != ESP_OK) return;
    if (nvs_get_str(h, key, out, &size) != ESP_OK) out[0] = 0;
    nvs_close(h);
}
static void save_str(const char *key, const char *text) {
    nvs_handle_t h;
    if (nvs_open("knopf", NVS_READWRITE, &h) != ESP_OK) return;
    nvs_set_str(h, key, text);
    nvs_commit(h);
    nvs_close(h);
}
void settings_load_dashboard(char *path, size_t size) { load_str("dash", path, size); }
void settings_save_dashboard(const char *path) { save_str("dash", path); }
void settings_load_recent(char *text, size_t size) { load_str("recent", text, size); }
void settings_save_recent(const char *text) { save_str("recent", text); }
char *settings_load_cache(void) {
    nvs_handle_t h;
    size_t n = 0;
    char *b = NULL;
    if (nvs_open("knopf", NVS_READONLY, &h) != ESP_OK) return NULL;
    if (nvs_get_blob(h, "cache", NULL, &n) == ESP_OK && n && (b = calloc(1, n + 1)) && nvs_get_blob(h, "cache", b, &n) != ESP_OK) { free(b); b = NULL; }
    nvs_close(h);
    return b;
}
void settings_save_cache(const char *json) {
    nvs_handle_t h;
    size_t n = strlen(json);
    char *old = settings_load_cache();
    bool same = old && !strcmp(old, json);
    free(old);
    if (same || nvs_open("knopf", NVS_READWRITE, &h) != ESP_OK) return;
    if (n > CACHE_MAX || nvs_set_blob(h, "cache", json, n) != ESP_OK) nvs_erase_key(h, "cache");
    nvs_commit(h);
    nvs_close(h);
}
#endif
