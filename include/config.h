#pragma once

// ---------- Pin (Seeed XIAO ESP32-C3) ----------
// GPIO9 (pulsante BOOT) e GPIO2/8 sono strapping pin: BUSY non va su GPIO9,
// altrimenti il display può mandare la scheda in modalità download all'avvio.
#define PIN_EPD_SCK   8   // D8
#define PIN_EPD_MOSI  10  // D10  (DIN / SDA sul modulo)
#define PIN_EPD_CS    3   // D1
#define PIN_EPD_DC    4   // D2
#define PIN_EPD_RST   5   // D3
#define PIN_EPD_BUSY  6   // D4
#define PIN_BAT_ADC   2   // D0 / A0, centro del partitore

// Partitore 470k / 470k -> rapporto 2
#define BAT_DIVIDER   2.0f
#define BAT_EMPTY_MV  3400   // sotto questa soglia: schermata "batteria scarica" e sleep permanente
#define BAT_LOW_PCT       10  // sotto: notifica a Home Assistant (una volta)
#define BAT_LOW_RESET_PCT 20  // sopra: avviso riarmato (batteria ricaricata)

// ---------- Temporizzazioni (secondi) ----------
#define UPDATE_INTERVAL_S   (5 * 60)      // ogni quanto ridisegnare
#define NTP_INTERVAL_S      (2 * 3600)    // l'RTC interno deriva: risincronizza spesso
#define TLE_INTERVAL_S      (24 * 3600)   // orbita aggiornata una volta al giorno
#define NET_RETRY_S         (60 * 60)     // se la rete fallisce, non riprovare prima di 1h
#define FULL_REFRESH_EVERY  12            // un refresh completo ogni N, gli altri parziali (anti-ghosting)

// ---------- Posizione di casa (per "visibile da casa" e marker sulla mappa) ----------
// HOME_LAT e HOME_LON sono in secrets.h
#define HOME_ALT_M   5
#define SHOW_HOME    1

#define LOCAL_TZ     "CET-1CEST,M3.5.0,M10.5.0/3"   // Europe/Rome

// ---------- Mappa (deve combaciare con tools/gen_map.py) ----------
#define MAP_W        250
#define MAP_H        100
#define MAP_LAT_TOP     80.0
#define MAP_LAT_BOTTOM -64.0

// Home Assistant scarica il TLE da Celestrak e lo serve in HTTP da /config/www:
// così il firmware non ha bisogno di TLS.
#define HA_BASE_URL "http://server.home.arpa:8123"
#define TLE_URL     HA_BASE_URL "/local/iss_tle.txt"
#define NTP_SERVER "pool.ntp.org"

// Nome DHCP/OTA del tracker. Dopo un RESET resta in ascolto per l'OTA per
// OTA_WINDOW_S secondi (vedi tools/ota.sh); i risvegli da timer non lo fanno.
#define HOSTNAME     "iss-tracker"
#define OTA_WINDOW_S 60

#include "secrets.h"
