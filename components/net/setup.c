/* Einrichtung: eigenes, verschlüsseltes WLAN mit zufälligem Passwort und ein Formular im Browser */
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_random.h"
#include "esp_system.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "settings.h"
#include "setup.h"
#include "ui.h"
#include "update.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static settings_t cfg;
static const char HEAD[] =
    "<!doctype html><html lang=de><meta charset=utf-8><meta name=viewport content='width=device-width'><title>Knopf einrichten</title>"
    "<style>body{font:16px system-ui;background:#10202b;color:#fff;max-width:28rem;margin:2rem auto;padding:0 1rem}"
    "label{display:block;margin:1rem 0 .3rem}input{width:100%;box-sizing:border-box;padding:.7rem;border:1px solid #3a4f5c;border-radius:.6rem;background:#17252e;color:#fff;font:inherit}"
    "small{color:#b9c8d1}button{margin:1.5rem 0;width:100%;padding:.9rem;border:0;border-radius:2rem;background:#6cc3f5;color:#10202b;font:600 1rem system-ui}</style>";

static void field(httpd_req_t *r, const char *label, const char *name, const char *value, const char *type, const char *hint) {
    static char esc[700], out[1200];
    html_escape(value, esc, sizeof esc);
    snprintf(out, sizeof out, "<label for=%s>%s</label><input id=%s name=%s type=%s value=\"%s\" autocomplete=off autocapitalize=off spellcheck=false><small>%s</small>", name, label, name, name, type, esc, hint);
    httpd_resp_sendstr_chunk(r, out);
}
static esp_err_t page(httpd_req_t *r) {
    httpd_resp_set_type(r, "text/html; charset=utf-8");
    httpd_resp_sendstr_chunk(r, HEAD);
    httpd_resp_sendstr_chunk(r, "<h1>Knopf einrichten</h1><form method=post action=/save>");
    field(r, "WLAN-Name (2,4 GHz)", "ssid", cfg.ssid, "text", "");
    field(r, "WLAN-Passwort", "pass", "", "password", cfg.pass[0] ? "Leer lassen, um das gespeicherte zu behalten." : "");
    field(r, "Adresse von Home Assistant", "url", cfg.url, "text", "Zum Beispiel http://192.168.1.10:8123");
    field(r, "Zugriffstoken", "token", "", "password", cfg.token[0] ? "Leer lassen, um den gespeicherten zu behalten." : "Langlebiger Zugriffstoken des eigenen Benutzers für den Knopf.");
    httpd_resp_sendstr_chunk(r, "<button>Speichern und verbinden</button></form><p><a style='color:#6cc3f5' href=/update>Firmware aktualisieren</a></p></html>");
    return httpd_resp_sendstr_chunk(r, NULL);
}
static void restart(void *arg) { vTaskDelay(pdMS_TO_TICKS(1500)); update_keep(); esp_restart(); }

static esp_err_t answer(httpd_req_t *r, const char *title, const char *text) {
    httpd_resp_set_type(r, "text/html; charset=utf-8");
    httpd_resp_sendstr_chunk(r, HEAD);
    httpd_resp_sendstr_chunk(r, title);
    httpd_resp_sendstr_chunk(r, text);
    return httpd_resp_sendstr_chunk(r, NULL);
}
static esp_err_t save(httpd_req_t *r) {
    if (r->content_len > 4096) return httpd_resp_send_err(r, HTTPD_400_BAD_REQUEST, "Zu lang");
    char *b = calloc(1, r->content_len + 1);
    if (!b) return ESP_ERR_NO_MEM;
    int idle = 0;
    for (size_t n = 0; n < r->content_len;) {
        int k = httpd_req_recv(r, b + n, r->content_len - n);
        if (k == HTTPD_SOCK_ERR_TIMEOUT && ++idle < 4) continue;
        if (k <= 0) { free(b); return ESP_FAIL; }
        n += k;
    }
    settings_t s = cfg;
    char secret[320], ws[200];
    bool ok = form_field(b, "ssid", s.ssid, sizeof s.ssid) && form_field(b, "url", s.url, sizeof s.url);
    ok = ok && form_field(b, "pass", secret, sizeof s.pass);
    if (ok && (secret[0] || strcmp(s.ssid, cfg.ssid))) strcpy(s.pass, secret);
    ok = ok && form_field(b, "token", secret, sizeof s.token);
    if (ok && secret[0]) strcpy(s.token, secret);
    memset(secret, 0, sizeof secret);
    memset(b, 0, r->content_len);
    free(b);
    if (!ok || !settings_complete(&s) || !settings_ws_url(s.url, ws, sizeof ws))
        return answer(r, "<h1>Das hat nicht geklappt</h1>", "<p>Bitte WLAN-Name, Adresse und Zugriffstoken pr&uuml;fen. Die Adresse sieht zum Beispiel so aus: http://192.168.1.10:8123</p><p><a style='color:#6cc3f5' href=/>Zur&uuml;ck</a></p>");
    if (!settings_save(&s)) return httpd_resp_send_err(r, HTTPD_500_INTERNAL_SERVER_ERROR, "Speichern fehlgeschlagen");
    answer(r, "<h1>Gespeichert</h1>", "<p>Der Knopf startet neu und verbindet sich. Du kannst dieses Fenster schlie&szlig;en.</p>");
    xTaskCreate(restart, "restart", 2048, NULL, 5, NULL);
    return ESP_OK;
}

void setup_run(const settings_t *current) {
    cfg = *current;
    /* Über dieses WLAN gehen Passwort und Token: 10 Zeichen aus 32 halten auch einem Mitschnitt stand. Ohne 0/o und 1/l. */
    char pass[11] = "";
    for (int i = 0; i < 10; i++) pass[i] = "abcdefghijkmnpqrstuvwxyz23456789"[esp_random() % 32];
    uint8_t mac[6];
    esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP);
    wifi_config_t w = {.ap = {.authmode = WIFI_AUTH_WPA2_PSK, .max_connection = 2, .channel = 6}};
    w.ap.ssid_len = snprintf((char *)w.ap.ssid, sizeof w.ap.ssid, "Knopf-%02X%02X", mac[4], mac[5]);
    strcpy((char *)w.ap.password, pass);
    esp_netif_create_default_wifi_ap();
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_AP));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &w));
    ESP_ERROR_CHECK(esp_wifi_start());
    httpd_handle_t srv;
    httpd_config_t hc = HTTPD_DEFAULT_CONFIG();
    hc.stack_size = 8192;
    hc.core_id = 0;
    ESP_ERROR_CHECK(httpd_start(&srv, &hc));
    httpd_register_uri_handler(srv, &(httpd_uri_t){.uri = "/", .method = HTTP_GET, .handler = page});
    httpd_register_uri_handler(srv, &(httpd_uri_t){.uri = "/save", .method = HTTP_POST, .handler = save});
    update_register(srv);
    char t[160];
    snprintf(t, sizeof t, "WLAN: %s\nPasswort: %s\n\nDann im Browser öffnen:\nhttp://192.168.4.1", (char *)w.ap.ssid, pass);
    ui_message("Einrichtung", t);
    for (int i = 0; i < 30; i++) { update_confirm(true); vTaskDelay(pdMS_TO_TICKS(1000)); }
}
