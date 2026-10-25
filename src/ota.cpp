#include "ota.h"
#include "config.h"
#include "net.h"
#include <ArduinoOTA.h>

void otaListen(uint32_t windowMs) {
  if (!wifiConnect()) return;
  ArduinoOTA.setHostname(HOSTNAME);
  ArduinoOTA.setPassword(OTA_PASSWORD);
  ArduinoOTA.begin();
  // handle() resta bloccata per tutto l'upload e a fine scrittura riavvia il chip.
  const uint32_t t0 = millis();
  while (millis() - t0 < windowMs) {
    ArduinoOTA.handle();
    delay(10);
  }
  ArduinoOTA.end();
}
