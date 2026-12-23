#include "ui/radar_display.h"

#include <Arduino.h>
#include <lgfx/v1/lgfx_fonts.hpp>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include "config.h"
#include "hardware/display.h"
#include "hardware/display_font.h"
#include "services/adsb_client.h"
#include "services/radar_location.h"
#include "ui/radar_range.h"
#include "ui/radar_theme.h"
#include "ui/runway_overlay.h"
#include "ui/area_map.h"
#include "ui/flight_theme.h"
#include "ui/info_display.h"
#include "ui/ui_demo.h"

namespace ui {
namespace radar {

uint16_t kColorBackground = 0x0000;
uint16_t kColorGrid = 0x0320;
uint16_t kColorLabel = 0xFFFF;
uint16_t kColorCenter = 0xFFFF;
uint16_t kColorAircraft = 0x001F;
uint16_t kColorTrackVector = 0xFFFF;
uint16_t kColorTagType = 0x5DFF;
uint16_t kColorTagAltitude = 0xFFE0;
uint16_t kColorRunway = 0x4D5F;
uint16_t kColorRunwayLabel = 0x7DFF;

}  // namespace radar

namespace {

bool s_label_metrics_ready = false;
bool s_cardinal_use_vlw = false;
bool s_scale_use_vlw = false;
float s_cardinal_vlw_size = 0.56f;
float s_scale_vlw_size = 0.50f;
const lgfx::GFXfont* s_cardinal_gfx = &fonts::FreeSansBold12pt7b;
const lgfx::GFXfont* s_scale_gfx = &fonts::FreeSansBold9pt7b;

int s_scale_label_max_w = 0;
int s_scale_label_h = 0;

lgfx::LovyanGFX* s_draw = &tft;
LGFX_Sprite s_frame(&tft);
bool s_frame_ready = false;
/** When the range was last tapped (0 = never); see radarDisplayPeek(). */
unsigned long s_peek_since_ms = 0;

class DrawScope {
 public:
  explicit DrawScope(lgfx::LovyanGFX& gfx) : prev_(s_draw) { s_draw = &gfx; }
  ~DrawScope() { s_draw = prev_; }

 private:
  lgfx::LovyanGFX* prev_;
};

int absDiff(int a, int b) { return std::abs(a - b); }

int measureGfxHeight(const lgfx::GFXfont& font) {
  tft.setFont(&font);
  tft.setTextSize(1);
  return tft.fontHeight();
}

int measureVlwHeight(float size) {
  tft.setTextSize(size);
  return tft.fontHeight();
}

float findVlwSizeForHeight(int target_px) {
  float lo = 0.25f;
  float hi = 1.2f;
  for (int i = 0; i < 16; ++i) {
    const float mid = (lo + hi) * 0.5f;
    if (measureVlwHeight(mid) < target_px) {
      lo = mid;
    } else {
      hi = mid;
    }
  }
  return hi;
}

void applyScaleStyle();

const lgfx::GFXfont* pickGfxFontClosest(
    int target_px, const lgfx::GFXfont* const* candidates, size_t count) {
  const lgfx::GFXfont* best = candidates[0];
  int best_diff = absDiff(measureGfxHeight(*best), target_px);

  for (size_t i = 1; i < count; ++i) {
    const int diff = absDiff(measureGfxHeight(*candidates[i]), target_px);
    if (diff < best_diff) {
      best_diff = diff;
      best = candidates[i];
    }
  }
  return best;
}

void initLabelMetrics() {
  if (s_label_metrics_ready) {
    return;
  }

  const int cardinal_target = radar::kCardinalLabelHeightPx;

  if (displayFontIsSmooth()) {
    s_cardinal_use_vlw = true;
    s_cardinal_vlw_size = findVlwSizeForHeight(cardinal_target);
    const int cardinal_h = measureVlwHeight(s_cardinal_vlw_size);
    const int scale_target = cardinal_h - radar::kScaleBelowCardinalPx;
    s_scale_use_vlw = true;
    s_scale_vlw_size = findVlwSizeForHeight(scale_target);
  } else {
    const lgfx::GFXfont* cardinal_candidates[] = {&fonts::FreeSansBold12pt7b,
                                                  &fonts::FreeSansBold9pt7b};
    s_cardinal_gfx =
        pickGfxFontClosest(cardinal_target, cardinal_candidates, 2);
    s_cardinal_use_vlw = false;

    const int cardinal_h = measureGfxHeight(*s_cardinal_gfx);
    const int scale_target = cardinal_h - radar::kScaleBelowCardinalPx;
    const lgfx::GFXfont* scale_candidates[] = {&fonts::FreeSansBold9pt7b,
                                               &fonts::FreeSansBold12pt7b};
    s_scale_gfx = pickGfxFontClosest(scale_target, scale_candidates, 2);
    s_scale_use_vlw = false;
  }

  applyScaleStyle();
  s_scale_label_h = tft.fontHeight();
  s_scale_label_max_w = 0;
  char label[12];
  for (size_t i = 0; i < radar::kRangePresetCount; ++i) {
    for (bool miles : {false, true}) {
      radar::formatRing3Label(label, sizeof(label), radar::kRangePresets[i].ring3_km,
                              miles);
      const int w = tft.textWidth(label);
      if (w > s_scale_label_max_w) {
        s_scale_label_max_w = w;
      }
    }
  }

  s_label_metrics_ready = true;
}

void initPalette() {
  const flight::Palette& p = flight::palette();
  radar::kColorBackground = p.background;
  radar::kColorGrid = p.ring;
  radar::kColorLabel = p.text;
  radar::kColorCenter = p.text;
  radar::kColorRunway = p.runway;
  radar::kColorRunwayLabel = p.muted;
}

constexpr float kKmPerDeg = 111.0f;
constexpr float kDegToRad = 3.14159265f / 180.0f;

void offsetKmFromCenter(float lat, float lon, float* dx_km, float* dy_km,
                        float* dist_km) {
  // Longitude degrees shrink toward the poles; scale by cos(latitude) so
  // east-west distance isn't overstated away from the equator.
  const float center_lat_rad =
      static_cast<float>(services::location::lat()) * kDegToRad;
  *dx_km = static_cast<float>(lon - services::location::lon()) * kKmPerDeg *
           cosf(center_lat_rad);
  *dy_km =
      static_cast<float>(lat - services::location::lat()) * kKmPerDeg;
  *dist_km = sqrtf((*dx_km) * (*dx_km) + (*dy_km) * (*dy_km));
}

/**
 * Dead-reckon an aircraft's position from its last-fetched fix along its ground
 * track, so it moves smoothly between ADS-B updates. Uses the same flat
 * 1° ≈ 111 km projection as offsetKmFromCenter(), so it round-trips exactly.
 */
void extrapolatedLatLon(const services::adsb::Aircraft& plane,
                        unsigned long base_ms, float* lat, float* lon) {
  *lat = plane.lat;
  *lon = plane.lon;
  if (base_ms == 0 || plane.gs_knots <= 0.0f) {
    return;
  }
  // Elapsed since the fix was measured = time since fetch + the fix's own age.
  const unsigned long elapsed_ms = (millis() - base_ms) + plane.pos_age_ms;
  const float elapsed_h = static_cast<float>(elapsed_ms) / 3600000.0f;
  const float dist_km = plane.gs_knots * 1.852f * elapsed_h;  // knots -> km
  if (dist_km <= 0.0f) {
    return;
  }
  constexpr float kDegToRad = 0.01745329252f;
  const float rad = plane.track_deg * kDegToRad;  // track: 0 = N, 90 = E
  *lat = plane.lat + (dist_km * cosf(rad)) / kKmPerDeg;
  *lon = plane.lon + (dist_km * sinf(rad)) / kKmPerDeg;
}

float innerRingMaxKm() {
  const float outer_km = radar::rangeCurrent().outer_km;
  return outer_km * (static_cast<float>(radar::kGridOuterRadius -
                                       radar::kAircraftInsideRingInsetPx) /
                     static_cast<float>(radar::kGridOuterRadius));
}

/** Flat lat/lon as x/y: 1° ≈ 111 km, north = screen up. */
void latLonToScreen(float lat, float lon, int* out_x, int* out_y) {
  const float outer_km = radar::rangeCurrent().outer_km;
  const float px_per_km = static_cast<float>(radar::kGridOuterRadius) / outer_km;

  float dx_km = 0.0f;
  float dy_km = 0.0f;
  float dist_km = 0.0f;
  offsetKmFromCenter(lat, lon, &dx_km, &dy_km, &dist_km);

  *out_x = radar::kCenterX + static_cast<int>(lroundf(dx_km * px_per_km));
  *out_y = radar::kCenterY - static_cast<int>(lroundf(dy_km * px_per_km));
}

bool isInsideOuterRingKm(float dist_km) { return dist_km <= innerRingMaxKm(); }

int distSqFromCenter(int x, int y) {
  const int dx = x - radar::kCenterX;
  const int dy = y - radar::kCenterY;
  return dx * dx + dy * dy;
}

/** Rim dot from true bearing; always on screen edge (even if target is 50+ km away). */
bool beyondRingEdgeDotFromLatLon(float lat, float lon, int* out_x, int* out_y) {
  float dx_km = 0.0f;
  float dy_km = 0.0f;
  float dist_km = 0.0f;
  offsetKmFromCenter(lat, lon, &dx_km, &dy_km, &dist_km);
  if (dist_km < 0.01f) {
    return false;
  }
  if (isInsideOuterRingKm(dist_km)) {
    return false;
  }

  const int cx = radar::kCenterX;
  const int cy = radar::kCenterY;
  const int rim_r = radar::kCenterX - radar::kBeyondRingScreenMarginPx;
  const float angle_rad = atan2f(dx_km, dy_km);

  *out_x = cx + static_cast<int>(lroundf(sinf(angle_rad) * rim_r));
  *out_y = cy - static_cast<int>(lroundf(cosf(angle_rad) * rim_r));
  return true;
}

void drawBeyondRingDot(int x, int y, uint16_t color) {
  s_draw->fillSmoothCircle(x, y, radar::kBeyondRingDotRadiusPx, color);
}

struct AircraftDrawItem {
  size_t index = 0;
  int x = 0;
  int y = 0;
  int dist_sq = 0;
};

struct BeyondDotDrawItem {
  size_t index = 0;
  int x = 0;
  int y = 0;
  int dist_sq = 0;
};

void sortDrawItemsFarFirst(AircraftDrawItem* items, size_t count) {
  for (size_t i = 1; i < count; ++i) {
    const AircraftDrawItem key = items[i];
    size_t j = i;
    while (j > 0 && items[j - 1].dist_sq < key.dist_sq) {
      items[j] = items[j - 1];
      --j;
    }
    items[j] = key;
  }
}

void sortBeyondDotsFarFirst(BeyondDotDrawItem* items, size_t count) {
  for (size_t i = 1; i < count; ++i) {
    const BeyondDotDrawItem key = items[i];
    size_t j = i;
    while (j > 0 && items[j - 1].dist_sq < key.dist_sq) {
      items[j] = items[j - 1];
      --j;
    }
    items[j] = key;
  }
}

/** Plane seen from above, nose along heading_deg, outlined to stand out on the map. */
void drawPlaneIcon(int cx, int cy, float heading_deg, float scale, uint16_t color) {
  const float s = sinf(heading_deg * kDegToRad) * scale;
  const float c = cosf(heading_deg * kDegToRad) * scale;
  // Icon space: x to the right wing, y towards the tail.
  const auto stroke = [&](float x0, float y0, float x1, float y1, float half_w,
                          float outline, uint16_t ink) {
    s_draw->drawWideLine(cx + lroundf(x0 * c - y0 * s), cy + lroundf(x0 * s + y0 * c),
                         cx + lroundf(x1 * c - y1 * s), cy + lroundf(x1 * s + y1 * c),
                         half_w * scale + outline, ink);
  };
  for (const bool outline : {true, false}) {
    const float extra = outline ? 1.6f : 0.0f;
    const uint16_t ink = outline ? radar::kColorBackground : color;
    stroke(0, -8, 0, 7, 1.2f, extra, ink);
    stroke(0, -2, -8, 3, 1.0f, extra, ink);
    stroke(0, -2, 8, 3, 1.0f, extra, ink);
    stroke(0, 7, -3, 9, 0.7f, extra, ink);
    stroke(0, 7, 3, 9, 0.7f, extra, ink);
  }
}

struct LabelLine {
  char text[24];
  int height;
  float vlw_size;
  uint16_t color;
};

void applyLabelFont(const LabelLine& line) {
  if (displayFontIsSmooth()) {
    displayFontSetSmoothSize(*s_draw, line.vlw_size);
  } else {
    displayFontSetBitmap(*s_draw, &fonts::FreeSansBold9pt7b);
  }
}

/**
 * Text for the highlighted aircraft. The callsign is enough when a second screen
 * carries the details; a single screen adds type and altitude.
 */
void drawFocusLabel(const services::adsb::Aircraft& p, int x, int y, int circle_r,
                    uint16_t alt_color) {
  constexpr int kNameH = 17;
  static float name_size = 0.0f;
  if (displayFontIsSmooth() && name_size == 0.0f) {
    name_size = findVlwSizeForHeight(kNameH);
  }
  LabelLine lines[3] = {};
  size_t count = 0;
  lines[count++] = {{}, kNameH, name_size, radar::kColorLabel};
  strlcpy(lines[0].text, p.callsign, sizeof(lines[0].text));
  int arrow_line = -1;
#ifndef PLANE_RADAR_DUAL
  constexpr int kDetailH = 14;
  static float detail_size = 0.0f;
  if (displayFontIsSmooth() && detail_size == 0.0f) {
    detail_size = findVlwSizeForHeight(kDetailH);
  }
  if (p.type[0] != '\0') {
    lines[count] = {{}, kDetailH, detail_size, flight::palette().muted};
    strlcpy(lines[count++].text, flight::typeName(p.type), sizeof(lines[0].text));
  }
  if (p.alt[0] != '\0') {
    if (std::abs(static_cast<int>(p.climb_fpm)) >= config::kClimbArrowMinFpm) {
      arrow_line = static_cast<int>(count);
    }
    lines[count] = {{}, kDetailH, detail_size, alt_color};
    strlcpy(lines[count++].text, p.alt, sizeof(lines[0].text));
  }
#else
  (void)alt_color;
#endif

  int block_h = 0;
  int half_w = 0;
  for (size_t i = 0; i < count; ++i) {
    applyLabelFont(lines[i]);
    block_h += lines[i].height;
    const int arrow_w = static_cast<int>(i) == arrow_line ? 14 : 0;
    half_w = std::max<int>(half_w, (s_draw->textWidth(lines[i].text) + arrow_w) / 2 + 2);
  }

  // On the side away from the middle, unless that runs into the N or range label.
  constexpr int kTopLimit = 22;
  constexpr int kBottomLimit = 210;
  const int offset = circle_r + 2;
  const bool above = y < radar::kCenterY ? y - offset - block_h >= kTopLimit
                                         : y + offset + block_h > kBottomLimit;
  const int top = above ? y - offset - block_h : y + offset;
  // Keep the block's widest corners inside the round edge.
  const float dy = static_cast<float>(std::max(std::abs(top - radar::kCenterY),
                                               std::abs(top + block_h - radar::kCenterY)));
  const int max_dx = std::max(
      0, static_cast<int>(sqrtf(std::max(0.0f, 114.0f * 114.0f - dy * dy))) - half_w);
  const int cx =
      std::max(radar::kCenterX - max_dx, std::min(x, radar::kCenterX + max_dx));

  s_draw->fillRect(cx - half_w, top, half_w * 2, block_h, radar::kColorBackground);
  s_draw->setTextDatum(textdatum_t::middle_center);
  int line_y = top;
  for (size_t i = 0; i < count; ++i) {
    const LabelLine& line = lines[i];
    const int mid_y = line_y + line.height / 2;
    int text_x = cx;
    applyLabelFont(line);
    if (static_cast<int>(i) == arrow_line) {
      text_x += 7;
      const int ax = text_x - s_draw->textWidth(line.text) / 2 - 8;
      const int dir = p.climb_fpm > 0 ? -1 : 1;
      s_draw->fillTriangle(ax, mid_y + 4 * dir, ax - 4, mid_y - 3 * dir, ax + 4,
                           mid_y - 3 * dir, radar::kColorLabel);
    }
    s_draw->setTextColor(line.color, radar::kColorBackground);
    s_draw->drawString(line.text, text_x, mid_y);
    line_y += line.height;
  }
}

/** One aircraft stands out (on dual builds, the one on the other screen); the rest stay dim and unlabelled. */
void drawFocusStyle(const services::adsb::Aircraft* planes,
                    const AircraftDrawItem* items, size_t count) {
  const char* focus_id = infoFocusId();
  const AircraftDrawItem* focus = nullptr;
  bool alert = false;
  const float km_per_px =
      radar::rangeCurrent().outer_km / static_cast<float>(radar::kGridOuterRadius);

  for (size_t d = 0; d < count; ++d) {
    const services::adsb::Aircraft& p = planes[items[d].index];
    alert |= flight::isLowFlyer(
        p, sqrtf(static_cast<float>(items[d].dist_sq)) * km_per_px);
    if (focus_id[0] != '\0' && strcmp(p.callsign, focus_id) == 0) {
      focus = &items[d];
      continue;
    }
    drawPlaneIcon(items[d].x, items[d].y, p.nose_deg, 1.0f,
                  flight::altitudeColor(p.alt_ft, false));
  }

  if (focus != nullptr) {
    constexpr int kCircleR = 15;
    const services::adsb::Aircraft& p = planes[focus->index];
    const int x = focus->x;
    const int y = focus->y;
    const uint16_t color = flight::altitudeColor(p.alt_ft, true);

    // Line from the centre to the edge of the highlight circle.
    const float len = sqrtf(static_cast<float>(focus->dist_sq));
    if (len > kCircleR) {
      const float t = (len - kCircleR) / len;
      s_draw->drawLine(radar::kCenterX, radar::kCenterY,
                       radar::kCenterX + lroundf((x - radar::kCenterX) * t),
                       radar::kCenterY + lroundf((y - radar::kCenterY) * t),
                       flight::altitudeColor(p.alt_ft, false));
    }
    s_draw->fillCircle(x, y, kCircleR, radar::kColorBackground);
    s_draw->drawCircle(x, y, kCircleR, color);
    s_draw->drawCircle(x, y, kCircleR - 1, color);
    drawPlaneIcon(x, y, p.nose_deg, 1.2f, color);

    drawFocusLabel(p, x, y, kCircleR, color);
  }

  if (alert) {
    const flight::Palette& pal = flight::palette();
    for (int r = 116; r < 120; ++r) {
      s_draw->drawCircle(radar::kCenterX, radar::kCenterY, r,
                         flight::alertPulse() ? pal.alert : pal.alert_dim);
    }
  }
}
void drawAircraft() {
  initLabelMetrics();

  // Snapshot under the adsb lock (the fetch may run on another thread).
  static services::adsb::Aircraft planes[services::adsb::kMaxAircraft];
  unsigned long base_ms = 0;
  const size_t n = services::adsb::snapshotAircraft(
      planes, services::adsb::kMaxAircraft, &base_ms);

  AircraftDrawItem items[services::adsb::kMaxAircraft];
  BeyondDotDrawItem dots[services::adsb::kMaxAircraft];
  size_t draw_count = 0;
  size_t dot_count = 0;

  for (size_t i = 0; i < n; ++i) {
    // Dead-reckoned position for smooth motion between fetches.
    float lat = 0.0f;
    float lon = 0.0f;
    extrapolatedLatLon(planes[i], base_ms, &lat, &lon);

    float dx_km = 0.0f;
    float dy_km = 0.0f;
    float dist_km = 0.0f;
    offsetKmFromCenter(lat, lon, &dx_km, &dy_km, &dist_km);

    if (isInsideOuterRingKm(dist_km)) {
      int x = 0;
      int y = 0;
      latLonToScreen(lat, lon, &x, &y);
      items[draw_count].index = i;
      items[draw_count].x = x;
      items[draw_count].y = y;
      items[draw_count].dist_sq = distSqFromCenter(x, y);
      ++draw_count;
      continue;
    }

    int dot_x = 0;
    int dot_y = 0;
    if (!beyondRingEdgeDotFromLatLon(lat, lon, &dot_x, &dot_y)) {
      continue;
    }
    dots[dot_count].index = i;
    dots[dot_count].x = dot_x;
    dots[dot_count].y = dot_y;
    dots[dot_count].dist_sq = distSqFromCenter(dot_x, dot_y);
    ++dot_count;
  }

  sortBeyondDotsFarFirst(dots, dot_count);
  for (size_t d = 0; d < dot_count; ++d) {
    drawBeyondRingDot(dots[d].x, dots[d].y,
                      flight::altitudeColor(planes[dots[d].index].alt_ft, false));
  }

  sortDrawItemsFarFirst(items, draw_count);
  drawFocusStyle(planes, items, draw_count);
}

void applyCardinalStyle() {
  if (s_cardinal_use_vlw) {
    displayFontSetSmoothSize(*s_draw, s_cardinal_vlw_size);
  } else {
    displayFontSetBitmap(*s_draw, s_cardinal_gfx);
  }
}

void applyScaleStyle() {
  if (s_scale_use_vlw) {
    displayFontSetSmoothSize(*s_draw, s_scale_vlw_size);
  } else {
    displayFontSetBitmap(*s_draw, s_scale_gfx);
  }
}

void drawCardinalLabel(const char* text, int x, int y, textdatum_t datum) {
  applyCardinalStyle();
  s_draw->setTextDatum(datum);
  s_draw->setTextColor(radar::kColorLabel, radar::kColorBackground);
  s_draw->drawString(text, x, y);
}

void drawCenterDot(int cx, int cy) {
  s_draw->fillSmoothCircle(cx, cy, radar::kCenterDotRadius, radar::kColorCenter);
}

template <typename Gfx>
void drawStaticGrid(Gfx& gfx) {
  initLabelMetrics();
  const DrawScope scope(gfx);
  displayFontEnsureLoaded(gfx);
  const int cx = radar::kCenterX;
  const int cy = radar::kCenterY;
  const int grid_r = radar::kGridOuterRadius;

  initPalette();
  gfx.fillScreen(radar::kColorBackground);
  if (static_cast<void*>(&gfx) == static_cast<void*>(&s_frame)) {
    area_map::draw(static_cast<uint8_t*>(s_frame.getBuffer()));
  }
  const int label_r = grid_r * 3 / 4;  // the ring the range label refers to
  gfx.drawCircle(cx, cy, label_r / 2, radar::kColorGrid);
  gfx.drawCircle(cx, cy, label_r, radar::kColorGrid);
  gfx.drawCircle(cx, cy, grid_r, radar::kColorGrid);
  runway::drawLargeAirportRunways(gfx);
  drawCenterDot(cx, cy);
  // N sits in a gap in the outer ring, clear of the rim and the alert ring.
  gfx.fillRect(cx - 9, cy - grid_r - 7, 18, 15, radar::kColorBackground);
  drawCardinalLabel("N", cx, cy - grid_r, textdatum_t::middle_center);
  char range[12];
  radar::formatCurrentRing3Label(range, sizeof(range));
  applyScaleStyle();
  gfx.setTextDatum(textdatum_t::middle_center);
  const int range_w = gfx.textWidth(range) + 6;
  gfx.fillRect(cx - range_w / 2, cy + label_r - 6, range_w, 13, radar::kColorBackground);
  gfx.setTextColor(flight::palette().muted, radar::kColorBackground);
  gfx.drawString(range, cx, cy + label_r);
  gfx.setTextDatum(textdatum_t::top_left);
}

bool ensureFrameSprite() {
  if (s_frame_ready) {
    return true;
  }
  s_frame.setColorDepth(lgfx::color_depth_t::rgb332_1Byte);
  if (!s_frame.createSprite(radar::kSize, radar::kSize)) {
    Serial.println("radar: frame sprite alloc failed");
    return false;
  }
  s_frame_ready = true;
  return true;
}

// Double-buffered frame: composite the grid AND aircraft into the off-screen
// sprite, then blit it to the panel in a single pushSprite. Because the panel
// is updated in one pass, labels never show an erase/redraw gap — no flicker.
void renderFrame() {
#ifdef PLANE_RADAR_DUAL
  constexpr bool show_clock = false;  // the other screen has it
#else
  infoUpdate();
  const bool peeking =
      s_peek_since_ms != 0 && millis() - s_peek_since_ms < config::kRangePeekMs;
  const bool show_clock = infoSkyIsQuiet() && !peeking;
  if (show_clock) {
    infoDrawClock(s_frame);
  }
#endif
  if (!show_clock) {
    drawStaticGrid(s_frame);  // opens its own DrawScope(s_frame)
    const DrawScope scope(s_frame);
    drawAircraft();
  }
  displayBeginFrame(tft);
  s_frame.pushSprite(0, 0);
  displayPark(tft);
#ifdef PLANE_RADAR_DEMO
  if (demo::shotPending('r')) {
    demo::sendRows('r', 0, radar::kSize,
                   static_cast<const uint8_t*>(s_frame.getBuffer()));
  }
#endif
  tft.setTextDatum(textdatum_t::top_left);
}

}  // namespace

void radarDisplayPeek() { s_peek_since_ms = millis(); }

void radarDisplayDraw() {
  initPalette();
  initLabelMetrics();

  if (ensureFrameSprite()) {
    renderFrame();
    return;
  }

  // Fallback when the sprite can't be allocated: draw straight to the panel.
  const DrawScope scope(tft);
  drawStaticGrid(tft);
  drawAircraft();
  tft.setTextDatum(textdatum_t::top_left);
}

void radarDisplayRefreshAircraft() {
  initPalette();

  if (ensureFrameSprite()) {
    renderFrame();
    return;
  }

  radarDisplayDraw();
}

size_t radarVisibleAircraft(VisibleAircraft* out, size_t max_out) {
  static services::adsb::Aircraft planes[services::adsb::kMaxAircraft];
  unsigned long base_ms = 0;
  const size_t n = services::adsb::snapshotAircraft(
      planes, services::adsb::kMaxAircraft, &base_ms);

  size_t count = 0;
  for (size_t i = 0; i < n && count < max_out; ++i) {
    float lat = 0.0f;
    float lon = 0.0f;
    extrapolatedLatLon(planes[i], base_ms, &lat, &lon);

    float dx_km = 0.0f;
    float dy_km = 0.0f;
    float dist_km = 0.0f;
    offsetKmFromCenter(lat, lon, &dx_km, &dy_km, &dist_km);
    if (!isInsideOuterRingKm(dist_km)) {
      continue;
    }

    float bearing = atan2f(dx_km, dy_km) / kDegToRad;
    if (bearing < 0.0f) {
      bearing += 360.0f;
    }

    // Insertion sort, nearest first.
    size_t j = count;
    while (j > 0 && out[j - 1].dist_km > dist_km) {
      out[j] = out[j - 1];
      --j;
    }
    out[j].plane = planes[i];
    out[j].dist_km = dist_km;
    out[j].bearing_deg = bearing;
    ++count;
  }
  return count;
}

}  // namespace ui
