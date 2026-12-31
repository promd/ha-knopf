/* Home-Assistant-WebSocket-Protokoll, unabhängig von der Netzwerkschicht. Sperrt den Zustand selbst. */
#pragma once
#include "core.h"
typedef enum { HA_NOTHING, HA_READY, HA_DENIED, HA_CONFIG } ha_result_t;
void ha_reset(const char *token);                 /* vor jeder neuen Verbindung */
void ha_use_dashboard(const char *path, bool user_choice);   /* "" = keins, "lovelace" = Übersicht */
void ha_list_dashboards(void);
/* Verarbeitet eine vollständige Nachricht. HA_CONFIG: eine neue Konfiguration wurde übernommen. */
ha_result_t ha_handle(const char *json, size_t len, uint32_t now);
/* Nächste zu sendende Nachricht (Protokoll oder Befehl) oder NULL; der Aufrufer gibt sie frei. */
char *ha_next_message(uint32_t now);
void ha_dashboard(char *path, size_t size);       /* gerade genutztes Dashboard */
