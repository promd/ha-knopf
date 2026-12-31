#include "net.h"
#include "art.h"
#include "cJSON.h"
#include "esp_crt_bundle.h"
#include "esp_event.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_websocket_client.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "ha_proto.h"
#include "media.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "player.h"
#include "setup.h"
#include "update.h"
#include "esp_mac.h"
#include "esp_random.h"
#ifdef KNOPF_EMULATOR
#include "esp_eth.h"
#endif
#include "ui.h"
#include <stdlib.h>
#include <string.h>

#define RX_MAX (512 * 1024)
static const char *TAG = "net";
static settings_t cfg;
static esp_websocket_client_handle_t ws;
static volatile bool have_ip, ready, denied, drop, new_config;
static char *rx;
static size_t rx_cap, rx_len;

static uint32_t now(void) { return esp_timer_get_time() / 1000; }

/* ---------- Home Assistant ---------- */

static bool send_text(char *s) {
    bool ok = s && esp_websocket_client_send_text(ws, s, strlen(s), pdMS_TO_TICKS(2000)) >= 0;
    if (s) memset(s, 0, strlen(s));
    free(s);
    return ok;
}
static void lost(void) {
    ready = false;
    rx_len = 0;
    core_lock();
    core_set_online(false);
    core_unlock();
}
static void on_message(void) {
    switch (ha_handle(rx, rx_len, now())) {
    case HA_READY:
        ready = true;
        ESP_LOGI(TAG, "Mit Home Assistant verbunden");
        break;
    case HA_DENIED: denied = true; ESP_LOGE(TAG, "Home Assistant lehnt den Zugriffstoken ab"); break;
    case HA_CONFIG: new_config = true; break;
    default: break;
    }
}
static void on_ws(void *arg, esp_event_base_t base, int32_t id, void *data) {
    esp_websocket_event_data_t *e = data;
    if (id == WEBSOCKET_EVENT_CONNECTED) { ha_reset(cfg.token); return; }
    if (id == WEBSOCKET_EVENT_DISCONNECTED || id == WEBSOCKET_EVENT_ERROR || id == WEBSOCKET_EVENT_CLOSED) { lost(); return; }
    if (id != WEBSOCKET_EVENT_DATA || e->op_code > 2) return;
    /* Nachrichten kommen in Stücken an, die erst zusammengesetzt werden */
    if (e->op_code == 1 && e->payload_offset == 0) rx_len = 0;
    size_t need = rx_len + e->data_len + 1;
    if (need > RX_MAX) { drop = true; return; }
    if (need > rx_cap) {
        char *p = heap_caps_realloc(rx, need + 8192, MALLOC_CAP_SPIRAM);
        if (!p) { drop = true; return; }
        rx = p;
        rx_cap = need + 8192;
    }
    memcpy(rx + rx_len, e->data_ptr, e->data_len);
    rx_len += e->data_len;
    rx[rx_len] = 0;
    if (e->fin && e->payload_offset + e->data_len >= e->payload_len) { on_message(); rx_len = 0; }
}

static void *psram(size_t n) { return heap_caps_malloc_prefer(n, 2, MALLOC_CAP_SPIRAM, MALLOC_CAP_DEFAULT); }

/* ---------- WLAN ---------- */

static void on_wifi(void *arg, esp_event_base_t base, int32_t id, void *data) {
    if (base == IP_EVENT && (id == IP_EVENT_STA_GOT_IP || id == IP_EVENT_ETH_GOT_IP)) have_ip = true;
    else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) esp_wifi_connect();
    else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        have_ip = false;
        ESP_LOGW(TAG, "WLAN getrennt, Grund %d", ((wifi_event_sta_disconnected_t *)data)->reason);
    }
}
void net_request_setup(void) {
    nvs_handle_t h;
    if (nvs_open("knopf", NVS_READWRITE, &h) == ESP_OK) { nvs_set_u8(h, "setup", 1); nvs_commit(h); nvs_close(h); }
    update_keep();
    esp_restart();
}
static bool take_setup_flag(void) {
    nvs_handle_t h;
    uint8_t f = 0;
    if (nvs_open("knopf", NVS_READWRITE, &h) != ESP_OK) return false;
    if (nvs_get_u8(h, "setup", &f) == ESP_OK) { nvs_erase_key(h, "setup"); nvs_commit(h); }
    nvs_close(h);
    return f;
}

#ifdef KNOPF_EMULATOR
/* QEMU kennt kein WLAN, aber eine einfache Netzwerkkarte */
static void ethernet_start(void) {
    /* Soviel internen Speicher belegt auf dem Gerät ungefähr das WLAN */
    for (int i = 0; i < 16; i++) heap_caps_malloc(4096, MALLOC_CAP_INTERNAL);
    esp_eth_mac_t *m = esp_eth_mac_new_openeth(&(eth_mac_config_t)ETH_MAC_DEFAULT_CONFIG());
    eth_phy_config_t pc = ETH_PHY_DEFAULT_CONFIG();
    pc.autonego_timeout_ms = 100;
    esp_eth_handle_t eth;
    ESP_ERROR_CHECK(esp_eth_driver_install(&(esp_eth_config_t)ETH_DEFAULT_CONFIG(m, esp_eth_phy_new_dp83848(&pc)), &eth));
    esp_netif_t *n = esp_netif_new(&(esp_netif_config_t)ESP_NETIF_DEFAULT_ETH());
    ESP_ERROR_CHECK(esp_netif_attach(n, esp_eth_new_netif_glue(eth)));
    esp_event_handler_register(IP_EVENT, IP_EVENT_ETH_GOT_IP, on_wifi, NULL);
    ESP_ERROR_CHECK(esp_eth_start(eth));
}
#endif

/* ---------- Update über WLAN ---------- */

#define UPDATE_MS 600000
static char update_code[8];
static uint32_t update_ms;
static volatile bool update_cancel;

static void open_update(void) {
    snprintf(update_code, sizeof update_code, "%06lu", (unsigned long)(esp_random() % 1000000));
    update_ms = now();
    update_cancel = false;
    if (!update_start(update_code, player_stop)) update_code[0] = 0;
}
static bool player_wanted(void) {
    nvs_handle_t h;
    uint8_t off = 0;
    if (nvs_open("knopf", NVS_READONLY, &h) == ESP_OK) { nvs_get_u8(h, "player_off", &off); nvs_close(h); }
    return !off;
}
static void save_player(bool on) {
    nvs_handle_t h;
    if (nvs_open("knopf", NVS_READWRITE, &h) == ESP_OK) { nvs_set_u8(h, "player_off", !on); nvs_commit(h); nvs_close(h); }
}
static int load_boost(void) {
    nvs_handle_t h;
    uint8_t db = 0;
    if (nvs_open("knopf", NVS_READONLY, &h) == ESP_OK) { nvs_get_u8(h, "boost", &db); nvs_close(h); }
    return db;
}
static void save_boost(int db) {
    nvs_handle_t h;
    if (nvs_open("knopf", NVS_READWRITE, &h) == ESP_OK) { nvs_set_u8(h, "boost", db); nvs_commit(h); nvs_close(h); }
}
static int load_rotation(void) {
    nvs_handle_t h;
    uint8_t q = 0;
    if (nvs_open("knopf", NVS_READONLY, &h) == ESP_OK) { nvs_get_u8(h, "rotate", &q); nvs_close(h); }
    return q;
}
static void save_rotation(int q) {
    nvs_handle_t h;
    if (nvs_open("knopf", NVS_READWRITE, &h) == ESP_OK) { nvs_set_u8(h, "rotate", q); nvs_commit(h); nvs_close(h); }
}
void net_hold(void) {
    char code[12];
    if (update_code[0]) update_cancel = true;
    else if (!player_pairing_code(code, sizeof code)) net_request_setup();
}

/* Es gibt nur eine Meldung zur Zeit: Das Update geht vor, dann die Kopplung, dann die Verbindung */
static void show_message(int link) {
    static char title[24], text[200], last[224];
    char code[12], all[sizeof last];
    title[0] = text[0] = 0;
    if (update_code[0]) {
        esp_netif_ip_info_t ip = {0};
        esp_netif_t *n = esp_netif_get_default_netif();
        if (n) esp_netif_get_ip_info(n, &ip);
        strcpy(title, "Update");
        if (update_busy()) strcpy(text, "Neue Version wird\nübertragen.\n\nBitte nicht ausschalten.");
        else snprintf(text, sizeof text, "Im Browser öffnen:\nhttp://" IPSTR "\n\nCode: %s\n\nHalten: abbrechen", IP2STR(&ip.ip), update_code);
    } else if (player_pairing_code(code, sizeof code)) {
        strcpy(title, code);
        strcpy(text, "Diesen Code in\nMusic Assistant eingeben");
    } else if (link) {
        strcpy(title, link == 3 ? "Token ungültig" : "Verbinde");
        strcpy(text, link == 3 ? "Home Assistant hat den\nZugriff abgelehnt.\n\nHalten: neu einrichten" : link == 1 ? "Suche dein WLAN\n\nHalten: Einrichtung" : "Suche Home Assistant\n\nHalten: Einrichtung");
    }
    snprintf(all, sizeof all, "%s\n%s", title, text);
    if (!strcmp(all, last)) return;
    strcpy(last, all);
    ui_message(title[0] ? title : NULL, text);
}

static void run(void *arg) {
    static char url[200], host[16];
    /* Der erste Zustand aller Geräte ist groß, sein JSON-Baum soll den internen Speicher nicht füllen */
    cJSON_InitHooks(&(cJSON_Hooks){.malloc_fn = psram, .free_fn = free});
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
#ifdef KNOPF_EMULATOR
    settings_load(&cfg);
    if (!settings_complete(&cfg)) {                 /* 10.0.2.2 ist aus QEMU gesehen dieser Rechner */
        strcpy(cfg.ssid, "qemu");
        strcpy(cfg.url, "http://10.0.2.2:8123");
        strcpy(cfg.token, "test");
    }
#ifdef KNOPF_TOKEN
    strcpy(cfg.token, KNOPF_TOKEN);
#endif
#else
    const wifi_init_config_t wc = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&wc));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    settings_load(&cfg);
#endif
    uint8_t mac[6];
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    snprintf(host, sizeof host, "knopf-%02x%02x", mac[4], mac[5]);
    strcpy(music_host, host);
    if (take_setup_flag() || !settings_complete(&cfg) || !settings_ws_url(cfg.url, url, sizeof url)) {
        setup_run(&cfg);
        vTaskDelete(NULL);
    }
    char path[64];
    settings_load_dashboard(path, sizeof path);
#ifdef KNOPF_EMULATOR
    if (!path[0]) strcpy(path, "knopf");
#endif
    char *cache = path[0] ? settings_load_cache() : NULL;
    if (cache) {                    /* letzte Konfiguration sofort zeigen */
        cJSON *j = cJSON_Parse(cache);
        core_lock();
        core_load_dashboard(j);
        core_unlock();
        cJSON_Delete(j);
        free(cache);
    }
    ha_use_dashboard(path, false);
    static char recent[300];
    settings_load_recent(recent, sizeof recent);
    core_lock();
    core_set_recent(recent);
    core_unlock();

#ifdef KNOPF_EMULATOR
    ethernet_start();
#else
    esp_netif_set_hostname(esp_netif_create_default_wifi_sta(), host);
    esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_wifi, NULL);
    esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_wifi, NULL);
    wifi_config_t w = {.sta = {.threshold.authmode = cfg.pass[0] ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN, .scan_method = WIFI_ALL_CHANNEL_SCAN, .sort_method = WIFI_CONNECT_AP_BY_SIGNAL}};
    memcpy(w.sta.ssid, cfg.ssid, strnlen(cfg.ssid, sizeof w.sta.ssid));
    memcpy(w.sta.password, cfg.pass, strnlen(cfg.pass, sizeof w.sta.password));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &w));
    ESP_ERROR_CHECK(esp_wifi_start());
#endif

    const esp_websocket_client_config_t c = {
        .uri = url, .task_core_id_set = true, .task_core_id = 0, .task_prio = 5, .task_stack = 8192, .buffer_size = 4096,
        .reconnect_timeout_ms = 3000, .network_timeout_ms = 8000, .enable_close_reconnect = true,
        .ping_interval_sec = 10, .pingpong_timeout_sec = 25, .keep_alive_enable = true,
        .crt_bundle_attach = esp_crt_bundle_attach,
    };
    ws = esp_websocket_client_init(&c);
    assert(ws);
    esp_websocket_register_events(ws, WEBSOCKET_EVENT_ANY, on_ws, NULL);

    bool started = false, rejected = false, player_on = player_wanted();
    int shown = 0, boost = load_boost();
    player_boost(boost);
    if (player_on) player_start(host);
    core_lock();
    core_set_player(player_on, boost);
    bool cached = core_app_count() > 0;
    core_unlock();
    uint32_t offline_since = now(), retry = offline_since;
    for (;; vTaskDelay(pdMS_TO_TICKS(15))) {
        uint32_t t = now();
#ifndef KNOPF_EMULATOR
        if (!have_ip && t - retry > 6000) { retry = t; esp_wifi_connect(); }
#endif
        player_set_network(have_ip);
        update_confirm(have_ip);
        if (have_ip) retry = t;
        if (have_ip) {                      /* ws://host:8123/api/websocket -> http://host:8123 */
            static char base[200];
            snprintf(base, sizeof base, "http%.*s", (int)(strstr(url, "/api/websocket") - url) - 2, url + 2);
            art_start(base);
        }
        if (have_ip && !started && !rejected) started = esp_websocket_client_start(ws) == ESP_OK;
        if (started && (denied || drop)) {
            /* Abgelehnt: anhalten, damit Home Assistant das Gerät nicht wegen vieler Fehlversuche sperrt */
            esp_websocket_client_stop(ws);
            lost();
            drop = false;
            if (denied) {
                rejected = true;                     /* der Player läuft weiter */
                denied = false;
            }
            started = false;
        }
        if (started && esp_websocket_client_is_connected(ws))
            for (char *m; (m = ha_next_message(t));) if (!send_text(m)) { drop = true; break; }
        if (ready) offline_since = t;
        core_lock();
        action_t act = core_take_action(path, sizeof path);
        if (act == ACT_SAVE_RECENT) core_get_recent(recent, sizeof recent);
        int rotation = core_rotation();
        core_unlock();
#ifdef KNOPF_EMULATOR
        extern bool board_shot_done;                /* Tasten statt Touch: u Update, p Player, h Halten, b Bild */
        int key = 0;
        static uint32_t key_ms;
        if (t - key_ms > 200) { key_ms = t; clearerr(stdin); key = getchar(); }
        switch (key) {
        case 'u': act = ACT_UPDATE; break;
        case 'p': act = ACT_PLAYER; break;
        case 'g': act = ACT_BOOST; break;
        case 'h': net_hold(); break;
        case 'r': core_lock(); core_set_rotation(core_rotation() + 1); core_unlock(); act = ACT_ROTATE; rotation = core_rotation(); break;
        case 'b': board_shot_done = false; break;
        case '+': case '-': case 't': case 'q': case '<': case '>': case 'd': case 'n':
            core_lock();
            if (key == 't') core_tap(t); else if (key == 'q') core_open_queue(t); else if (key == 'd') core_open_menu(); else if (key == 'n') core_music_tap(1);
            else if (key == '<' || key == '>') core_swipe(key == '>' ? 1 : -1); else core_turn(key == '+' ? 1 : -1, t);
            core_unlock();
            break;
        }
#endif
        if (act == ACT_SAVE_RECENT) settings_save_recent(recent);
        if (act == ACT_ROTATE) save_rotation(rotation);
        if (act == ACT_WIFI_SETUP) net_request_setup();
        else if (act == ACT_UPDATE) open_update();
        else if (act == ACT_PLAYER) {
            save_player(player_on = !player_on);
            if (player_on) player_start(host); else player_stop();
            core_lock();
            core_set_player(player_on, boost);
            core_unlock();
        }
        else if (act == ACT_BOOST) {
            save_boost(boost = boost >= 10 ? 0 : boost ? 10 : 6);
            player_boost(boost);
            core_lock();
            core_set_player(player_on, boost);
            core_unlock();
        }
        else if (act == ACT_LIST_DASHBOARDS) ha_list_dashboards();
        else if (act == ACT_USE_DASHBOARD) ha_use_dashboard(path, true);
        if (new_config) {
            new_config = false;
            char used[64];
            ha_dashboard(used, sizeof used);
            settings_save_dashboard(used);
            core_lock();
            char *dump = core_dump_dashboard();
            int apps = core_app_count(), ents = core_entity_count();
            core_unlock();
            if (dump) settings_save_cache(dump);
            free(dump);
            ESP_LOGI(TAG, "Dashboard geladen: %d Apps, %d Geraete", apps, ents);
        }
        if (update_code[0] && !update_busy() && (update_cancel || update_locked() || t - update_ms > UPDATE_MS)) {
            update_stop();
            update_code[0] = 0;
            if (player_on) player_start(host);
        }
        /* Mit gespeicherter Konfiguration erst bei längerem Ausfall zeigen, sonst sofort */
        shown = rejected ? 3 : ready ? 0 : shown > 0 || !cached || t - offline_since > 20000 ? (have_ip ? 2 : 1) : 0;
        if (ready) cached = true;
        core_lock();
        bool in_music = core_in_music() && media_is_own(core_nav()->source);     /* die Musik braucht Home Assistant nicht */
        core_unlock();
        show_message(in_music && have_ip ? 0 : shown);
    }
}

void net_start(void) {
    esp_err_t r = nvs_flash_init();
    if (r != ESP_OK) ESP_LOGW(TAG, "Einstellungsspeicher: %s", esp_err_to_name(r));
    if (r == ESP_ERR_NVS_NO_FREE_PAGES || r == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        r = nvs_flash_init();
    }
    ESP_ERROR_CHECK(r);
    core_lock();
    core_set_rotation(load_rotation());
    core_unlock();
    xTaskCreatePinnedToCore(run, "net", 8192, NULL, 4, NULL, 0);
}
