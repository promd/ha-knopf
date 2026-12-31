/* Update im Browser: Seite mit Dateiauswahl, die Datei landet im zweiten Programmspeicher */
#pragma once
#include <stdbool.h>
#include "esp_http_server.h"
/* Eigener Server im Heimnetz, geschützt durch den Code auf dem Display. before läuft vor dem ersten Schreiben. */
bool update_start(const char *code, void (*before)(void));
void update_stop(void);
bool update_busy(void);          /* Datei wird gerade übertragen */
bool update_locked(void);        /* zu viele falsche Codes */
/* Dieselben Seiten in der Einrichtung. Dort schützt schon das WLAN-Passwort. */
void update_register(httpd_handle_t srv);
/* Regelmäßig aufrufen: bestätigt eine neue Version, sobald sie sich bewährt hat. Sonst kommt beim Neustart die alte zurück. */
void update_confirm(bool connected);
void update_keep(void);          /* sofort bestätigen, vor einem gewollten Neustart */
