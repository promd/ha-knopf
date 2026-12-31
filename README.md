# Knopf

Firmware für das **Waveshare ESP32-S3-Knob-Touch-LCD-1.8**. Sie macht aus dem Drehknopf mit rundem Display eine Fernbedienung für [Home Assistant](https://www.home-assistant.io) und einen Player für [Music Assistant](https://www.music-assistant.io).

![App-Menü, Rollo, Lichter, Markise, Heizung, Geräteliste und Solar](docs/bilder/geraete.png)

*English: Firmware that turns the Waveshare ESP32-S3-Knob-Touch-LCD-1.8 into a Home Assistant remote and a Music Assistant (Sendspin) player. The knob renders its interface from an ordinary Home Assistant dashboard, so no entities are compiled in. The user interface and the documentation are in German.*

## Was er kann

- **Oberfläche aus dem Dashboard:** Jede Ansicht eines Home-Assistant-Dashboards wird zur App, jede Karte zum Gerät. Änderungen kommen sofort an, ohne neue Firmware.
- **Geräte:** Rollos, Markisen, Lichter mit Farbrad und Effekten, Schalter, Klima, Sensoren, Skripte, Szenen, Schlösser und Media-Player.
- **Musik:** Der Knopf ist selbst ein Player mit 3,5-mm-Ausgang. Er zeigt Cover, Spektrum, Mediathek und Warteschlange und steuert auch Player in anderen Räumen.
- **Schutz vor Versehen:** Karten reagieren erst nach dem Antippen, Tore und Schlösser fragen nach.
- **Updates über WLAN** im Browser, mit Rückkehr zur alten Version nach einem Absturz.
- **Drehbare Anzeige** in 90°-Schritten.

![Menüpunkt Musik, Läuft gerade, Spektrum und Lautstärke](docs/bilder/musik.png)

## Loslegen

Die **[Anleitung](ANLEITUNG.md)** führt Schritt für Schritt durch Aufspielen, Einrichtung und Bedienung. Kurzfassung:

1. Schreibe [`firmware/knopf-v12-komplett-0x0.bin`](firmware/knopf-v12-komplett-0x0.bin) mit [esptool-js](https://espressif.github.io/esptool-js/) auf den **ESP32-S3** an Adresse **0x0**. Im Gerät steckt ein zweiter Chip, den du nicht beschreiben darfst.
2. Verbinde dich mit dem WLAN, das der Knopf anzeigt, und trage WLAN, Adresse von Home Assistant und einen Zugriffstoken ein.
3. Lege in Home Assistant ein Dashboard an, zum Beispiel nach [`examples/dashboard.yaml`](examples/dashboard.yaml), und wähle es am Knopf aus.

## Stand

Ein privates Bastelprojekt, das auf einem einzelnen Gerät entstanden ist. Getestet mit Home Assistant 2026.12 und Music Assistant 2.11.3. Es steht in keiner Verbindung zu Waveshare, Home Assistant oder Music Assistant. Das Aufspielen geschieht auf eigene Gefahr, sichere vorher die Originalfirmware.

## Selbst bauen

Nötig ist [ESP-IDF 5.5.5](https://docs.espressif.com/projects/esp-idf/en/v5.5.5/esp32s3/get-started/). Alle Bibliotheken liegen im Repo.

    export IDF_PATH=/pfad/zu/esp-idf
    ./build.sh

Heraus kommen `build/knopf.bin` für das Update über WLAN und `build/knopf-komplett.bin` für USB ab Adresse 0x0.

| Ordner | Inhalt |
| --- | --- |
| `components/core` | Zustand und Bedienlogik, Übersetzung des Dashboards, Protokoll von Home Assistant, Mediathek. Reines C |
| `components/ui` | Oberfläche in LVGL 9.4, läuft auch im Simulator |
| `components/board` | Display, Touch, Drehring, Vibration, Drehung |
| `components/net` | WLAN, Einrichtung, WebSocket, Update im Browser, Cover laden |
| `components/player` | Sendspin-Player, Tonausgabe über I2S, Bilder entpacken |
| `components/vendor` | Bibliotheken anderer, siehe [`THIRD_PARTY.md`](THIRD_PARTY.md) |
| `sim` | Simulator für den PC und Prüfungen der Logik |
| `tontest` | kleine Testfirmware für den Klinkenausgang |
| `tools` | erzeugt die Symbole und die Startsequenz des Displays |

**Simulator und Prüfungen** laufen unter Linux mit CMake und Ninja:

    cmake -G Ninja -B build-sim -DLV_BUILD_EXAMPLES=OFF -DLV_BUILD_DEMOS=OFF \
      -DCONFIG_LV_BUILD_EXAMPLES=OFF -DCONFIG_LV_BUILD_DEMOS=OFF \
      -DCJSON_DIR=$IDF_PATH/components/json/cJSON sim
    ninja -C build-sim test_core sim
    build-sim/test_core
    printf 'tap\nwait 700\nshot bild.ppm\n' | build-sim/sim examples/dashboard.json

Alle Befehle des Simulators stehen in `sim/sim.c`.

**QEMU:** Mit gesetztem `KNOPF_EMULATOR=1` und `-D "SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.emulator"` entsteht eine Variante ohne Display, I2C und I2S. Sie nutzt eine Netzwerkkarte statt WLAN und Tasten auf der Konsole, siehe `components/net/net.c`. Setze `KNOPF_TOKEN` nur für solche Testversionen, denn der Token steht danach in der Datei.

## Lizenz

Der eigene Code steht unter der [MIT-Lizenz](LICENSE).

Die Bibliotheken anderer behalten ihre eigenen Lizenzen, aufgeführt in [`THIRD_PARTY.md`](THIRD_PARTY.md).
