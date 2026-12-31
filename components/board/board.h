/* Treiber für das Waveshare ESP32-S3-Knob-Touch-LCD-1.8 */
#pragma once
#include "core.h"
#include "lvgl.h"
/* Am Gerät leicht umzudrehen, falls es andersherum besser liegt */
#define BOARD_REVERSE_RING 0
/* Display und Touch einrichten, nach lv_init() aus der LVGL-Task aufrufen */
void board_init(void);
/* Anzeige und Touch um Viertel im Uhrzeigersinn drehen, nur aus der LVGL-Task. Danach zeichnet alles neu. */
void board_rotate(int quarters);
int board_take_steps(void);              /* Rasten seit dem letzten Aufruf, rechts positiv */
void board_haptic(feedback_t fb);
void board_backlight(int percent);       /* blendet weich über */
uint32_t board_frames(void);             /* gezeichnete Bilder seit dem Start */
