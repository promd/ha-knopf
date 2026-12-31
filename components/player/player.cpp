#include "player.h"
#include <atomic>
#include <cstdio>
#include <cstring>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include "cover.h"
#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mdns.h"
#include "music.h"
#include "nvs.h"
#include "sendspin/artwork_role.h"
#include "sendspin/client.h"
#include "sendspin/controller_role.h"
#include "sendspin/metadata_role.h"
#include "sendspin/player_role.h"
#include "sendspin/visualizer_role.h"
#include "sink.h"

using namespace sendspin;

static const char *TAG = "player";
static std::atomic<int> boost;
static std::atomic<bool> online, want_run, running;
static portMUX_TYPE code_lock = portMUX_INITIALIZER_UNLOCKED;
static char code[12], hostname[16];

static void set_code(const char *text) {
    portENTER_CRITICAL(&code_lock);
    strlcpy(code, text, sizeof code);
    portEXIT_CRITICAL(&code_lock);
}

/* Schlüssel und Kopplungen liegen im Einstellungsspeicher, damit sie Neustarts und Updates überstehen */
struct Store : SendspinPersistenceProvider {
    nvs_handle_t h = 0;
    Store() { if (nvs_open("sendspin", NVS_READWRITE, &h) != ESP_OK) h = 0; }
    ~Store() override { if (h) nvs_close(h); }
    static bool name(std::string_view key, char (&out)[16]) {
        if (key.size() >= sizeof out) return false;
        memcpy(out, key.data(), key.size());
        out[key.size()] = 0;
        return true;
    }
    std::optional<size_t> read_blob(std::string_view key, std::span<uint8_t> out) override {
        char k[16];
        size_t n = out.size();
        if (!h || !name(key, k) || nvs_get_blob(h, k, out.data(), &n) != ESP_OK) return std::nullopt;
        return n;
    }
    bool write_blob(std::string_view key, std::span<const uint8_t> data) override {
        char k[16];
        return h && name(key, k) && nvs_set_blob(h, k, data.data(), data.size()) == ESP_OK;
    }
    bool commit() override { return h && nvs_commit(h) == ESP_OK; }
};

struct Network : SendspinNetworkProvider {
    bool is_network_ready() override { return online; }
};

struct Events : SendspinClientListener {
    void on_pairing_code(std::string_view c, SendspinPairingCodeFormat f) override {
        if (f != SendspinPairingCodeFormat::DIGITS || c.size() != 6) return;
        char t[12];
        snprintf(t, sizeof t, "%.3s %.3s", c.data(), c.data() + 3);
        set_code(t);
        ESP_LOGI(TAG, "Kopplung laeuft, der Code steht auf dem Display");
#ifdef KNOPF_EMULATOR
        printf("KOPPLUNGSCODE %s\n", t);
#endif
    }
    void on_clear_pairing_code() override { set_code(""); }
    void on_paired(std::string_view) override { ESP_LOGI(TAG, "Mit Music Assistant gekoppelt"); }
    void on_pairing_aborted(std::string_view, SendspinPairAbortReason r) override { ESP_LOGW(TAG, "Kopplung abgebrochen, Grund %d", static_cast<int>(r)); }
#ifndef KNOPF_EMULATOR
    /* Schläft das WLAN zwischendurch, kommt der Ton nicht rechtzeitig und die Uhren laufen auseinander */
    void on_request_high_performance() override { esp_wifi_set_ps(WIFI_PS_NONE); }
    void on_release_high_performance() override { esp_wifi_set_ps(WIFI_PS_MIN_MODEM); }
#endif
};

struct Output : PlayerRoleListener {
    PlayerRole *role = nullptr;
    int64_t dirty = 0;
    uint8_t volume = 30;
    bool muted = false;

    size_t on_audio_output(std::span<const uint8_t> pcm, const AudioFormat &f, uint32_t timeout_ms) override {
        /* Angeboten ist nur dieses Format. Etwas anderes verwerfen wir, statt Lärm zu machen. */
        if (f.sample_rate != SINK_RATE || f.channels != 2 || f.bits_per_sample != 16) {
            role->notify_audio_played(pcm.size() / (f.channels * f.bits_per_sample / 8), SendspinClient::now_us());
            return pcm.size();
        }
        return sink_write(pcm.data(), pcm.size(), timeout_ms);
    }
    void on_stream_start() override { ESP_LOGI(TAG, "Wiedergabe beginnt"); }
    void on_stream_end() override { ESP_LOGI(TAG, "Wiedergabe endet"); }
    void on_volume_changed(uint8_t v) override {
        volume = v;
        dirty = esp_timer_get_time();
        apply();
        role->update_volume(v);
        show();
    }
    void show() {
        core_lock();
        music.volume = volume;
        core_unlock();
    }
    void on_mute_changed(bool m) override {
        muted = m;
        apply();
        role->update_muted(m);
    }
    void apply() { sink_volume(volume, muted, used = boost); }
    int used = 0;
    void load() {
        nvs_handle_t h;
        if (nvs_open("knopf", NVS_READONLY, &h) != ESP_OK) return;
        nvs_get_u8(h, "volume", &volume);
        nvs_close(h);
    }
    /* Erst speichern, wenn der Regler zur Ruhe gekommen ist: schont den Speicher und den Ton */
    void save_later() {
        if (!dirty || esp_timer_get_time() - dirty < 5000000) return;
        dirty = 0;
        nvs_handle_t h;
        if (nvs_open("knopf", NVS_READWRITE, &h) != ESP_OK) return;
        nvs_set_u8(h, "volume", volume);
        nvs_commit(h);
        nvs_close(h);
    }
};

/* Sperre für alles, was die Oberfläche liest */
struct Lock {
    Lock() { core_lock(); }
    ~Lock() { core_unlock(); }
};

struct Titles : MetadataRoleListener {
    static void set(char *to, size_t size, const std::optional<std::string_view> &v) { core_copy(to, size, v ? std::string(*v).c_str() : ""); }
    void on_track_metadata(const TrackMetadata &m) override {
        Lock l;
        set(music.title, sizeof music.title, m.title);
        set(music.artist, sizeof music.artist, m.artist);
    }
    void on_metadata_clear() override {
        Lock l;
        music.title[0] = music.artist[0] = 0;
    }
};

/* Drei Bilder im großen Speicher: eins wird entpackt, eins wartet auf seinen Zeitpunkt, eins ist zu sehen */
struct Covers : ArtworkRoleListener {
    uint16_t *work = nullptr, *next = nullptr, *front = nullptr;
    uint32_t light = 0, dark = 0;
    char title[sizeof music.title] = "";
    bool stale = false;
    int64_t since = 0;
    Covers() { for (uint16_t **p : {&work, &next, &front}) *p = static_cast<uint16_t *>(heap_caps_calloc(COVER * COVER, 2, MALLOC_CAP_SPIRAM)); }
    ~Covers() override {
        drop();
        for (uint16_t *p : {work, next, front}) heap_caps_free(p);
    }
    bool ok() const { return work && next && front; }
    void on_image_decode(uint8_t, const uint8_t *data, size_t len, SendspinImageFormat) override {
        int64_t t = esp_timer_get_time();
        if (!cover_decode(data, len, work)) { ESP_LOGW(TAG, "Cover nicht lesbar (%u Byte)", static_cast<unsigned>(len)); return; }
        uint32_t a, b;
        music_colors(work, &a, &b);
        ESP_LOGI(TAG, "Cover: %u Byte, %d ms", static_cast<unsigned>(len), static_cast<int>((esp_timer_get_time() - t) / 1000));
        Lock l;
        std::swap(work, next);
        light = a;
        dark = b;
        fresh = true;
    }
    void on_image_display(uint8_t, uint32_t) override {
        Lock l;
        stale = false;
        core_copy(title, sizeof title, music.title);
        if (!fresh) return;
        fresh = false;
        std::swap(next, front);
        music.cover = front;
        music.light = light;
        music.dark = dark;
        music.cover_rev++;
    }
    /* Kommt auch bei jeder Pause. Das Cover bleibt deshalb stehen, bis wirklich etwas anderes läuft. */
    void on_image_clear(uint8_t) override { stale = true; since = 0; }
    void tick(int64_t t) {
        if (!stale || !music.cover) return;
        if (music.title[0] && !strcmp(title, music.title)) { since = 0; return; }
        if (!since) since = t;
        else if (t - since > 1500000) { drop(); stale = false; }
    }
    void drop() {
        Lock l;
        if (!music.cover) return;
        music.cover = nullptr;
        music.light = 0xffffff;
        music.dark = 0x4fd1b5;
        music.cover_rev++;
    }
    bool fresh = false;
};

struct Bands : VisualizerRoleListener {
    void on_spectrum_bins(int64_t, std::span<const uint16_t> b, const VisualizerSpectrumConfig &) override { music_bands(b.data(), b.size()); }
    void on_visualizer_stream_end() override { for (auto &b : music.band) b = 0; }
};

static void on_played(uint32_t frames, int64_t end_us, void *role) {
    static_cast<PlayerRole *>(role)->notify_audio_played(frames, end_us);
}

static void announce(bool on) {
    if (!on) { mdns_service_remove("_sendspin", "_tcp"); return; }
    mdns_txt_item_t txt[] = {{"path", "/sendspin"}, {"name", "Knopf"}};
    esp_err_t r = mdns_service_add(hostname, "_sendspin", "_tcp", 8928, txt, 2);
    if (r != ESP_OK) ESP_LOGE(TAG, "mDNS-Dienst nicht angemeldet: %s", esp_err_to_name(r));
}

/* Zustand für die Anzeige übernehmen und Befehle vom Display ausführen */
static void sync(SendspinClient &client, ControllerRole &remote, MetadataRole &meta, Output &out) {
    music_cmd_t cmd;
    int volume;
    bool linked = client.is_paired() && client.is_connected();
    auto state = client.group_state().playback_state;
    bool play = false, skip = false;
    for (auto c : remote.get_controller_state().supported_commands) {
        play |= c == SendspinControllerCommand::PLAY;
        skip |= c == SendspinControllerCommand::NEXT;
    }
    {
        Lock l;
        cmd = music_take(&music);
        volume = music.volume;
        music.linked = linked;
        music.playing = linked && state == SendspinPlaybackState::PLAYING;
        music.can_play = linked && play;
        music.can_skip = linked && skip;
        music.pos = meta.get_track_progress_ms();
        music.len = meta.get_track_duration_ms();
    }
    switch (cmd) {
    case MC_VOLUME: out.on_volume_changed(volume); break;
    case MC_PLAY: remote.send_command({.command = SendspinControllerCommand::PLAY}); break;
    case MC_PAUSE: remote.send_command({.command = SendspinControllerCommand::PAUSE}); break;
    case MC_NEXT: remote.send_command({.command = SendspinControllerCommand::NEXT}); break;
    case MC_PREVIOUS: remote.send_command({.command = SendspinControllerCommand::PREVIOUS}); break;
    default: break;
    }
}

static void player_task(void *) {
    {
        SendspinClientConfig cfg;
        cfg.name = "Knopf";
        cfg.product_name = std::string("ESP32-S3-Knob-Touch-LCD-1.8 ") + hostname;   /* daran findet sich der Knopf in Home Assistant wieder */
        cfg.manufacturer = "Waveshare";
        cfg.software_version = esp_app_get_description()->version;
        cfg.pairing_code_out_channels = {SendspinPairingCodeChannel::DISPLAY};
        cfg.pairing_code_formats = {SendspinPairingCodeFormat::DIGITS};
        cfg.max_pairing_records = 5;
        cfg.httpd_psram_stack = true;
        cfg.protocol_task_psram_stack = true;

        auto client = std::make_unique<SendspinClient>(std::move(cfg));
        PlayerRoleConfig pc;
        pc.audio_formats = {{SendspinCodecFormat::FLAC, 2, SINK_RATE, 16}, {SendspinCodecFormat::PCM, 2, SINK_RATE, 16}};
        pc.psram_stack = true;
        pc.priority = 7;
        PlayerRole &role = client->add_player(std::move(pc));
        ControllerRole &remote = client->add_controller();
        MetadataRole &meta = client->add_metadata({.album_artist = false, .album = false, .artwork_url = false});
        ArtworkRoleConfig ac;
        ac.preferred_formats = {{.source = SendspinImageSource::ALBUM, .format = SendspinImageFormat::JPEG, .width = COVER, .height = COVER}};
        ac.psram_stack = true;
        VisualizerRoleConfig vc;
        vc.support.buffer_capacity = 96 * 1024;
        vc.stream.types = {VisualizerDataType::SPECTRUM};
        vc.stream.rate_max = 30;
        vc.stream.spectrum = VisualizerSpectrumConfig{.n_disp_bins = BANDS, .scale = VisualizerSpectrumScale::MEL, .f_min = 40, .f_max = 15000};
        vc.psram_stack = true;

        Store store;
        Network network;
        Events events;
        Output output;
        output.role = &role;
        output.load();
        output.apply();
        output.show();
        Titles titles;
        Covers covers;
        Bands bands;
        meta.set_listener(&titles);
        if (covers.ok()) client->add_artwork(std::move(ac)).set_listener(&covers);
        client->add_visualizer(std::move(vc)).set_listener(&bands);
        role.set_listener(&output);
        client->set_listener(&events);
        client->set_network_provider(&network);
        client->set_persistence_provider(&store);
        /* Nur gekoppelte Server dürfen abspielen: unpaired access bleibt aus */
        if (sink_start(on_played, &role) && client->start()) {
            role.update_volume(output.volume);
            announce(true);
            ESP_LOGI(TAG, "Bereit fuer Music Assistant, interner Speicher frei: %u", static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)));
            while (want_run) {
                client->loop();
                output.save_later();
                sync(*client, remote, meta, output);
                covers.tick(esp_timer_get_time());
                if (output.used != boost) output.apply();
                vTaskDelay(pdMS_TO_TICKS(10));
            }
            announce(false);
            client->stop();
        } else ESP_LOGE(TAG, "Player startet nicht");
        sink_stop();
        client.reset();
        Lock l;
        music.linked = music.playing = false;
        music.title[0] = 0;
        set_code("");
    }
    running = false;
    vTaskDelete(nullptr);
}

void player_start(const char *host) {
    static bool named;
    strlcpy(hostname, host, sizeof hostname);
    esp_log_level_set("sendspin.record_store", ESP_LOG_WARN);    /* schreibt sonst den Kopplungsschlüssel ins Protokoll */
    if (!named) {
        named = mdns_init() == ESP_OK;
        if (named) mdns_hostname_set(host);
        else ESP_LOGE(TAG, "mDNS startet nicht");
    }
    if (running) return;
    want_run = running = true;
    /* Der Stapel bleibt im internen Speicher, weil diese Task in den Flash schreibt */
    if (xTaskCreatePinnedToCore(player_task, "player", 8192, nullptr, 4, nullptr, 0) != pdPASS) running = false;
}
void player_set_network(bool ready) { online = ready; }
void player_stop(void) {
    want_run = false;
    while (running) vTaskDelay(pdMS_TO_TICKS(20));
}
void player_boost(int db) { boost = db < 0 ? 0 : db > 12 ? 12 : db; }
bool player_running(void) { return running; }
bool player_pairing_code(char *out, size_t size) {
    portENTER_CRITICAL(&code_lock);
    strlcpy(out, code, size);
    portEXIT_CRITICAL(&code_lock);
    return out[0] != 0;
}
