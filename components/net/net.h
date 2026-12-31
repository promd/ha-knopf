/* WLAN, Einrichtung und Verbindung zu Home Assistant */
#pragma once
#include <stdbool.h>
void net_start(void);
void net_request_setup(void);     /* Neustart in die Einrichtung, aus jeder Task */
void net_hold(void);              /* langes Halten auf einer Meldung */
