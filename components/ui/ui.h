#pragma once
#include "core.h"
typedef struct {
    void (*feedback)(feedback_t fb);   /* Vibration */
    bool (*activity)(void);            /* false = Eingabe hat nur das Display geweckt */
    void (*hold_message)(void);        /* langes Halten, während eine Meldung steht */
    uint32_t (*now)(void);
} ui_hooks_t;
/* ui_init und ui_turn nur aus der LVGL-Task aufrufen. */
void ui_init(const ui_hooks_t *hooks);
void ui_turn(int steps);
/* Aus jeder Task: Vollbildmeldung zeigen; title = NULL blendet sie aus. */
void ui_message(const char *title, const char *text);
