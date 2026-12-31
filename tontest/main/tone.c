#include "tone.h"
#include <math.h>
#define TAU 6.2831853f

static float level(int volume) {      /* 0 ist stumm, 1 bis 100 entspricht -56 bis -6 dBFS */
    return volume <= 0 ? 0 : powf(10, (-6 - (100 - volume) * 0.5f) / 20);
}

tone_mode_t tone_render(tone_mode_t want, int volume, int32_t *out, int frames) {
    static const float notes[] = {523.25f, 659.26f, 783.99f, 1046.5f, 783.99f, 659.26f};
    static tone_mode_t mode = M_OFF;
    static float fade, gain, phase;
    static uint32_t pos;
    const uint32_t len = RATE * 3 / 10;
    const float target = level(volume);
    for (int i = 0; i < frames; i++) {
        if (want != mode) {
            fade -= 1.0f / 960;       /* 20 ms */
            if (fade <= 0 || mode == M_OFF) { fade = 0; mode = want; pos = 0; phase = 0; }
        } else if (fade < 1) fade = fminf(1, fade + 1.0f / 960);
        gain += (target - gain) * 0.002f;
        float f = 440, env = 1;
        if (mode == M_MELODY) {
            uint32_t t = pos % len;
            f = notes[pos / len % 6];
            env = fminf(1, t / 240.0f) * fminf(1, (len - t) / 2400.0f);
        }
        pos++;
        phase += TAU * f / RATE;
        if (phase > TAU) phase -= TAU;
        float s = mode == M_OFF ? 0 : sinf(phase) * env * gain * fade;
        out[2 * i] = mode == M_RIGHT ? 0 : (int32_t)(s * 2147483000.0f);
        out[2 * i + 1] = mode == M_LEFT ? 0 : (int32_t)(s * 2147483000.0f);
    }
    return mode;
}
