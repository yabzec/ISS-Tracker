#include "ui.h"
#include "config.h"
#include "world_map.h"
#include <GxEPD2_BW.h>
#include <math.h>

static GxEPD2_BW<GxEPD2_213_B74, GxEPD2_213_B74::HEIGHT> display(
    GxEPD2_213_B74(PIN_EPD_CS, PIN_EPD_DC, PIN_EPD_RST, PIN_EPD_BUSY));

static const int SCREEN_W = 250;
static const int SCREEN_H = 122;
static const int ROW1_Y = MAP_H + 3;
static const int ROW2_Y = MAP_H + 13;

// Il refresh parziale aggiorna solo i pixel diversi dall'immagine "precedente"
// che il controller tiene in RAM, ma al risveglio dal deep sleep quella RAM è
// persa e i vecchi pixel neri resterebbero a schermo. Si disegna quindi in un
// canvas in RTC RAM e al risveglio lo si ricarica come immagine precedente.
class RtcCanvas : public GFXcanvas1 {
 public:
  RtcCanvas(uint8_t* buf, uint16_t w, uint16_t h) : GFXcanvas1(w, h, false) { buffer = buf; }
};

RTC_DATA_ATTR static uint8_t rtcFrame[(SCREEN_W + 7) / 8 * SCREEN_H];
RTC_DATA_ATTR static bool rtcFrameValid = false;
static RtcCanvas canvas(rtcFrame, SCREEN_W, SCREEN_H);

// Nel canvas bit a 1 = GxEPD_WHITE (0xFFFF), bit a 0 = GxEPD_BLACK (0x0000).
static void drawCanvas() {
  display.drawBitmap(0, 0, rtcFrame, SCREEN_W, SCREEN_H, GxEPD_WHITE, GxEPD_BLACK);
}

static void present(bool fullRefresh) {
  if (fullRefresh || !rtcFrameValid) display.setFullWindow();
  else display.setPartialWindow(0, 0, display.width(), display.height());
  display.firstPage();
  do drawCanvas();
  while (display.nextPage());
  rtcFrameValid = true;
}

void uiBegin(bool coldBoot) {
  display.init(0, coldBoot, 2, false);
  display.setRotation(1);  // orizzontale, 250x122
  if (coldBoot) {
    rtcFrameValid = false;
  } else if (rtcFrameValid) {
    display.setFullWindow();
    display.firstPage();
    do drawCanvas();
    while (display.nextPageToPrevious());
  }
  canvas.setTextColor(GxEPD_BLACK);
  canvas.setTextSize(1);
}

void uiSleep() {
  display.hibernate();
}

bool latLonToMap(double lat, double lon, int16_t& x, int16_t& y) {
  lon = fmod(lon + 540.0, 360.0) - 180.0;
  if (lat > MAP_LAT_TOP || lat < MAP_LAT_BOTTOM) return false;
  x = (int16_t)((lon + 180.0) / 360.0 * MAP_W);
  y = (int16_t)((MAP_LAT_TOP - lat) / (MAP_LAT_TOP - MAP_LAT_BOTTOM) * MAP_H);
  if (x >= MAP_W) x = MAP_W - 1;
  return true;
}

// Ogni elemento ha un alone bianco: resta leggibile sia sull'oceano sia sulle terre retinate.
static void drawTrackDot(const TrackPoint& p) {
  if (p.future) {
    canvas.fillRect(p.x - 2, p.y - 2, 4, 4, GxEPD_WHITE);
    canvas.fillRect(p.x - 1, p.y - 1, 2, 2, GxEPD_BLACK);
  } else {
    canvas.fillRect(p.x - 1, p.y - 1, 3, 3, GxEPD_WHITE);
    canvas.drawPixel(p.x, p.y, GxEPD_BLACK);
  }
}

static void drawHome() {
  int16_t x, y;
  if (!latLonToMap(HOME_LAT, HOME_LON, x, y)) return;
  canvas.fillRect(x - 3, y - 3, 7, 7, GxEPD_WHITE);
  canvas.drawFastHLine(x - 2, y, 5, GxEPD_BLACK);
  canvas.drawFastVLine(x, y - 2, 5, GxEPD_BLACK);
}

static void drawIss(int16_t x, int16_t y) {
  canvas.fillRect(x - 8, y - 5, 17, 11, GxEPD_WHITE);
  canvas.drawRect(x - 7, y - 4, 15, 9, GxEPD_BLACK);
  canvas.fillRect(x - 6, y - 3, 4, 7, GxEPD_BLACK);   // pannelli solari sx
  canvas.fillRect(x + 3, y - 3, 4, 7, GxEPD_BLACK);   // pannelli solari dx
  canvas.drawFastHLine(x - 2, y, 5, GxEPD_BLACK);     // traliccio
  canvas.fillRect(x - 1, y - 2, 3, 5, GxEPD_BLACK);   // moduli
}

static void drawBattery(uint8_t pct) {
  char txt[6];
  snprintf(txt, sizeof txt, "%u%%", pct);
  const int textW = strlen(txt) * 6;
  const int tx = canvas.width() - textW;
  const int bx = tx - 16;
  canvas.drawRect(bx, ROW1_Y, 12, 7, GxEPD_BLACK);
  canvas.fillRect(bx + 12, ROW1_Y + 2, 2, 3, GxEPD_BLACK);
  canvas.fillRect(bx + 2, ROW1_Y + 2, (8 * pct + 50) / 100, 3, GxEPD_BLACK);
  canvas.setCursor(tx, ROW1_Y);
  canvas.print(txt);
}

static void drawInfo(const IssState& s, uint8_t batPct, time_t now, bool staleTle) {
  char buf[48];
  snprintf(buf, sizeof buf, "%.1f%c %.1f%c  %dkm  %ldkm/h",
           fabs(s.lat), s.lat >= 0 ? 'N' : 'S',
           fabs(s.lon), s.lon >= 0 ? 'E' : 'W',
           (int)lround(s.altKm), lround(s.speedKmh));
  canvas.setCursor(0, ROW1_Y);
  canvas.print(buf);
  drawBattery(batPct);

  const char* status = s.visibleFromHome ? "VISIBILE DA CASA!" : (s.sunlit ? "AL SOLE" : "IN OMBRA");
  canvas.setCursor(0, ROW2_Y);
  canvas.print(status);

  struct tm lt;
  localtime_r(&now, &lt);
  snprintf(buf, sizeof buf, "%sagg. %02d:%02d", staleTle ? "! " : "", lt.tm_hour, lt.tm_min);
  canvas.setCursor(canvas.width() - strlen(buf) * 6, ROW2_Y);
  canvas.print(buf);
}

void uiDrawMain(const IssState& s, const TrackPoint* track, size_t n,
                uint8_t batPct, time_t now, bool staleTle, bool fullRefresh) {
  int16_t ix = 0, iy = 0;
  const bool onMap = latLonToMap(s.lat, s.lon, ix, iy);

  canvas.fillScreen(GxEPD_WHITE);
  canvas.drawBitmap(0, 0, WORLD_MAP, MAP_W, MAP_H, GxEPD_BLACK);
  for (size_t i = 0; i < n; i++) drawTrackDot(track[i]);
#if SHOW_HOME
  drawHome();
#endif
  if (onMap) drawIss(ix, iy);
  canvas.drawFastHLine(0, MAP_H, canvas.width(), GxEPD_BLACK);
  drawInfo(s, batPct, now, staleTle);
  present(fullRefresh);
}

void uiDrawMessage(const char* title, const char* line) {
  canvas.fillScreen(GxEPD_WHITE);
  canvas.setTextSize(2);
  canvas.setCursor(6, 40);
  canvas.print(title);
  canvas.setTextSize(1);
  canvas.setCursor(6, 70);
  canvas.print(line);
  present(true);
}
