#include "sink.h"
#include "gain.h"
#include <atomic>
#include <cmath>
#include <cstring>
#include "driver/gpio.h"
#include "driver/i2s_std.h"
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/stream_buffer.h"
#include "freertos/task.h"

static const char *TAG = "ton";
static constexpr gpio_num_t BCLK = GPIO_NUM_39, LRCLK = GPIO_NUM_40, DOUT = GPIO_NUM_41;
static constexpr gpio_num_t DAC_SWITCH = GPIO_NUM_0;     /* HIGH: Klinke am S3, LOW: am zweiten ESP32 */
static constexpr int BLOCKS = 6, BLOCK_FRAMES = 240;     /* 6 x 5 ms */
static constexpr size_t RING = SINK_RATE / 20 * SINK_FRAME;   /* 50 ms */

struct block_t { int32_t *data; int64_t end_us; };

static StreamBufferHandle_t ring;
static StaticStreamBuffer_t ring_state;
static uint8_t *ring_mem;
static QueueHandle_t done;
static TaskHandle_t task;
static std::atomic<bool> run;
static std::atomic<float> target;
static sink_played_t on_played;
static void *on_played_ctx;

void sink_volume(uint8_t percent, bool muted, uint8_t boost_db) {
    /* 1 bis 100 entspricht -49,5 bis 0 dB: gleiche Schritte klingen gleich groß */
    target = muted || !percent ? 0.0f : powf(10, ((percent > 100 ? 0 : percent - 100) * 0.5f + boost_db) / 20);
}

size_t sink_write(const uint8_t *pcm, size_t len, uint32_t timeout_ms) {
    const TickType_t start = xTaskGetTickCount(), wait = pdMS_TO_TICKS(timeout_ms);
    size_t n = 0;
    for (;;) {
        size_t room = xStreamBufferSpacesAvailable(ring) / SINK_FRAME * SINK_FRAME;
        size_t part = len - n < room ? len - n : room;
        if (part) n += xStreamBufferSend(ring, pcm + n, part, 0);
        if (n >= len || xTaskGetTickCount() - start >= wait) return n;
        vTaskDelay(1);
    }
}

/* Füllt einen Block und liefert, wie viele Stereo-Paare davon echte Musik sind */
static Gain<BLOCK_FRAMES> gain;
static uint32_t fill(int32_t *out) {
    const size_t want = BLOCK_FRAMES * SINK_FRAME, have = xStreamBufferBytesAvailable(ring) / SINK_FRAME * SINK_FRAME;
    const size_t got = have ? xStreamBufferReceive(ring, gain.next, have < want ? have : want, 0) : 0;
    gain.next_n = got / SINK_FRAME;
    return gain.run(out, target);
}

static void played(uint32_t frames, int64_t end_us) {
    /* Endet die Musik mitten im Block, war sie entsprechend früher fertig */
    if (frames) on_played(frames, end_us - (BLOCK_FRAMES - frames) * 1000000LL / SINK_RATE, on_played_ctx);
}

#ifndef KNOPF_EMULATOR
/* Ein Block ist draußen und schon geleert: Er wird sofort neu gefüllt. Weil die Anzahl echter Paare am Block
   hängt und nicht an der Reihenfolge der Schreibzugriffe, stimmt die Rückmeldung auch nach Aussetzern. */
static bool IRAM_ATTR on_sent(i2s_chan_handle_t, i2s_event_data_t *e, void *) {
    block_t b = {static_cast<int32_t *>(e->dma_buf), esp_timer_get_time()};
    BaseType_t woken = pdFALSE;
    xQueueSendFromISR(done, &b, &woken);
    return woken == pdTRUE;
}

static void sink_task(void *) {
    i2s_chan_handle_t tx;
    i2s_chan_config_t cc = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    cc.dma_desc_num = BLOCKS;
    cc.dma_frame_num = BLOCK_FRAMES;
    cc.auto_clear_before_cb = true;
    ESP_ERROR_CHECK(i2s_new_channel(&cc, &tx, nullptr));
    i2s_std_config_t sc = {};
    sc.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(SINK_RATE);
    sc.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_STEREO);
    sc.gpio_cfg.mclk = I2S_GPIO_UNUSED;
    sc.gpio_cfg.bclk = BCLK;
    sc.gpio_cfg.ws = LRCLK;
    sc.gpio_cfg.dout = DOUT;
    sc.gpio_cfg.din = I2S_GPIO_UNUSED;
    ESP_ERROR_CHECK(i2s_channel_init_std_mode(tx, &sc));
    i2s_event_callbacks_t cb = {};
    cb.on_sent = on_sent;
    ESP_ERROR_CHECK(i2s_channel_register_event_callback(tx, &cb, nullptr));
    ESP_ERROR_CHECK(i2s_channel_enable(tx));
    struct { int32_t *data; uint32_t frames; } tag[BLOCKS] = {};
    uint32_t late = 0, before = 0;
    while (run) {
        block_t b;
        if (xQueueReceive(done, &b, pdMS_TO_TICKS(100)) != pdTRUE) continue;
        int i = 0;
        while (i < BLOCKS && tag[i].data && tag[i].data != b.data) i++;
        if (i == BLOCKS) continue;
        tag[i].data = b.data;
        played(tag[i].frames, b.end_us);
        tag[i].frames = 0;
        /* Zu spät dran: Der Block wird vielleicht schon wieder gesendet, dann bleibt er still */
        if (esp_timer_get_time() - b.end_us > (BLOCKS - 2) * BLOCK_FRAMES * 1000000LL / SINK_RATE) { late++; continue; }
        tag[i].frames = fill(b.data);
        if (late != before) { ESP_LOGW(TAG, "%lu Bloecke zu spaet", static_cast<unsigned long>(late - before)); before = late; }
    }
    i2s_channel_disable(tx);
    i2s_del_channel(tx);
    task = nullptr;
    vTaskDelete(nullptr);
}
#else
/* QEMU kennt kein I2S: Die Uhr gibt den Takt vor, und der Pegel im Protokoll zeigt, dass Musik ankommt */
static void sink_task(void *) {
    static int32_t out[BLOCK_FRAMES * 2];
    uint32_t queue[BLOCKS] = {}, pos = 0, music = 0, gaps = 0, blocks = 0;
    double sum = 0;
    int64_t next = esp_timer_get_time();
    bool was = false;
    while (run) {
        next += BLOCK_FRAMES * 1000000LL / SINK_RATE;
        while (esp_timer_get_time() < next) vTaskDelay(1);
        uint32_t &slot = queue[pos++ % BLOCKS];
        played(slot, next);
        slot = fill(out);
        for (uint32_t i = 0; i < slot; i++) { double s = out[2 * i] / 2147483648.0; sum += s * s; }
        music += slot;
        if (was && slot < BLOCK_FRAMES) gaps++;
        was = slot > 0;
        if (++blocks == 400) {
            if (music) ESP_LOGI(TAG, "SINK %lu Paare in 2 s, Pegel %.4f, Luecken %lu", static_cast<unsigned long>(music), sqrt(sum / music), static_cast<unsigned long>(gaps));
            blocks = music = gaps = 0;
            sum = 0;
        }
    }
    task = nullptr;
    vTaskDelete(nullptr);
}
#endif

bool sink_start(sink_played_t played_cb, void *ctx) {
    on_played = played_cb;
    on_played_ctx = ctx;
    if (!ring_mem) ring_mem = static_cast<uint8_t *>(heap_caps_malloc(RING + 1, MALLOC_CAP_SPIRAM));
    if (!done) done = xQueueCreate(BLOCKS * 2, sizeof(block_t));
    if (!ring_mem || !done) return false;
    ring = xStreamBufferCreateStatic(RING + 1, 1, ring_mem, &ring_state);
    xQueueReset(done);
    gain = {};
#ifndef KNOPF_EMULATOR
    gpio_set_direction(DAC_SWITCH, GPIO_MODE_OUTPUT);
    gpio_set_level(DAC_SWITCH, 1);
#endif
    run = true;
    /* Vor allen anderen Aufgaben auf Kern 0, damit weder WLAN noch Oberfläche den Ton stören */
    return xTaskCreatePinnedToCore(sink_task, "ton", 4096, nullptr, 18, &task, 0) == pdPASS;
}

void sink_stop() {
    run = false;
    while (task) vTaskDelay(pdMS_TO_TICKS(5));
}
