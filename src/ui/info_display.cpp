#ifdef PLANE_RADAR_DUAL

#include "ui/info_display.h"

#include <Arduino.h>
#include <lgfx/v1/lgfx_fonts.hpp>

#include <cmath>
#include <cstdio>
#include <cstring>

#include "config.h"
#include "hardware/display.h"
#include "services/clock.h"
#include "ui/radar_display.h"
#include "ui/radar_range.h"
#include "ui/radar_theme.h"

namespace ui {

namespace {

constexpr int kSize = config::kDisplayWidth;
constexpr int kCenterX = kSize / 2;

/** Vertical layout (round panel: keep text inside the circle's chords). */
constexpr int kDateY = 44;
constexpr int kTimeY = 80;
constexpr int kDividerY = 112;
constexpr int kDividerHalfW = 78;
constexpr int kCallsignY = 134;
constexpr int kTypeY = 160;
constexpr int kAltY = 182;
constexpr int kSpeedDistY = 202;
constexpr int kCounterY = 222;
constexpr int kRimRadius = kSize / 2 - 2;

constexpr auto& kFontTime = fonts::Font7;  // 7-segment digits, 48 px
constexpr auto& kFontSuffix = fonts::FreeSansBold9pt7b;
constexpr auto& kFontDate = fonts::FreeSans9pt7b;
constexpr auto& kFontCallsign = fonts::FreeSansBold18pt7b;
constexpr auto& kFontBody = fonts::FreeSansBold9pt7b;
constexpr auto& kFontSmall = fonts::FreeSans9pt7b;

constexpr size_t kMaxVisible = services::adsb::kMaxAircraft;

/**
 * Off-screen strip (240x40, 8-bit = 9.6 KB). RAM has no room for a second full
 * frame next to the radar's, so the frame is composed and pushed strip by strip:
 * no pixel is ever erased on the panel, hence no flicker.
 */
constexpr int kStripH = 40;
static_assert(kSize % kStripH == 0, "strips must cover the panel exactly");

LGFX_Sprite s_strip(&tft_info);
bool s_strip_ready = false;
bool s_strip_failure_logged = false;
/** Panel row at the top of the drawing target (0 when drawing direct). */
int s_origin_y = 0;

/** Aircraft currently on the card (callsign, or hex when no callsign). */
char s_current_id[sizeof(services::adsb::Aircraft::callsign)] = {};
unsigned long s_shown_since_ms = 0;
unsigned long s_last_draw_ms = 0;

uint16_t colorDim() { return lgfx::color565(140, 150, 170); }

/** Everything on screen, sampled once so all strips of a frame agree. */
struct InfoFrame {
  char time[8];
  char suffix[4];
  char date[24];
  bool wifi_connected;
  size_t aircraft_count;
  size_t shown_index;
  VisibleAircraft aircraft;
};

bool ensureStrip() {
  if (s_strip_ready) {
    return true;
  }
  s_strip.setColorDepth(lgfx::color_depth_t::rgb332_1Byte);
  if (!s_strip.createSprite(kSize, kStripH)) {
    if (!s_strip_failure_logged) {
      Serial.println("info: strip alloc failed, drawing direct");
      s_strip_failure_logged = true;
    }
    return false;
  }
  s_strip.setTextWrap(false);
  s_strip_ready = true;
  return true;
}

void drawCentered(lgfx::LovyanGFX& gfx, const char* text, int y,
                  const lgfx::GFXfont& font, uint16_t color) {
  gfx.setFont(&font);
  gfx.setTextSize(1);
  gfx.setTextDatum(textdatum_t::middle_center);
  gfx.setTextColor(color, radar::kColorBackground);
  gfx.drawString(text, kCenterX, y - s_origin_y);
}

const char* compassPoint(float bearing_deg) {
  static const char* const kPoints[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
  const int idx = static_cast<int>(lroundf(bearing_deg / 45.0f)) % 8;
  return kPoints[idx < 0 ? idx + 8 : idx];
}

void sampleClock(InfoFrame* f) {
  struct tm now = {};
  f->suffix[0] = '\0';
  if (!services::clock::localNow(&now)) {
    strlcpy(f->time, "--:--", sizeof(f->time));
    strlcpy(f->date, "Syncing time...", sizeof(f->date));
    return;
  }
  const bool h24 = services::clock::use24h();
  int hour = now.tm_hour;
  if (!h24) {
    strlcpy(f->suffix, hour < 12 ? "AM" : "PM", sizeof(f->suffix));
    hour %= 12;
    if (hour == 0) {
      hour = 12;
    }
  }
  snprintf(f->time, sizeof(f->time), h24 ? "%02d:%02d" : "%d:%02d", hour,
           now.tm_min);
  strftime(f->date, sizeof(f->date), "%a %b %e", &now);
}

void drawClock(lgfx::LovyanGFX& gfx, const InfoFrame& f) {
  drawCentered(gfx, f.date, kDateY, kFontDate, colorDim());

  // Big digits + optional AM/PM, centered as one group.
  gfx.setFont(&kFontTime);
  gfx.setTextSize(1);
  const int time_w = gfx.textWidth(f.time);
  int suffix_w = 0;
  constexpr int kSuffixGap = 6;
  if (f.suffix[0] != '\0') {
    gfx.setFont(&kFontSuffix);
    suffix_w = gfx.textWidth(f.suffix) + kSuffixGap;
  }
  const int left = kCenterX - (time_w + suffix_w) / 2;

  gfx.setFont(&kFontTime);
  gfx.setTextDatum(textdatum_t::middle_left);
  gfx.setTextColor(radar::kColorLabel, radar::kColorBackground);
  gfx.drawString(f.time, left, kTimeY - s_origin_y);

  if (f.suffix[0] != '\0') {
    gfx.setFont(&kFontSuffix);
    gfx.setTextDatum(textdatum_t::bottom_left);
    gfx.setTextColor(colorDim(), radar::kColorBackground);
    gfx.drawString(f.suffix, left + time_w + kSuffixGap, kTimeY + 22 - s_origin_y);
  }
}

/** Pick which visible aircraft to show, advancing every kInfoRotateMs. */
size_t pickCurrent(const VisibleAircraft* list, size_t n) {
  const unsigned long now = millis();
  for (size_t i = 0; i < n; ++i) {
    if (strcmp(list[i].plane.callsign, s_current_id) != 0) {
      continue;
    }
    if (now - s_shown_since_ms < config::kInfoRotateMs) {
      return i;
    }
    const size_t next = (i + 1) % n;
    strlcpy(s_current_id, list[next].plane.callsign, sizeof(s_current_id));
    s_shown_since_ms = now;
    return next;
  }
  // Current aircraft left the ring (or first run): start from the nearest.
  strlcpy(s_current_id, list[0].plane.callsign, sizeof(s_current_id));
  s_shown_since_ms = now;
  return 0;
}

void sampleAircraft(InfoFrame* f) {
  f->aircraft_count = 0;
  if (!f->wifi_connected) {
    return;
  }
  static VisibleAircraft list[kMaxVisible];
  f->aircraft_count = radarVisibleAircraft(list, kMaxVisible);
  if (f->aircraft_count == 0) {
    s_current_id[0] = '\0';
    return;
  }
  f->shown_index = pickCurrent(list, f->aircraft_count);
  f->aircraft = list[f->shown_index];
}

void drawAircraftCard(lgfx::LovyanGFX& gfx, const InfoFrame& f) {
  if (!f.wifi_connected) {
    drawCentered(gfx, "Wi-Fi lost", kCallsignY + 10, kFontBody, radar::kColorLabel);
    drawCentered(gfx, "reconnecting...", kAltY, kFontSmall, colorDim());
    return;
  }
  if (f.aircraft_count == 0) {
    drawCentered(gfx, "No aircraft", kCallsignY + 10, kFontBody, radar::kColorLabel);
    drawCentered(gfx, "in radar range", kAltY, kFontSmall, colorDim());
    return;
  }

  const VisibleAircraft& v = f.aircraft;
  const services::adsb::Aircraft& p = v.plane;

  drawCentered(gfx, p.callsign[0] != '\0' ? p.callsign : "?", kCallsignY,
               kFontCallsign, radar::kColorLabel);
  drawCentered(gfx, p.type[0] != '\0' ? p.type : "Unknown type", kTypeY, kFontBody,
               radar::kColorTagType);
  drawCentered(gfx, p.alt[0] != '\0' ? p.alt : "Alt n/a", kAltY, kFontBody,
               radar::kColorTagAltitude);

  const bool miles = radar::useMiles();
  const float dist = miles ? v.dist_km * 0.621371f : v.dist_km;
  char line[40];
  snprintf(line, sizeof(line), "%d kt   %.1f %s %s",
           static_cast<int>(lroundf(p.gs_knots)), dist, miles ? "mi" : "km",
           compassPoint(v.bearing_deg));
  drawCentered(gfx, line, kSpeedDistY, kFontSmall, radar::kColorLabel);

  if (f.aircraft_count > 1) {
    snprintf(line, sizeof(line), "%u / %u", static_cast<unsigned>(f.shown_index + 1),
             static_cast<unsigned>(f.aircraft_count));
    drawCentered(gfx, line, kCounterY, kFontSmall, colorDim());
  }
}

/** Draw the frame with panel row s_origin_y at the top of gfx. */
void renderInfo(lgfx::LovyanGFX& gfx, const InfoFrame& f) {
  const int cy = kSize / 2 - s_origin_y;
  gfx.fillScreen(radar::kColorBackground);
  gfx.drawCircle(kCenterX, cy, kRimRadius, radar::kColorGrid);
  gfx.drawCircle(kCenterX, cy, kRimRadius - 1, radar::kColorGrid);
  drawClock(gfx, f);
  gfx.drawFastHLine(kCenterX - kDividerHalfW, kDividerY - s_origin_y, kDividerHalfW * 2,
                    radar::kColorGrid);
  drawAircraftCard(gfx, f);
}

}  // namespace

void infoDisplayInit() {
  tft_info.fillScreen(radar::kColorBackground);
  drawCentered(tft_info, "Plane Radar", kTimeY, kFontCallsign, radar::kColorLabel);
  drawCentered(tft_info, "Connecting...", kAltY, kFontSmall, colorDim());
  displayPark(tft_info);
}

void infoDisplayRefresh(bool wifi_connected) {
  const unsigned long now = millis();
  if (s_last_draw_ms != 0 && now - s_last_draw_ms < config::kInfoRedrawIntervalMs) {
    return;
  }
  s_last_draw_ms = now;

  static InfoFrame frame;
  frame.wifi_connected = wifi_connected;
  sampleClock(&frame);
  sampleAircraft(&frame);

  displayPark(tft);  // status screens draw to it directly and leave it unparked
  displayBeginFrame(tft_info);
  if (!ensureStrip()) {
    renderInfo(tft_info, frame);
    displayPark(tft_info);
    return;
  }
  for (int y = 0; y < kSize; y += kStripH) {
    s_origin_y = y;
    renderInfo(s_strip, frame);
    s_strip.pushSprite(0, y);
  }
  s_origin_y = 0;
  displayPark(tft_info);
}

}  // namespace ui

#endif  // PLANE_RADAR_DUAL
