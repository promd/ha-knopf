/* Sendspin-Player für Music Assistant. Läuft unabhängig von Home Assistant. */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
/* Nach dem Start des WLANs aufrufen; host ist der Name im Netz (host.local). */
void player_start(const char *host);
void player_set_network(bool ready);
/* Anhalten und Speicher freigeben, zum Beispiel für ein Update. Wartet, bis alles steht. */
void player_stop(void);
bool player_running(void);
void player_boost(int db);                      /* Anhebung des Ausgangs, 0 bis 12 dB */
/* Kopplungscode, den der Nutzer in Music Assistant eintippt; false = gerade keiner */
bool player_pairing_code(char *out, size_t size);
#ifdef __cplusplus
}
#endif
