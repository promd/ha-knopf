/* Nur für core.c und config.c */
#pragma once
#include "core.h"
typedef struct {
    app_t app[MAX_APPS];
    item_t item[MAX_ITEMS];
    entity_t ent[MAX_ITEMS];
    int apps, items, ents;
} model_t;
extern model_t *g_m;
void core_model_changed(const model_t *old);
void core_copy(char *dst, size_t size, const char *src);     /* kürzt nie mitten in einem Umlaut */
bool core_contains(const char *text, const char *word);      /* ohne Groß- und Kleinschreibung */
