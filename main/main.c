#include "board.h"
#include "core.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "music.h"
#include "net.h"
#include "ui.h"

#define DIM_MS 30000
#define OFF_MS 300000

static SemaphoreHandle_t lock;
void core_lock(void) { xSemaphoreTakeRecursive(lock, portMAX_DELAY); }
void core_unlock(void) { xSemaphoreGiveRecursive(lock); }

static uint32_t now(void) { return esp_timer_get_time() / 1000; }
static uint32_t last_input;
static int level = -1;

static void light(int percent) { if (percent != level) board_backlight(level = percent); }

/* Ist das Display gedimmt, weckt die erste Eingabe es nur auf */
static bool activity(void) {
    bool awake = level == 100;
    last_input = now();
    light(100);
    return awake;
}

static void ui_task(void *arg) {
    lv_init();
    lv_tick_set_cb(now);
    board_init();
    ui_init(&(ui_hooks_t){.feedback = board_haptic, .activity = activity, .hold_message = net_hold, .now = now});
    net_start();                        /* lädt auch die Drehung, noch bevor das Display hell wird */
    board_rotate(core_rotation());
    lv_refr_now(NULL);
    last_input = now();
    light(100);
    uint32_t mark = now(), frames = 0;
    for (;;) {
        ui_turn(board_take_steps());
        board_rotate(core_rotation());
        uint32_t wait = lv_timer_handler(), t = now();
        /* Wer das Spektrum laufen lässt, will zusehen: Das Display bleibt an, solange Musik spielt */
        if (level == 100 && music.playing && core_nav()->view == VIEW_SPECTRUM) last_input = t;
        uint32_t idle = t - last_input;
        if (idle > OFF_MS) light(0); else if (idle > DIM_MS) light(12);
        if (t - mark >= 5000) {
            uint32_t f = board_frames();
            if (f - frames > 25) ESP_LOGI("ui", "%lu Bilder/s", (unsigned long)((f - frames) * 1000 / (t - mark)));
            static uint32_t low = UINT32_MAX;
            uint32_t m = heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL);
            if (m < low) ESP_LOGI("ui", "interner Speicher: mindestens %lu Byte frei", (unsigned long)(low = m));
            frames = f;
            mark = t;
        }
        vTaskDelay(pdMS_TO_TICKS(LV_CLAMP(1, wait, 5)));
    }
}

void app_main(void) {
    lock = xSemaphoreCreateRecursiveMutex();
    core_init();
    xTaskCreatePinnedToCore(ui_task, "ui", 16384, NULL, 6, NULL, 1);
}
