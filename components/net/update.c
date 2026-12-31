#include "update.h"
#include "esp_app_desc.h"
#include "esp_app_format.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TRIES 5
#define BLOCK 4096
static const char *TAG = "update";
static httpd_handle_t server;
static char want_code[8];
static void (*prepare)(void);
static volatile bool busy;
static volatile int wrong;

static const char PAGE[] =
    "<!doctype html><html lang=de><meta charset=utf-8><meta name=viewport content='width=device-width'><title>Knopf aktualisieren</title>"
    "<style>body{font:16px system-ui;background:#10202b;color:#fff;max-width:28rem;margin:2rem auto;padding:0 1rem}"
    "label{display:block;margin:1rem 0 .3rem}input{width:100%;box-sizing:border-box;padding:.7rem;border:1px solid #3a4f5c;border-radius:.6rem;background:#17252e;color:#fff;font:inherit}"
    "button{margin:1.5rem 0 1rem;width:100%;padding:.9rem;border:0;border-radius:2rem;background:#6cc3f5;color:#10202b;font:600 1rem system-ui}button:disabled{opacity:.5}"
    "progress{width:100%;height:.8rem}small{color:#b9c8d1}</style><h1>Knopf aktualisieren</h1><p>Installiert: ";
static const char FORM[] =
    "<label for=f>Update-Datei</label><input id=f type=file accept=.bin><small>Der Name enth&auml;lt &bdquo;update&ldquo;. Die Komplettdatei passt hier nicht.</small>";
static const char CODE[] = "<label for=c>Code auf dem Display</label><input id=c inputmode=numeric maxlength=6 autocomplete=off>";
static const char TAIL[] =
    "<button id=b>Aktualisieren</button><progress id=p max=100 value=0 hidden></progress><p id=s role=status></p>"
    "<script>const $=i=>document.getElementById(i);$('b').onclick=async()=>{const f=$('f').files[0];if(!f){$('s').textContent='Bitte zuerst eine Datei wählen.';return}"
    "const say=t=>{$('s').textContent=t},end=ok=>{$('b').disabled=ok;$('p').hidden=true},h=$('c')?{'X-Code':$('c').value.trim()}:{};"
    "$('b').disabled=true;say('Prüfe Code und Datei');"
    "try{const r=await fetch('/check',{method:'POST',headers:h,body:f.slice(0,512)});if(!r.ok){say(await r.text());return end(false)}}"
    "catch(e){say('Der Knopf antwortet nicht. Bitte noch einmal versuchen.');return end(false)}"
    "const x=new XMLHttpRequest();x.open('POST','/update');for(const k in h)x.setRequestHeader(k,h[k]);"
    "x.upload.onprogress=e=>{$('p').value=100*e.loaded/e.total;say(e.loaded<e.total?'Übertrage '+Math.round(100*e.loaded/e.total)+' %':'Prüfe die neue Version')};"
    "x.onload=()=>{say(x.responseText);end(x.status==200)};"
    "x.onerror=()=>{say('Verbindung unterbrochen. Bitte noch einmal versuchen.');end(false)};"
    "$('p').hidden=false;x.send(f)}</script></html>";

static esp_err_t page(httpd_req_t *r) {
    httpd_resp_set_type(r, "text/html; charset=utf-8");
    httpd_resp_set_hdr(r, "X-Frame-Options", "DENY");
    httpd_resp_sendstr_chunk(r, PAGE);
    httpd_resp_sendstr_chunk(r, esp_app_get_description()->version);
    char mem[80];
    snprintf(mem, sizeof mem, "<br><small>Freier Speicher: %u KB, mindestens %u KB</small></p>", (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024, (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL) / 1024);
    httpd_resp_sendstr_chunk(r, mem);
    httpd_resp_sendstr_chunk(r, FORM);
    if (want_code[0]) httpd_resp_sendstr_chunk(r, CODE);
    httpd_resp_sendstr_chunk(r, TAIL);
    return httpd_resp_sendstr_chunk(r, NULL);
}
static void restart(void *arg) { vTaskDelay(pdMS_TO_TICKS(1500)); esp_restart(); }

static esp_err_t refuse(httpd_req_t *r, const char *status, const char *text) {
    ESP_LOGW(TAG, "%s", status);
    httpd_resp_set_status(r, status);
    httpd_resp_set_type(r, "text/plain; charset=utf-8");
    httpd_resp_sendstr(r, text);
    return ESP_FAIL;             /* schließt die Verbindung, der Rest der Datei wird nicht mehr gelesen */
}
static bool code_ok(httpd_req_t *r) {
    if (!want_code[0]) return true;
    char got[8] = "";
    httpd_req_get_hdr_value_str(r, "X-Code", got, sizeof got);
    unsigned diff = strlen(got) != strlen(want_code);
    for (size_t i = 0; i < sizeof got - 1; i++) diff |= got[i] ^ want_code[i];
    if (wrong < TRIES && !diff) return true;
    wrong++;
    vTaskDelay(pdMS_TO_TICKS(1000));
    return false;
}
/* Passt der Anfang der Datei zu diesem Gerät und dieser Firmware? */
static const char *check(const char *b, int n) {
    const esp_image_header_t *h = (const void *)b;
    const esp_app_desc_t *d = (const void *)(b + sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t));
    if (n < (int)(sizeof *h + sizeof(esp_image_segment_header_t) + sizeof *d) || h->magic != ESP_IMAGE_HEADER_MAGIC || h->chip_id != ESP_CHIP_ID_ESP32S3)
        return "Das ist keine Firmware für den Knopf.";
    if (d->magic_word != ESP_APP_DESC_MAGIC_WORD) return "Das ist die Komplettdatei. Bitte wähle die Datei mit „update“ im Namen.";
    if (strncmp(d->project_name, "knopf", sizeof d->project_name)) return "Das ist keine Firmware für den Knopf.";
    return NULL;
}
static int receive(httpd_req_t *r, char *b, int want) {
    int n = 0, idle = 0;
    while (n < want) {
        int k = httpd_req_recv(r, b + n, want - n);
        if (k == HTTPD_SOCK_ERR_TIMEOUT && ++idle < 4) continue;
        if (k <= 0) return -1;
        idle = 0;
        n += k;
    }
    return n;
}
/* Code und Dateianfang vorab prüfen: Bricht der Knopf erst beim Hochladen ab, sieht der Browser den Grund nicht */
static esp_err_t precheck(httpd_req_t *r) {
    if (busy) return refuse(r, "409 Conflict", "Es läuft schon ein Update.");
    char b[512];
    int n = r->content_len <= sizeof b ? receive(r, b, r->content_len) : -1;
    if (!code_ok(r)) return refuse(r, "403 Forbidden", wrong < TRIES ? "Der Code stimmt nicht." : "Zu viele falsche Codes. Bitte öffne das Update am Knopf neu.");
    const char *bad = n < 0 ? "Die Übertragung ist abgebrochen." : check(b, n);
    return bad ? refuse(r, "400 Bad Request", bad) : httpd_resp_sendstr(r, "ok");
}
static esp_err_t upload(httpd_req_t *r) {
    if (busy) return refuse(r, "409 Conflict", "Es läuft schon ein Update.");
    if (!code_ok(r)) return refuse(r, "403 Forbidden", wrong < TRIES ? "Der Code stimmt nicht." : "Zu viele falsche Codes. Bitte öffne das Update am Knopf neu.");
    const esp_partition_t *part = esp_ota_get_next_update_partition(NULL);
    size_t total = r->content_len, done = 0;
    if (!part || total < BLOCK || total > part->size) return refuse(r, "400 Bad Request", "Die Datei hat die falsche Größe.");
    char *b = malloc(BLOCK);
    if (!b) return refuse(r, "500 Internal Server Error", "Zu wenig Speicher. Bitte starte den Knopf neu.");
    busy = true;
    esp_ota_handle_t ota = 0;
    const char *bad = NULL;
    while (!bad && done < total) {
        int n = receive(r, b, total - done < BLOCK ? total - done : BLOCK);
        if (n < 0) bad = "Die Übertragung ist abgebrochen.";
        else if (!done && (bad = check(b, n))) break;
        else {
            if (!done) {
                if (prepare) prepare();
                if (esp_ota_begin(part, OTA_WITH_SEQUENTIAL_WRITES, &ota) != ESP_OK) { bad = "Der Speicher lässt sich nicht beschreiben."; break; }
            }
            if (esp_ota_write(ota, b, n) != ESP_OK) bad = "Das Schreiben ist fehlgeschlagen.";
            else done += n;
        }
    }
    free(b);
    if (bad) { if (ota) esp_ota_abort(ota); }
    /* esp_ota_end prüft die Prüfsumme der ganzen Datei */
    else if (esp_ota_end(ota) != ESP_OK) bad = "Die Datei ist beschädigt. Bitte lade sie neu herunter.";
    else if (esp_ota_set_boot_partition(part) != ESP_OK) bad = "Die neue Version lässt sich nicht aktivieren.";
    if (bad) { busy = false; return refuse(r, "400 Bad Request", bad); }
    ESP_LOGI(TAG, "%u Byte nach %s geschrieben", (unsigned)done, part->label);
    httpd_resp_set_type(r, "text/plain; charset=utf-8");
    httpd_resp_sendstr(r, "Fertig. Der Knopf startet jetzt mit der neuen Version.");
    xTaskCreate(restart, "restart", 2048, NULL, 5, NULL);
    return ESP_OK;
}

void update_register(httpd_handle_t srv) {
    httpd_register_uri_handler(srv, &(httpd_uri_t){.uri = "/update", .method = HTTP_GET, .handler = page});
    httpd_register_uri_handler(srv, &(httpd_uri_t){.uri = "/update", .method = HTTP_POST, .handler = upload});
    httpd_register_uri_handler(srv, &(httpd_uri_t){.uri = "/check", .method = HTTP_POST, .handler = precheck});
}
bool update_start(const char *code, void (*before)(void)) {
    update_stop();
    snprintf(want_code, sizeof want_code, "%s", code);
    prepare = before;
    wrong = 0;
    httpd_config_t hc = HTTPD_DEFAULT_CONFIG();
    hc.stack_size = 6144;
    hc.core_id = 0;
    hc.max_open_sockets = 3;
    hc.lru_purge_enable = true;
    hc.recv_wait_timeout = 10;
    if (httpd_start(&server, &hc) != ESP_OK) { server = NULL; return false; }
    httpd_register_uri_handler(server, &(httpd_uri_t){.uri = "/", .method = HTTP_GET, .handler = page});
    update_register(server);
    return true;
}
void update_stop(void) {
    if (server) httpd_stop(server);
    server = NULL;
}
bool update_busy(void) { return busy; }
bool update_locked(void) { return wrong >= TRIES; }

void update_keep(void) { if (!busy) esp_ota_mark_app_valid_cancel_rollback(); }
void update_confirm(bool connected) {
    static bool done;
    int64_t up = esp_timer_get_time() / 1000000;
    if (done || up < 20 || (!connected && up < 120)) return;
    done = true;
    update_keep();
}
