/* Tontest: prüft I2S-Pins, Eingangsumschalter und Stummschaltung an der Klinke */
#include "board.h"
#include "driver/gpio.h"
#include "driver/i2s_std.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "tone.h"

#define I2S_BCLK 39
#define I2S_LRCLK 40
#define I2S_DOUT 41
#define DAC_SWITCH 0        /* HIGH: DAC hört auf den S3, LOW: auf den zweiten ESP32 */

LV_FONT_DECLARE(font_18);
LV_FONT_DECLARE(font_22);
LV_FONT_DECLARE(font_34);

static volatile tone_mode_t want = M_OFF;
static volatile int volume = 40;

static uint32_t now(void) { return esp_timer_get_time() / 1000; }

#ifndef KNOPF_EMULATOR
static void audio_task(void *arg) {
    i2s_chan_handle_t tx;
    i2s_chan_config_t cc = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    cc.auto_clear = true;
    ESP_ERROR_CHECK(i2s_new_channel(&cc, &tx, NULL));
    const i2s_std_config_t sc = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(RATE),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {.mclk = I2S_GPIO_UNUSED, .bclk = I2S_BCLK, .ws = I2S_LRCLK, .dout = I2S_DOUT, .din = I2S_GPIO_UNUSED},
    };
    ESP_ERROR_CHECK(i2s_channel_init_std_mode(tx, &sc));
    ESP_ERROR_CHECK(i2s_channel_enable(tx));
    ESP_LOGI("ton", "I2S laeuft: BCLK %d, LRCLK %d, DOUT %d, %d Hz", I2S_BCLK, I2S_LRCLK, I2S_DOUT, RATE);
    static int32_t buf[2 * 240];
    int sw = 1;
    for (;;) {
        tone_mode_t m = tone_render(want, volume, buf, 240);
        if (sw != (m != M_SWAP)) {
            gpio_set_level(DAC_SWITCH, sw = m != M_SWAP);
            ESP_LOGI("ton", "Umschalter GPIO0 = %d", sw);
        }
        size_t n;
        ESP_ERROR_CHECK(i2s_channel_write(tx, buf, sizeof buf, &n, portMAX_DELAY));
    }
}
#endif

/* ---------- Anzeige ---------- */

static const struct { const char *name, *text; uint32_t color; } modes[M_COUNT] = {
    [M_OFF] = {"Stille", "Verstärker leise stellen,\ndann tippen", 0x8A93A3},
    [M_LEFT] = {"Links", "Nur die linke Box\nspielt einen Dauerton", 0x4FA8FF},
    [M_RIGHT] = {"Rechts", "Nur die rechte Box\nspielt einen Dauerton", 0xFF9F45},
    [M_BOTH] = {"Beide", "Beide Boxen spielen\neinen Dauerton", 0x5FD38A},
    [M_MELODY] = {"Melodie", "Klingt sie sauber,\nohne Aussetzer?", 0xC08BFF},
    [M_SWAP] = {"Gegenprobe", "Jetzt sollte es\nstill sein", 0xFFD34F},
};
static lv_obj_t *arc, *name, *text, *vol, *step;

static lv_obj_t *label(const lv_font_t *f, uint32_t c, int y) {
    lv_obj_t *o = lv_label_create(lv_screen_active());
    lv_obj_set_style_text_font(o, f, 0);
    lv_obj_set_style_text_color(o, lv_color_hex(c), 0);
    lv_obj_set_style_text_align(o, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(o, LV_ALIGN_TOP_MID, 0, y);
    return o;
}
static void refresh(void) {
    lv_label_set_text(name, modes[want].name);
    lv_obj_set_style_text_color(name, lv_color_hex(modes[want].color), 0);
    lv_label_set_text(text, modes[want].text);
    lv_label_set_text_fmt(vol, "Lautstärke %d %%", volume);
    lv_label_set_text_fmt(step, "%d von %d", want + 1, M_COUNT);
    lv_arc_set_value(arc, volume);
    lv_obj_set_style_arc_color(arc, lv_color_hex(modes[want].color), LV_PART_INDICATOR);
}
static void next(lv_event_t *e) {
    want = (want + 1) % M_COUNT;
    ESP_LOGI("ton", "Schritt %d: %s", want + 1, modes[want].name);
    board_haptic(FB_OK);
    refresh();
}
static void build(void) {
    lv_obj_t *s = lv_screen_active();
    lv_obj_set_style_bg_color(s, lv_color_black(), 0);
    lv_obj_remove_flag(s, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(s, next, LV_EVENT_SHORT_CLICKED, NULL);
    arc = lv_arc_create(s);
    lv_obj_set_size(arc, 344, 344);
    lv_obj_center(arc);
    lv_obj_remove_flag(arc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_style(arc, NULL, LV_PART_KNOB);
    lv_obj_set_style_arc_width(arc, 10, LV_PART_MAIN);
    lv_obj_set_style_arc_width(arc, 10, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(arc, lv_color_hex(0x20242C), LV_PART_MAIN);
    step = label(&font_18, 0x8A93A3, 62);
    name = label(&font_34, 0xFFFFFF, 100);
    text = label(&font_22, 0xFFFFFF, 158);
    vol = label(&font_18, 0x8A93A3, 240);
    refresh();
}

static void ui_task(void *arg) {
    lv_init();
    lv_tick_set_cb(now);
    board_init();
    build();
    lv_refr_now(NULL);
    board_backlight(100);
#ifdef KNOPF_EMULATOR
    extern bool board_shot_done;
    for (int i = 0; i < M_COUNT; i++) {
        lv_refr_now(NULL);
        printf("BILDSTART %d\n", i);
        board_shot_done = false;
        board_frames();
        next(NULL);
    }
    printf("FERTIG\n");
#endif
    for (;;) {
        int d = board_take_steps();
        if (d) {
            int v = LV_CLAMP(0, volume + 2 * d, 100);
            board_haptic(v == volume ? FB_LIMIT : FB_TICK);
            volume = v;
            refresh();
        }
        uint32_t wait = lv_timer_handler();
        vTaskDelay(pdMS_TO_TICKS(LV_CLAMP(1, wait, 5)));
    }
}

void app_main(void) {
#ifndef KNOPF_EMULATOR
    gpio_config(&(gpio_config_t){.pin_bit_mask = 1ULL << DAC_SWITCH, .mode = GPIO_MODE_OUTPUT});
    gpio_set_level(DAC_SWITCH, 1);
    xTaskCreatePinnedToCore(audio_task, "ton", 4096, NULL, 10, NULL, 0);
#endif
    xTaskCreatePinnedToCore(ui_task, "ui", 16384, NULL, 6, NULL, 1);
}
