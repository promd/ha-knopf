/* JPEG in ein Cover von COVER x COVER Bildpunkten wandeln (RGB565, Bytes vertauscht) */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
bool cover_decode(const uint8_t *jpeg, size_t len, uint16_t *out);
#ifdef __cplusplus
}
#endif
