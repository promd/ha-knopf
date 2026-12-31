/* Tonausgabe: nimmt 48 kHz, Stereo, 16 Bit an und meldet zurück, wann etwas gespielt wurde */
#pragma once
#include <cstddef>
#include <cstdint>
constexpr uint32_t SINK_RATE = 48000;
constexpr size_t SINK_FRAME = 4;                     /* Byte je Stereo-Paar am Eingang */
using sink_played_t = void (*)(uint32_t frames, int64_t end_us, void *ctx);
bool sink_start(sink_played_t played, void *ctx);
/* Nur aufrufen, wenn niemand mehr sink_write benutzt */
void sink_stop();
/* Liefert, wie viele Byte angenommen wurden, immer ganze Stereo-Paare */
size_t sink_write(const uint8_t *pcm, size_t len, uint32_t timeout_ms);
void sink_volume(uint8_t percent, bool muted, uint8_t boost_db);
