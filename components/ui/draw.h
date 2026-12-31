/* Zeichenhilfen aus ui.c, gemeinsam benutzt mit ui_music.c */
#pragma once
#include "core.h"
#include "lvgl.h"
#define SIZE 360
#define MID 180
#define INK 0x10202b
LV_FONT_DECLARE(font_16);
LV_FONT_DECLARE(font_18);
LV_FONT_DECLARE(font_22);
LV_FONT_DECLARE(font_34);
LV_FONT_DECLARE(font_64);
LV_FONT_DECLARE(font_96);
extern const lv_image_dsc_t icon_music;
bool ui_ease(float *v, float to, float k);
void ui_rect(lv_layer_t *l, int x, int y, int w, int h, uint32_t c, lv_opa_t opa, int radius);
void ui_circle(lv_layer_t *l, float x, float y, float r, uint32_t c, lv_opa_t opa);
void ui_arc(lv_layer_t *l, int r_out, int width, float from, float to, uint32_t c, lv_opa_t opa);
lv_obj_t *ui_plain(lv_obj_t *parent);
lv_obj_t *ui_label(lv_obj_t *p, const lv_font_t *f, uint32_t c, int y);
void ui_one_line(lv_obj_t *o, int width, const lv_font_t *f);
void ui_set_text(lv_obj_t *o, const char *t);
void ui_show(lv_obj_t *o, bool on);
/* ui_music.c: Läuft gerade und Spektrum */
void music_ui_init(lv_obj_t *scr);
void music_ui_frame(view_t view, int source, bool entered, uint32_t now);
void music_ui_library(int sel, int source, bool entered);      /* auch als Rahmen um die Liste der Rubriken */
void music_ui_hide(void);
int music_ui_part(int x, int y, view_t view);       /* welche Taste liegt dort? -1, 0 oder 1 */
