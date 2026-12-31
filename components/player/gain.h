/* Lautstärke und Anhebung mit Begrenzer. Ein Block Vorschau: Die Verstärkung sinkt, bevor eine Spitze kommt,
   deshalb wird nichts abgeschnitten. Unterhalb der Vollaussteuerung ändert der Begrenzer nichts. */
#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>

template <int N> struct Gain {
    static constexpr float CEIL = 0.97f;
    int16_t cur[N * 2], next[N * 2];
    uint32_t cur_n = 0, next_n = 0;
    float vol = 0, cur_need = 1, next_need = 1, lim = 1;

    static float need(const int16_t *p, uint32_t n, float g) {
        int peak = 0;
        for (uint32_t i = 0; i < 2 * n; i++) { int a = p[i] < 0 ? -p[i] : p[i]; if (a > peak) peak = a; }
        float x = peak * g / 32768.0f;
        return x > CEIL ? CEIL / x : 1.0f;
    }
    /* Gibt den aktuellen Block aus und liefert, wie viele Paare davon Musik sind. next ist danach frei für neue Daten. */
    uint32_t run(int32_t *out, float goal) {
        const float top = vol > goal ? vol : goal;
        cur_need = need(cur, cur_n, top);
        next_need = need(next, next_n, top);
        if (lim > cur_need) lim = cur_need;             /* nur wenn gerade lauter gestellt wurde */
        float end = lim + (1 - lim) * 0.03f;
        if (end > cur_need) end = cur_need;
        if (end > next_need) end = next_need;
        const float step = (end - lim) / N;
        for (uint32_t i = 0; i < cur_n; i++) {
            vol += (goal - vol) * 0.004f;               /* rund 5 ms, sonst knistert der Lautstärkeregler */
            const float g = vol * (lim + step * (i + 1)) * 65536.0f;
            out[2 * i] = static_cast<int32_t>(cur[2 * i] * g);
            out[2 * i + 1] = static_cast<int32_t>(cur[2 * i + 1] * g);
        }
        lim = end;
        memset(out + 2 * cur_n, 0, (N - cur_n) * 2 * sizeof(int32_t));
        const uint32_t n = cur_n;
        memcpy(cur, next, next_n * 4);
        cur_n = next_n;
        next_n = 0;
        return n;
    }
};
