# Verwendete Arbeiten anderer

Die vollständigen Lizenztexte liegen im jeweiligen Ordner.

| Teil | Ordner | Lizenz |
| --- | --- | --- |
| [LVGL 9.4](https://github.com/lvgl/lvgl) mit den darin enthaltenen Bibliotheken | `components/vendor/lvgl` | MIT, Übersicht in `COPYRIGHTS.md` |
| [sendspin-cpp 0.10.0](https://github.com/Sendspin/sendspin-cpp) | `components/vendor/sendspin-cpp` | Apache 2.0 |
| [micro-flac](https://github.com/esphome-libs/micro-flac) | `components/vendor/esphome__micro-flac` | Apache 2.0 |
| [noise-c](https://github.com/esphome/noise-c) | `components/vendor/esphome__noise-c` | MIT |
| [libsodium](https://github.com/esphome/libsodium-esphome) | `components/vendor/esphome__libsodium` | MIT und ISC |
| [ArduinoJson](https://github.com/bblanchon/ArduinoJson) | `components/vendor/bblanchon__arduinojson` | MIT |
| [mDNS](https://github.com/espressif/esp-protocols), [WebSocket-Client](https://github.com/espressif/esp-protocols) und [ST77916-Treiber](https://github.com/espressif/esp-iot-solution) von Espressif | `components/vendor/mdns`, `esp_websocket_client`, `esp_lcd_st77916` | Apache 2.0 |
| Schrift [Outfit](https://github.com/Outfitio/Outfit-Fonts) | `assets`, umgewandelt in `components/ui/fonts` | SIL OFL 1.1, `assets/OFL.txt` |
| Startsequenz des Displays aus der Python-Tabelle von [ESPHome](https://github.com/esphome/esphome) | `components/board/lcd_init.h` | MIT |

In sendspin-cpp ist `CMakeLists.txt` an die Ordnernamen dieses Projekts angepasst, sonst ist der Code unverändert.

Die fertigen Dateien in `firmware` enthalten außerdem [ESP-IDF](https://github.com/espressif/esp-idf) (Apache 2.0) und die dort mitgelieferten Bibliotheken.
