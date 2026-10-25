#pragma once
#include <Arduino.h>
#include <time.h>

struct IssState {
  double lat, lon, altKm, speedKmh;
  bool sunlit;
  bool visibleFromHome;
};

struct TrackPoint {
  int16_t x, y;
  bool future;
};

void uiBegin(bool coldBoot);
void uiDrawMain(const IssState& s, const TrackPoint* track, size_t n,
                uint8_t batPct, time_t now, bool staleTle, bool fullRefresh);
void uiDrawMessage(const char* title, const char* line);
void uiSleep();
bool latLonToMap(double lat, double lon, int16_t& x, int16_t& y);
