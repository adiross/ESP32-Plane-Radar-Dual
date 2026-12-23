#include "ui/info_display.h"

#include <Arduino.h>
#include <lgfx/v1/lgfx_fonts.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "config.h"
#include "hardware/display.h"
#include "services/clock.h"
#include "ui/radar_display.h"
#include "ui/radar_range.h"
#include "ui/flight_theme.h"
#include "ui/ui_demo.h"

namespace ui {

namespace {

constexpr int kSize = config::kDisplayWidth;
constexpr int kCenterX = kSize / 2;

#ifdef PLANE_RADAR_DUAL
constexpr int kRimRadius = kSize / 2 - 1;

/** Aircraft layout (centre lines; keep text inside the circle's chords). */
constexpr int kSmallClockY = 26;
constexpr int kArrowY = 60;
constexpr int kCallsignY = 101;
constexpr int kTypeY = 129;
constexpr int kDividerY = 145;
constexpr int kValueY = 164;
constexpr int kUnitY = 184;
constexpr int kDistanceY = 207;
constexpr int kDotsY = 226;
constexpr int kAltitudeX = 78;
constexpr int kSpeedX = 164;
#endif

/** Quiet-sky layout. */
constexpr int kBigDateY = 58;
constexpr int kBigTimeY = 108;
constexpr int kBigSuffixY = 154;
constexpr int kStatusY = 184;

constexpr auto& kFontDigits = fonts::Font7;  // 7-segment digits, 48 px
constexpr float kBigTimeScale = 1.35f;
constexpr auto& kFontBody = fonts::FreeSansBold9pt7b;
constexpr auto& kFontSmall = fonts::FreeSans9pt7b;
#ifdef PLANE_RADAR_DUAL
constexpr auto& kFontHuge = fonts::FreeSansBold24pt7b;
constexpr auto& kFontLarge = fonts::FreeSansBold18pt7b;
constexpr auto& kFontValue = fonts::FreeSansBold12pt7b;
#endif

constexpr size_t kMaxVisible = services::adsb::kMaxAircraft;

#ifdef PLANE_RADAR_DUAL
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
#endif

/** Panel row at the top of the drawing target (0 when drawing direct). */
int s_origin_y = 0;

/** Aircraft currently on the card (callsign, or hex when no callsign). */
char s_current_id[sizeof(services::adsb::Aircraft::callsign)] = {};
unsigned long s_shown_since_ms = 0;
unsigned long s_last_draw_ms = 0;

/** Everything on screen, sampled once so all strips of a frame agree. */
struct InfoFrame {
  char time[8];
  char suffix[4];
  char date[24];
  bool wifi_connected;
  size_t aircraft_count;
  size_t shown_index;
  VisibleAircraft aircraft;
  /** The aircraft shown is a low flyer: draw the alert ring. */
  bool alert;
  bool alert_bright;
};

#ifdef PLANE_RADAR_DUAL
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
#endif

void drawText(lgfx::LovyanGFX& gfx, const char* text, int x, int y,
              const lgfx::GFXfont& font, uint16_t color) {
  gfx.setFont(&font);
  gfx.setTextSize(1);
  gfx.setTextDatum(textdatum_t::middle_center);
  gfx.setTextColor(color, flight::palette().background);
  gfx.drawString(text, x, y - s_origin_y);
}

#ifdef PLANE_RADAR_DUAL
const char* compassPoint(float bearing_deg) {
  static const char* const kPoints[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
  const int idx = static_cast<int>(lroundf(bearing_deg / 45.0f)) % 8;
  return kPoints[idx < 0 ? idx + 8 : idx];
}
#endif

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

/** Whole-screen clock for when there is no aircraft to show. */
void drawBigClock(lgfx::LovyanGFX& gfx, const InfoFrame& f) {
  const flight::Palette& p = flight::palette();
  drawText(gfx, f.date, kCenterX, kBigDateY, kFontSmall, p.muted);

  gfx.setFont(&kFontDigits);
  gfx.setTextSize(kBigTimeScale);
  gfx.setTextDatum(textdatum_t::middle_center);
  gfx.setTextColor(p.text, p.background);
  gfx.drawString(f.time, kCenterX, kBigTimeY - s_origin_y);

  drawText(gfx, f.suffix, kCenterX, kBigSuffixY, kFontBody, p.muted);
  if (f.wifi_connected) {
    drawText(gfx, "Quiet sky", kCenterX, kStatusY, kFontSmall, p.muted);
  } else {
    drawText(gfx, "Wi-Fi lost", kCenterX, kStatusY, kFontBody, p.text);
    drawText(gfx, "reconnecting...", kCenterX, kStatusY + 20, kFontSmall, p.muted);
  }
}

/** Pick which visible aircraft to show, advancing every kInfoRotateMs. */
size_t pickCurrent(const VisibleAircraft* list, size_t n) {
  const unsigned long now = millis();
  // A low flyer takes over: stay on the current one, else take the nearest.
  size_t low = n;
  for (size_t i = 0; i < n; ++i) {
    if (!flight::isLowFlyer(list[i].plane, list[i].dist_km)) {
      continue;
    }
    const bool is_current = strcmp(list[i].plane.callsign, s_current_id) == 0;
    if (low == n || is_current) {
      low = i;
    }
    if (is_current) {
      break;
    }
  }
  if (low < n) {
    strlcpy(s_current_id, list[low].plane.callsign, sizeof(s_current_id));
    s_shown_since_ms = now;
    return low;
  }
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
  f->alert = false;
  f->alert_bright = flight::alertPulse();
  if (!f->wifi_connected) {
    s_current_id[0] = '\0';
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
  f->alert = flight::isLowFlyer(f->aircraft.plane, f->aircraft.dist_km);
}

#ifdef PLANE_RADAR_DUAL
/** Arrow for where to look: up = north, matching the radar. */
void drawBearingArrow(lgfx::LovyanGFX& gfx, float bearing_deg, uint16_t color) {
  const float rad = bearing_deg * 0.01745329252f;
  const float s = sinf(rad);
  const float c = cosf(rad);
  const int cy = kArrowY - s_origin_y;
  const auto px = [&](float x, float y) {
    return kCenterX + static_cast<int>(lroundf(x * c - y * s));
  };
  const auto py = [&](float x, float y) {
    return cy + static_cast<int>(lroundf(x * s + y * c));
  };
  // Arrowhead with a notched back, as two triangles.
  for (const float side : {-13.0f, 13.0f}) {
    gfx.fillTriangle(px(0, -18), py(0, -18), px(side, 14), py(side, 14), px(0, 7),
                     py(0, 7), color);
  }
}

void drawAircraft(lgfx::LovyanGFX& gfx, const InfoFrame& f) {
  const flight::Palette& pal = flight::palette();
  const VisibleAircraft& v = f.aircraft;
  const services::adsb::Aircraft& p = v.plane;
  const uint16_t alt_color = flight::altitudeColor(p.alt_ft, true);

  char line[32];
  snprintf(line, sizeof(line), f.suffix[0] != '\0' ? "%s %s" : "%s", f.time, f.suffix);
  drawText(gfx, line, kCenterX, kSmallClockY, kFontBody, pal.muted);

  drawBearingArrow(gfx, v.bearing_deg, alt_color);

  const char* id = p.callsign[0] != '\0' ? p.callsign : "?";
  gfx.setFont(&kFontHuge);
  gfx.setTextSize(1);
  constexpr int kCallsignMaxW = 204;
  const bool fits = gfx.textWidth(id) <= kCallsignMaxW;
  drawText(gfx, id, kCenterX, kCallsignY, fits ? kFontHuge : kFontLarge, pal.text);
  drawText(gfx, p.type[0] != '\0' ? flight::typeName(p.type) : "Unknown type",
           kCenterX, kTypeY, kFontSmall, pal.muted);
  gfx.drawFastHLine(kCenterX - 84, kDividerY - s_origin_y, 168, pal.ring);

  if (p.alt_ft == services::adsb::kAltUnknown) {
    strlcpy(line, "n/a", sizeof(line));
  } else if (p.alt_ft >= 1000) {
    snprintf(line, sizeof(line), "%d,%03d", static_cast<int>(p.alt_ft / 1000),
             static_cast<int>(p.alt_ft % 1000));
  } else {
    snprintf(line, sizeof(line), "%d", static_cast<int>(p.alt_ft));
  }
  drawText(gfx, line, kAltitudeX, kValueY, kFontValue, alt_color);
  if (std::abs(static_cast<int>(p.climb_fpm)) >= config::kClimbArrowMinFpm) {
    const int x = kAltitudeX - gfx.textWidth(line) / 2 - 11;
    const int dir = p.climb_fpm > 0 ? -1 : 1;
    const int y = kValueY - s_origin_y;
    gfx.fillTriangle(x, y + 6 * dir, x - 6, y - 5 * dir, x + 6, y - 5 * dir, pal.text);
  }
  drawText(gfx, "feet", kAltitudeX, kUnitY, kFontSmall, pal.muted);

  snprintf(line, sizeof(line), "%d", static_cast<int>(lroundf(p.gs_knots)));
  drawText(gfx, line, kSpeedX, kValueY, kFontValue, pal.text);
  drawText(gfx, "knots", kSpeedX, kUnitY, kFontSmall, pal.muted);

  const bool miles = radar::useMiles();
  snprintf(line, sizeof(line), "%.1f %s %s", miles ? v.dist_km * 0.621371f : v.dist_km,
           miles ? "mi" : "km", compassPoint(v.bearing_deg));
  drawText(gfx, line, kCenterX, kDistanceY, kFontBody, alt_color);

  // One dot per aircraft in range (as many as fit), the shown one lit.
  constexpr size_t kMaxDots = 7;
  const size_t dots = std::min(f.aircraft_count, kMaxDots);
  if (dots > 1) {
    const size_t lit = std::min(f.shown_index, dots - 1);
    int x = kCenterX - static_cast<int>(dots - 1) * 5;
    for (size_t i = 0; i < dots; ++i, x += 10) {
      gfx.fillCircle(x, kDotsY - s_origin_y, 2, i == lit ? pal.text : pal.ring);
    }
  }
}

/** Draw the frame with panel row s_origin_y at the top of gfx. */
void renderInfo(lgfx::LovyanGFX& gfx, const InfoFrame& f) {
  const flight::Palette& pal = flight::palette();
  gfx.fillScreen(pal.background);
  if (f.aircraft_count == 0) {
    drawBigClock(gfx, f);
    return;
  }
  drawAircraft(gfx, f);
  if (f.alert) {
    const uint16_t color = f.alert_bright ? pal.alert : pal.alert_dim;
    for (int r = kRimRadius - 3; r <= kRimRadius; ++r) {
      gfx.drawCircle(kCenterX, kSize / 2 - s_origin_y, r, color);
    }
  }
}
#endif

InfoFrame s_info = {};

/** Sample clock and aircraft into s_info; false while throttled. */
bool sampleFrame(bool wifi_connected) {
  const unsigned long now = millis();
  if (s_last_draw_ms != 0 && now - s_last_draw_ms < config::kInfoRedrawIntervalMs) {
    return false;
  }
  s_last_draw_ms = now;
  s_info.wifi_connected = wifi_connected;
#ifdef PLANE_RADAR_DEMO
  s_info.wifi_connected = wifi_connected && !demo::forceWifiLost();
#endif
  sampleClock(&s_info);
  sampleAircraft(&s_info);
  return true;
}

}  // namespace

const char* infoFocusId() { return s_current_id; }

#ifdef PLANE_RADAR_DUAL

void infoDisplayInit() {
  const flight::Palette& p = flight::palette();
  tft_info.fillScreen(p.background);
  drawText(tft_info, "Plane Radar", kCenterX, 100, kFontLarge, p.text);
  drawText(tft_info, "Connecting...", kCenterX, 140, kFontSmall, p.muted);
  displayPark(tft_info);
}

void infoDisplayRefresh(bool wifi_connected) {
  if (!sampleFrame(wifi_connected)) {
    return;
  }

  displayPark(tft);  // status screens draw to it directly and leave it unparked
  displayBeginFrame(tft_info);
  if (!ensureStrip()) {
    renderInfo(tft_info, s_info);
    displayPark(tft_info);
    return;
  }
  for (int y = 0; y < kSize; y += kStripH) {
    s_origin_y = y;
    renderInfo(s_strip, s_info);
    s_strip.pushSprite(0, y);
#ifdef PLANE_RADAR_DEMO
    if (demo::shotPending('i')) {
      demo::sendRows('i', y, kStripH, static_cast<const uint8_t*>(s_strip.getBuffer()));
    }
#endif
  }
  s_origin_y = 0;
  displayPark(tft_info);
}

#else

void infoUpdate() { sampleFrame(true); }

bool infoSkyIsQuiet() { return s_info.aircraft_count == 0; }

void infoDrawClock(lgfx::LovyanGFX& gfx) {
  gfx.fillScreen(flight::palette().background);
  drawBigClock(gfx, s_info);
}

#endif  // PLANE_RADAR_DUAL

}  // namespace ui
