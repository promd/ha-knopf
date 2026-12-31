/* Tonerzeugung ohne Hardware, damit sie sich auch am PC prüfen lässt */
#pragma once
#include <stdint.h>
#define RATE 48000
typedef enum { M_OFF, M_LEFT, M_RIGHT, M_BOTH, M_MELODY, M_SWAP, M_COUNT } tone_mode_t;
/* volume 0 bis 100. Schreibt frames Stereo-Paare (32 Bit) und liefert die Betriebsart, die gerade wirklich klingt.
   Beim Wechsel wird erst aus- und dann eingeblendet, sonst knackt es im Verstärker. */
tone_mode_t tone_render(tone_mode_t want, int volume, int32_t *out, int frames);
