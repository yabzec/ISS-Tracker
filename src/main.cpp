#include <Arduino.h>
#include <SPI.h>
#include <Sgp4.h>
#include <esp_sleep.h>
#include <math.h>
#include <time.h>

#include "config.h"
#include "net.h"
#include "battery.h"
#include "ui.h"
#include "ota.h"

// La RAM normale si azzera a ogni deep sleep: questi valori sopravvivono nella RTC RAM.
RTC_DATA_ATTR char rtcTle1[70];
RTC_DATA_ATTR char rtcTle2[70];
RTC_DATA_ATTR bool rtcHasTle = false;
RTC_DATA_ATTR time_t rtcLastTle = 0;
RTC_DATA_ATTR time_t rtcLastNtp = 0;
RTC_DATA_ATTR time_t rtcLastNetTry = 0;
RTC_DATA_ATTR uint32_t rtcWakeCount = 0;
RTC_DATA_ATTR bool rtcLowBatSent = false;
RTC_DATA_ATTR time_t rtcLastAlertTry = 0;

static const int TRACK_PAST_MIN = -30;
static const int TRACK_FUTURE_MIN = 60;
static const int TRACK_STEP_MIN = 2;
static const size_t TRACK_MAX = (TRACK_FUTURE_MIN - TRACK_PAST_MIN) / TRACK_STEP_MIN + 1;

static const double EARTH_RADIUS_KM = 6371.0;
static const double EARTH_MU = 398600.4418;  // km^3/s^2
static const time_t TLE_STALE_S = 3 * 24 * 3600;

[[noreturn]] static void goToSleep(uint32_t seconds) {
  uiSleep();
  wifiOff();
  const uint64_t target = (uint64_t)seconds * 1000000ULL;
  const uint64_t elapsed = (uint64_t)millis() * 1000ULL;
  esp_sleep_enable_timer_wakeup(target > elapsed + 1000000ULL ? target - elapsed : target);
  esp_deep_sleep_start();
  while (true) {}
}

static void updateNetworkIfNeeded(bool lowBatAlert, uint8_t batPct, uint32_t batMv) {
  const time_t now = time(nullptr);
  const bool needNtp = !timeIsValid() || now - rtcLastNtp > NTP_INTERVAL_S;
  const bool needTle = !rtcHasTle || now - rtcLastTle > TLE_INTERVAL_S;

  // Se i dati attuali sono ancora usabili e la rete è giù, non sprecare batteria
  // riprovando a ogni risveglio.
  const bool usable = timeIsValid() && rtcHasTle;
  const bool doSync = (needNtp || needTle) && !(usable && now - rtcLastNetTry < NET_RETRY_S);
  // L'avviso batteria non aspetta la sessione periodica: primo tentativo subito,
  // poi (se la rete è giù) al massimo uno ogni NET_RETRY_S.
  const bool doAlert = lowBatAlert && (rtcLastAlertTry == 0 || now - rtcLastAlertTry >= NET_RETRY_S);
  if (!doSync && !doAlert) return;
  if (doSync) rtcLastNetTry = now;
  if (doAlert) rtcLastAlertTry = now;

  if (!wifiConnect()) {
    wifiOff();
    return;
  }
  if (syncTime()) rtcLastNtp = time(nullptr);
  if (needTle && timeIsValid() && fetchTle(rtcTle1, rtcTle2, sizeof rtcTle1)) {
    rtcHasTle = true;
    rtcLastTle = time(nullptr);
  }
  if (lowBatAlert && notifyLowBattery(batPct, batMv)) rtcLowBatSent = true;
  wifiOff();
}

static double orbitalSpeedKmh(double altKm) {
  // Velocità di un'orbita circolare: per la ISS (eccentricità ~0.0005) l'errore è trascurabile.
  return sqrt(EARTH_MU / (EARTH_RADIUS_KM + altKm)) * 3600.0;
}

void setup() {
  rtcWakeCount++;
  setenv("TZ", LOCAL_TZ, 1);
  tzset();

  const bool coldBoot = esp_sleep_get_wakeup_cause() != ESP_SLEEP_WAKEUP_TIMER;
  SPI.begin(PIN_EPD_SCK, -1, PIN_EPD_MOSI, -1);  // MISO non usato: GPIO9 (BOOT) resta libero
  uiBegin(coldBoot);

  // Letta prima di accendere il WiFi: sotto carico la tensione cala e falsa la misura.
  const uint32_t mv = batteryMilliVolts();
  // mv < 1000: nessuna batteria collegata (solo USB), si prosegue normalmente
  const bool hasBattery = mv > 1000;
  if (hasBattery && mv < BAT_EMPTY_MV) {
    uiDrawMessage("Batteria scarica", "Ricarica tramite USB-C");
    goToSleep(3600);
  }
  const uint8_t batPct = batteryPercent(mv);
  if (hasBattery && batPct >= BAT_LOW_RESET_PCT) {
    rtcLowBatSent = false;
    rtcLastAlertTry = 0;
  }
  const bool lowBatAlert = hasBattery && batPct < BAT_LOW_PCT && !rtcLowBatSent;

  updateNetworkIfNeeded(lowBatAlert, batPct, mv);
  if (!rtcHasTle || !timeIsValid()) {
    uiDrawMessage("Nessuna rete", "Controlla il WiFi, riprovo tra 10 min");
    goToSleep(10 * 60);
  }

  // twoline2rv() modifica le stringhe che riceve: si lavora su copie per non
  // corrompere il TLE salvato in RTC RAM.
  char l1[130], l2[130];
  strlcpy(l1, rtcTle1, sizeof l1);
  strlcpy(l2, rtcTle2, sizeof l2);

  Sgp4 sat;
  sat.site(HOME_LAT, HOME_LON, HOME_ALT_M);
  sat.init("ISS", l1, l2);

  const time_t now = time(nullptr);

  TrackPoint track[TRACK_MAX];
  size_t n = 0;
  for (int m = TRACK_PAST_MIN; m <= TRACK_FUTURE_MIN; m += TRACK_STEP_MIN) {
    if (m == 0) continue;
    sat.findsat((unsigned long)(now + m * 60));
    int16_t x, y;
    if (latLonToMap(sat.satLat, sat.satLon, x, y)) track[n++] = {x, y, m > 0};
  }

  // L'ultimo findsat deve essere su "adesso": visible() usa la data dell'ultimo calcolo.
  sat.findsat((unsigned long)now);
  bool siteNotDark;
  double deltaPhi;
  const int16_t lit = sat.visible(siteNotDark, deltaPhi);

  IssState s;
  s.lat = sat.satLat;
  s.lon = sat.satLon;
  s.altKm = sat.satAlt;
  s.speedKmh = orbitalSpeedKmh(sat.satAlt);
  s.sunlit = lit > 0;
  // satVis > 0: ISS sopra l'orizzonte di casa, illuminata, e a casa è buio
  s.visibleFromHome = sat.satVis > 0 && sat.satEl > 10.0;

  const bool fullRefresh = coldBoot || (rtcWakeCount % FULL_REFRESH_EVERY == 0);
  const bool staleTle = now - rtcLastTle > TLE_STALE_S;

  uiDrawMain(s, track, n, batPct, now, staleTle, fullRefresh);
  if (coldBoot) otaListen(OTA_WINDOW_S * 1000UL);
  goToSleep(UPDATE_INTERVAL_S);
}

void loop() {}
