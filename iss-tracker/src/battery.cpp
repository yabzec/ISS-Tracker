#include "battery.h"
#include "config.h"

uint32_t batteryMilliVolts() {
  uint32_t sum = 0;
  for (int i = 0; i < 16; i++) sum += analogReadMilliVolts(PIN_BAT_ADC);
  return (uint32_t)((sum / 16) * BAT_DIVIDER);
}

// Curva di scarica LiPo tipica: la tensione non scende in modo lineare,
// quindi una semplice proporzione 3.3-4.2V darebbe percentuali sballate.
uint8_t batteryPercent(uint32_t mv) {
  static const uint16_t curve[][2] = {
    {4200, 100}, {4100, 90}, {4000, 78}, {3900, 64}, {3800, 50},
    {3750, 40},  {3700, 28}, {3650, 18}, {3600, 10}, {3500, 5}, {3400, 0},
  };
  const size_t n = sizeof(curve) / sizeof(curve[0]);
  if (mv >= curve[0][0]) return 100;
  if (mv <= curve[n - 1][0]) return 0;
  for (size_t i = 1; i < n; i++) {
    if (mv >= curve[i][0]) {
      const float t = float(mv - curve[i][0]) / float(curve[i - 1][0] - curve[i][0]);
      return curve[i][1] + t * (curve[i - 1][1] - curve[i][1]);
    }
  }
  return 0;
}
