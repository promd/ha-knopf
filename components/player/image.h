/* Bild aus dem Netz (JPEG oder PNG) auf size x size Bildpunkte bringen, mittig beschnitten.
 * RGB565 mit vertauschten Bytes, mit malloc angelegt; NULL = nicht lesbar. */
#pragma once
#include <stddef.h>
#include <stdint.h>
uint16_t *image_load(const uint8_t *data, size_t len, int size);
