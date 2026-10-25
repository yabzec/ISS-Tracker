#include "net.h"
#include "config.h"
#include <WiFi.h>
#include <HTTPClient.h>
#include <esp_sntp.h>
#include <time.h>

bool timeIsValid() {
  return time(nullptr) > 1700000000;  // qualsiasi data dopo nov 2023
}

bool wifiConnect(uint32_t timeoutMs) {
  WiFi.persistent(false);  // evita scritture in flash a ogni connessione
  WiFi.setHostname(HOSTNAME);
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  const uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED) {
    if (millis() - t0 > timeoutMs) return false;
    delay(100);
  }
  return true;
}

void wifiOff() {
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
}

bool syncTime(uint32_t timeoutMs) {
  // L'orologio può già essere "valido" (mantenuto dall'RTC), quindi non basta
  // controllare time(): serve lo stato effettivo della sincronizzazione SNTP.
  configTzTime(LOCAL_TZ, NTP_SERVER);
  const uint32_t t0 = millis();
  while (sntp_get_sync_status() != SNTP_SYNC_STATUS_COMPLETED) {
    if (millis() - t0 > timeoutMs) return false;
    delay(100);
  }
  return true;
}

static bool tleChecksumOk(const String& l) {
  if (l.length() < 69) return false;
  int sum = 0;
  for (int i = 0; i < 68; i++) {
    const char c = l[i];
    if (isdigit(c)) sum += c - '0';
    else if (c == '-') sum += 1;
  }
  return (sum % 10) == (l[68] - '0');
}

bool fetchTle(char* line1, char* line2, size_t len) {
  HTTPClient http;
  http.setTimeout(10000);
  if (!http.begin(TLE_URL)) return false;

  const int code = http.GET();
  if (code != HTTP_CODE_OK) {
    http.end();
    return false;
  }
  const String body = http.getString();
  http.end();

  String l1, l2;
  int start = 0;
  while (start < (int)body.length()) {
    int end = body.indexOf('\n', start);
    if (end < 0) end = body.length();
    String line = body.substring(start, end);
    line.trim();
    if (line.startsWith("1 ")) l1 = line;
    else if (line.startsWith("2 ")) l2 = line;
    start = end + 1;
  }

  if (!tleChecksumOk(l1) || !tleChecksumOk(l2)) return false;
  strlcpy(line1, l1.c_str(), len);
  strlcpy(line2, l2.c_str(), len);
  return true;
}

bool notifyLowBattery(uint8_t percent, uint32_t mv) {
  HTTPClient http;
  http.setTimeout(10000);
  if (!http.begin(HA_BASE_URL "/api/webhook/" HA_WEBHOOK_ID)) return false;
  http.addHeader("Content-Type", "application/json");
  char body[48];
  snprintf(body, sizeof body, "{\"battery\":%u,\"mv\":%lu}", percent, (unsigned long)mv);
  // HA risponde 200 anche se il webhook_id non esiste: conferma solo che HA è raggiungibile.
  const int code = http.POST(body);
  http.end();
  return code == HTTP_CODE_OK;
}
