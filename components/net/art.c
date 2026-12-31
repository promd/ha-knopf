#include "art.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/task.h"
#include "image.h"
#include "media.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MOST (3 * 1024 * 1024)
static const char *TAG = "bilder";
static char base[200];

typedef struct { uint8_t *data; size_t len, cap; bool failed; } body_t;

static esp_err_t on_http(esp_http_client_event_t *e) {
    body_t *b = e->user_data;
    if (e->event_id == HTTP_EVENT_ON_HEADER || e->event_id == HTTP_EVENT_REDIRECT) { if (e->event_id == HTTP_EVENT_REDIRECT) b->len = 0; return ESP_OK; }
    if (e->event_id != HTTP_EVENT_ON_DATA || b->failed) return ESP_OK;
    if (b->len + e->data_len > b->cap) {
        size_t cap = b->len + e->data_len + 64 * 1024;
        uint8_t *p = cap <= MOST ? heap_caps_realloc(b->data, cap, MALLOC_CAP_SPIRAM) : NULL;
        if (!p) { b->failed = true; return ESP_FAIL; }
        b->data = p;
        b->cap = cap;
    }
    memcpy(b->data + b->len, e->data, e->data_len);
    b->len += e->data_len;
    return ESP_OK;
}
static uint16_t *load(const art_t *a) {
    static char url[640];
    body_t b = {0};
    snprintf(url, sizeof url, "%s%s", a->url[0] == '/' ? base : "", a->url);
    esp_http_client_handle_t c = esp_http_client_init(&(esp_http_client_config_t){
        .url = url, .event_handler = on_http, .user_data = &b, .timeout_ms = 6000, .buffer_size = 2048, .buffer_size_tx = 1024,
        .max_redirection_count = 3, .crt_bundle_attach = esp_crt_bundle_attach});
    if (!c) return NULL;
    int64_t t = esp_timer_get_time();
    esp_err_t r = esp_http_client_perform(c);
    int status = esp_http_client_get_status_code(c);
    esp_http_client_cleanup(c);
    int64_t got = esp_timer_get_time();
    uint16_t *px = r == ESP_OK && status == 200 && !b.failed ? image_load(b.data, b.len, a->size) : NULL;
    /* Die Adresse kann eine Zugangskennung enthalten und gehört deshalb nicht ins Protokoll */
    if (px) ESP_LOGI(TAG, "Bild %d: %u Byte, laden %d ms, entpacken %d ms, großer Speicher frei %u KB", a->size, (unsigned)b.len, (int)((got - t) / 1000), (int)((esp_timer_get_time() - got) / 1000),
        (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024);
    else ESP_LOGW(TAG, "Bild nicht nutzbar: %s, HTTP %d, %u Byte, Anfang %02x%02x", esp_err_to_name(r), status, (unsigned)b.len, b.len ? b.data[0] : 0, b.len > 1 ? b.data[1] : 0);
    free(b.data);
    return px;
}
static void run(void *arg) {
    static art_t a;
    for (;;) {
        core_lock();
        bool any = art_next(&a);
        core_unlock();
        if (!any) { vTaskDelay(pdMS_TO_TICKS(60)); continue; }
        uint16_t *px = load(&a);
        core_lock();
        art_done(&a, px);
        core_unlock();
        vTaskDelay(1);
    }
}
void art_start(const char *b) {
    static bool started;
    if (started) return;
    started = true;
    snprintf(base, sizeof base, "%s", b);
    /* Niedriger Vorrang: Ton und Bedienung gehen vor. Der Stapel liegt im großen Speicher. */
    if (xTaskCreatePinnedToCoreWithCaps(run, "bilder", 10240, NULL, 2, NULL, 0, MALLOC_CAP_SPIRAM) != pdPASS) ESP_LOGE(TAG, "Kein Speicher");
}
