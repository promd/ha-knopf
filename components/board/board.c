#include "board.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/ledc.h"
#include "driver/spi_master.h"
#include "esp_heap_caps.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_st77916.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "src/display/lv_display_private.h"
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include "lcd_init.h"
#include "rotate.h"
#include "freertos/semphr.h"

/* Belegung laut Schaltplan */
#define LCD_CLK 13
#define LCD_CS 14
#define LCD_D0 15
#define LCD_D1 16
#define LCD_D2 17
#define LCD_D3 18
#define LCD_RST 21
#define LCD_BL 47
#define I2C_SDA 11
#define I2C_SCL 12
#define TOUCH_RST 10
#define RING_CW 8
#define RING_CCW 7

#if !LV_DRAW_SW_SUPPORT_RGB565_SWAPPED
#error "LVGL kann RGB565_SWAPPED nicht zeichnen, siehe CMakeLists.txt im Hauptordner"
#endif

#define SIZE 360
#define BUF_ROWS 36
#define BUF_BYTES (SIZE * BUF_ROWS * 2)

static const char *TAG = "board";
static esp_lcd_panel_handle_t panel;
static i2c_master_dev_handle_t touch, haptic;
static atomic_int steps;
static uint32_t frames;

/* ---------- Display ---------- */

/* Ungedreht wechseln sich zwei Puffer ab. Gedreht zeichnet LVGL nur in den ersten, der zweite nimmt das
 * gedrehte Stück auf und geht ans Display. Das kostet keinen weiteren Speicher, und gerechnet wird trotzdem während der Übertragung. */
static uint16_t *b1, *b2;
static int turned;
static SemaphoreHandle_t sent;

static bool IRAM_ATTR on_flushed(esp_lcd_panel_io_handle_t io, esp_lcd_panel_io_event_data_t *e, void *ctx) {
    BaseType_t woke = pdFALSE;
    if (turned) xSemaphoreGiveFromISR(sent, &woke); else lv_display_flush_ready(ctx);
    return woke;
}
#ifdef KNOPF_EMULATOR
static uint8_t *shot;
bool board_shot_done;       /* der Tontest setzt es zurück und macht so mehrere Bilder */
#endif
static void send(lv_display_t *d, const lv_area_t *a, uint8_t *px) {
#ifdef KNOPF_EMULATOR
    if (!shot) shot = heap_caps_calloc(SIZE * SIZE, 2, MALLOC_CAP_SPIRAM);
    int w = lv_area_get_width(a) * 2;
    for (int y = a->y1; y <= a->y2; y++) memcpy(shot + (y * SIZE + a->x1) * 2, px + (y - a->y1) * w, w);
    if (turned) xSemaphoreGive(sent); else lv_display_flush_ready(d);
    return;
#endif
    if (esp_lcd_panel_draw_bitmap(panel, a->x1, a->y1, a->x2 + 1, a->y2 + 1, px) == ESP_OK) return;
    if (turned) xSemaphoreGive(sent); else lv_display_flush_ready(d);
}
static void flush(lv_display_t *d, const lv_area_t *a, uint8_t *px) {
    if (lv_display_flush_is_last(d)) frames++;
    if (!turned) { send(d, a, px); return; }
    xSemaphoreTake(sent, portMAX_DELAY);        /* der zweite Puffer ist noch unterwegs */
    int x1, y1, x2, y2;
    rotate_point(turned, SIZE, a->x1, a->y1, &x1, &y1);
    rotate_point(turned, SIZE, a->x2, a->y2, &x2, &y2);
    rotate_pixels(turned, (const uint16_t *)px, b2, lv_area_get_width(a), lv_area_get_height(a));
    lv_area_t to = {LV_MIN(x1, x2), LV_MIN(y1, y2), LV_MAX(x1, x2), LV_MAX(y1, y2)};
    send(d, &to, (uint8_t *)b2);
    lv_display_flush_ready(d);
}
void board_rotate(int q) {
    if (q == turned) return;
    lv_display_t *d = lv_display_get_default();
    /* Erst wenn nichts mehr unterwegs ist, dürfen die Puffer ihre Rolle tauschen */
    if (turned) { xSemaphoreTake(sent, portMAX_DELAY); xSemaphoreGive(sent); }
    else while (d->flushing) vTaskDelay(1);
    turned = q;
    lv_display_set_buffers(d, b1, q ? NULL : b2, BUF_BYTES, LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_obj_invalidate(lv_screen_active());
}
static void round_area(lv_event_t *e) {      /* Der Controller will gerade Koordinaten */
    lv_area_t *a = lv_event_get_param(e);
    a->x1 &= ~1; a->y1 &= ~1; a->x2 |= 1; a->y2 |= 1;
}
uint32_t board_frames(void) {
#ifdef KNOPF_EMULATOR
    /* Aktuelles Bild einmal als Hex ausgeben, sim/emu_bild.py macht daraus ein PNG */
    static char line[SIZE * 4 + 1];
    for (int y = 0; shot && !board_shot_done && y < SIZE; y++) {
        for (int i = 0; i < SIZE * 2; i++) sprintf(line + i * 2, "%02x", shot[y * SIZE * 2 + i]);
        printf("BILD %d %s\n", y, line);
    }
    board_shot_done = true;
#endif
    return frames;
}

static void display_init(void) {
    lv_display_t *d = lv_display_create(SIZE, SIZE);
    const size_t len = BUF_BYTES;
    sent = xSemaphoreCreateBinary();
    assert(sent);
    xSemaphoreGive(sent);
#ifndef KNOPF_EMULATOR
    const spi_bus_config_t bus = ST77916_PANEL_BUS_QSPI_CONFIG(LCD_CLK, LCD_D0, LCD_D1, LCD_D2, LCD_D3, len);
    ESP_ERROR_CHECK(spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO));
    esp_lcd_panel_io_handle_t io;
    esp_lcd_panel_io_spi_config_t ioc = ST77916_PANEL_IO_QSPI_CONFIG(LCD_CS, on_flushed, d);
    ioc.pclk_hz = 40 * 1000 * 1000;      /* Der Displaychip ist nur bis 50 MHz spezifiziert */
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)SPI2_HOST, &ioc, &io));
    st77916_vendor_config_t vc = {.init_cmds = LCD_INIT, .init_cmds_size = sizeof LCD_INIT / sizeof *LCD_INIT, .flags.use_qspi_interface = 1};
    const esp_lcd_panel_dev_config_t pc = {.reset_gpio_num = LCD_RST, .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB, .bits_per_pixel = 16, .vendor_config = &vc};
    ESP_ERROR_CHECK(esp_lcd_new_panel_st77916(io, &pc, &panel));
    ESP_ERROR_CHECK(esp_lcd_panel_reset(panel));
    ESP_ERROR_CHECK(esp_lcd_panel_init(panel));
    ESP_ERROR_CHECK(esp_lcd_panel_invert_color(panel, true));
    ESP_ERROR_CHECK(esp_lcd_panel_io_tx_param(io, 0x02001100, NULL, 0));   /* Sleep Out */
    vTaskDelay(pdMS_TO_TICKS(120));
    ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(panel, true));
#endif

    b1 = heap_caps_malloc(len, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL), b2 = heap_caps_malloc(len, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    assert(b1 && b2);
    lv_display_set_color_format(d, LV_COLOR_FORMAT_RGB565_SWAPPED);
    lv_display_set_buffers(d, b1, b2, len, LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(d, flush);
    lv_display_add_event_cb(d, round_area, LV_EVENT_INVALIDATE_AREA, NULL);
}

void board_backlight(int percent) {
#ifdef KNOPF_EMULATOR
    return;
#endif
    ledc_fade_stop(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
    ledc_set_fade_with_time(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, 1023 * percent / 100, 250);
    ledc_fade_start(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, LEDC_FADE_NO_WAIT);
}
static void backlight_init(void) {
    const ledc_timer_config_t t = {.speed_mode = LEDC_LOW_SPEED_MODE, .duty_resolution = LEDC_TIMER_10_BIT, .timer_num = LEDC_TIMER_0, .freq_hz = 20000, .clk_cfg = LEDC_AUTO_CLK};
    const ledc_channel_config_t c = {.gpio_num = LCD_BL, .speed_mode = LEDC_LOW_SPEED_MODE, .channel = LEDC_CHANNEL_0, .timer_sel = LEDC_TIMER_0};
    ESP_ERROR_CHECK(ledc_timer_config(&t));
    ESP_ERROR_CHECK(ledc_channel_config(&c));
    ESP_ERROR_CHECK(ledc_fade_func_install(0));
}

/* ---------- Touch und Vibration ---------- */

static void touch_read(lv_indev_t *in, lv_indev_data_t *d) {
    uint8_t reg = 0x02, b[5];
    static lv_point_t last;
    /* Der Touchchip antwortet im Ruhezustand nicht, das bedeutet: kein Finger */
    bool on = touch && i2c_master_transmit_receive(touch, &reg, 1, b, 5, 10) == ESP_OK && (b[0] & 0x0f) == 1;
    if (on) {
        int x = (b[1] & 0x0f) << 8 | b[2], y = (b[3] & 0x0f) << 8 | b[4];
        rotate_point(4 - turned, SIZE, x, y, &x, &y);
        last = (lv_point_t){LV_CLAMP(0, x, SIZE - 1), LV_CLAMP(0, y, SIZE - 1)};
    }
    d->point = last;
    d->state = on ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

static bool hw(uint8_t reg, uint8_t v) { return i2c_master_transmit(haptic, (uint8_t[]){reg, v}, 2, 10) == ESP_OK; }

void board_haptic(feedback_t fb) {
    static int64_t last;
    if (!haptic || fb == FB_NONE) return;
    int64_t t = esp_timer_get_time();
    if (fb == FB_TICK && t - last < 25000) return;      /* schnelles Drehen nicht zum Dauerbrummen machen */
    last = t;
    /* Effekte aus der Bibliothek des DRV2605: 24 scharfer Tick, 1 Klick, 10 Doppelklick, 12 Dreifachklick */
    static const uint8_t effect[] = {[FB_TICK] = 24, [FB_LIMIT] = 10, [FB_OK] = 1, [FB_ERROR] = 12};
    hw(0x0C, 0); hw(0x04, effect[fb]); hw(0x05, 0); hw(0x0C, 1);
}

static void i2c_init(void) {
    esp_log_level_set("i2c.master", ESP_LOG_NONE);
    gpio_config(&(gpio_config_t){.pin_bit_mask = 1ULL << TOUCH_RST, .mode = GPIO_MODE_OUTPUT});
    gpio_set_level(TOUCH_RST, 0);
    vTaskDelay(pdMS_TO_TICKS(10));
    gpio_set_level(TOUCH_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(60));
    i2c_master_bus_handle_t bus;
    const i2c_master_bus_config_t bc = {.i2c_port = I2C_NUM_0, .sda_io_num = I2C_SDA, .scl_io_num = I2C_SCL, .clk_source = I2C_CLK_SRC_DEFAULT, .glitch_ignore_cnt = 7, .flags.enable_internal_pullup = true};
    ESP_ERROR_CHECK(i2c_new_master_bus(&bc, &bus));
    i2c_device_config_t dc = {.device_address = 0x15, .scl_speed_hz = 400000};
    ESP_ERROR_CHECK(i2c_master_bus_add_device(bus, &dc, &touch));
    if (i2c_master_transmit(touch, (uint8_t[]){0xFE, 1}, 2, 20) != ESP_OK) ESP_LOGW(TAG, "Touch hat beim Start nicht geantwortet");
    dc.device_address = 0x5A;
    ESP_ERROR_CHECK(i2c_master_bus_add_device(bus, &dc, &haptic));
    uint8_t reg = 0x1A, v = 0;
    bool ok = hw(0x01, 0) && i2c_master_transmit_receive(haptic, &reg, 1, &v, 1, 20) == ESP_OK;
    ok = ok && hw(0x02, 0) && hw(0x03, 1) && hw(0x0D, 0) && hw(0x0E, 0) && hw(0x0F, 0) && hw(0x10, 0)
         && hw(0x16, 0x53) && hw(0x17, 0x89) && hw(0x1A, v & 0x7F);
    if (!ok) { ESP_LOGW(TAG, "Vibrationschip nicht gefunden"); haptic = NULL; }
}

/* ---------- Drehring ---------- */

/* Kein Quadratur-Encoder: je Raste gibt es einen kurzen Low-Impuls, rechts auf der einen, links auf der anderen Leitung. */
static void ring_poll(void *arg) {
    static struct { int pin, dir; uint8_t hist; bool down; } line[] = {{RING_CW, 1, 0xff, false}, {RING_CCW, -1, 0xff, false}};
    for (int i = 0; i < 2; i++) {
        line[i].hist = line[i].hist << 1 | gpio_get_level(line[i].pin);
        if (!line[i].down && (line[i].hist & 0x03) == 0) {
            line[i].down = true;
            atomic_fetch_add(&steps, BOARD_REVERSE_RING ? -line[i].dir : line[i].dir);
        } else if (line[i].down && (line[i].hist & 0x07) == 0x07) line[i].down = false;
    }
}
int board_take_steps(void) { return atomic_exchange(&steps, 0); }

void board_init(void) {
#ifndef KNOPF_EMULATOR      /* QEMU kennt weder Display noch I2C-Geräte */
    backlight_init();
    i2c_init();
#endif
    display_init();
    lv_indev_t *in = lv_indev_create();
    lv_indev_set_type(in, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(in, touch_read);
    lv_indev_set_long_press_time(in, 500);
    gpio_config(&(gpio_config_t){.pin_bit_mask = 1ULL << RING_CW | 1ULL << RING_CCW, .mode = GPIO_MODE_INPUT, .pull_up_en = GPIO_PULLUP_ENABLE});
    esp_timer_handle_t t;
    ESP_ERROR_CHECK(esp_timer_create(&(esp_timer_create_args_t){.callback = ring_poll, .name = "ring"}, &t));
    ESP_ERROR_CHECK(esp_timer_start_periodic(t, 1000));
}
