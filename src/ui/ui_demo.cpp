#ifdef PLANE_RADAR_DEMO

#include "ui/ui_demo.h"

#include <Arduino.h>

#include <cmath>
#include <cstring>

#include "config.h"
#include "services/adsb_client.h"
#include "services/radar_location.h"
#include "ui/radar_display.h"
#include "ui/radar_range.h"

namespace ui::demo {

namespace {

char s_scene = '1';
bool s_night = false;
bool s_wifi_lost = false;
bool s_shot_radar = false;
bool s_shot_info = false;

services::adsb::Aircraft s_planes[services::adsb::kMaxAircraft];
size_t s_count = 0;

void add(const char* id, const char* type, float east_km, float north_km,
         float heading, float knots, int32_t alt_ft, int16_t climb_fpm) {
  services::adsb::Aircraft& p = s_planes[s_count++];
  p = {};
  const double lat = services::location::lat();
  p.lat = static_cast<float>(lat + north_km / 111.0);
  p.lon = static_cast<float>(services::location::lon() +
                             east_km / (111.0 * cos(lat * 0.01745329252)));
  p.nose_deg = heading;
  p.track_deg = heading;
  p.gs_knots = knots;
  p.alt_ft = alt_ft;
  p.climb_fpm = climb_fpm;
  strlcpy(p.callsign, id, sizeof(p.callsign));
  strlcpy(p.type, type, sizeof(p.type));
  if (alt_ft != services::adsb::kAltUnknown) {
    snprintf(p.alt, sizeof(p.alt), "%d ft", static_cast<int>(alt_ft));
  }
}

void loadScene() {
  s_count = 0;
  const float r = radar::rangeCurrent().outer_km;
  if (s_scene == '1') {
    add("DEMO456", "A320", 0.30f * r, 0.26f * r, 40, 310, 11200, 1200);
    add("DEMO123", "B38M", -0.38f * r, 0.42f * r, 130, 450, 34000, 0);
    add("DEMO7", "C172", 0.18f * r, -0.55f * r, 250, 95, 2400, -500);
  } else if (s_scene == '2') {
    add("DEMO8LOW", "DH8D", -1.6f, 1.2f, 210, 140, 1450, -700);
    add("DEMO123", "B77W", 0.5f * r, 0.3f * r, 80, 480, 37000, 0);
  } else if (s_scene == '4') {
    for (int i = 0; i < 14; ++i) {
      char id[9];
      snprintf(id, sizeof(id), "DEMO%d", 100 + i);
      const float a = i * 2.4f;
      const float d = (0.15f + 0.07f * i) * r;
      add(id, i % 5 == 0 ? "" : "E75L", d * sinf(a), d * cosf(a), i * 47.0f, 300,
          i % 6 == 5 ? services::adsb::kAltUnknown : 1500 + i * 2700, 0);
    }
  }
}

}  // namespace

void poll() {
  while (Serial.available() > 0) {
    const char c = static_cast<char>(Serial.read());
    if (c >= '1' && c <= '4') {
      s_scene = c;
    } else if (c == 'n') {
      s_night = !s_night;
    } else if (c == 'w') {
      s_wifi_lost = !s_wifi_lost;
    } else if (c == 'r') {
      radar::rangeDemoNext();
    } else if (c == 'p') {
      radarDisplayPeek();
    } else if (c == 's') {
      s_shot_radar = s_shot_info = true;
    }
  }
  static unsigned long last_ms = 0;
  if (last_ms == 0 || millis() - last_ms >= 200) {
    last_ms = millis();
    loadScene();  // republish so dead reckoning doesn't fly them away
    services::adsb::publishDemo(s_planes, s_count);
  }
}

bool forceNight() { return s_night; }
bool forceWifiLost() { return s_wifi_lost; }

bool shotPending(char screen) {
  return screen == 'r' ? s_shot_radar : s_shot_info;
}

void sendRows(char screen, int first_row, int rows, const uint8_t* pixels) {
  static char line[8 + 240 * 4 + 4];
  constexpr int kW = config::kDisplayWidth;
  for (int row = 0; row < rows; ++row) {
    const uint8_t* p = pixels + row * kW;
    int n = snprintf(line, sizeof(line), "@%c%03d ", screen, first_row + row);
    for (int x = 0; x < kW;) {
      int run = 1;
      while (x + run < kW && p[x + run] == p[x]) {
        ++run;
      }
      n += snprintf(line + n, sizeof(line) - n, "%02x%02x", run, p[x]);
      x += run;
    }
    Serial.println(line);
  }
  if (first_row + rows >= config::kDisplayHeight) {
    (screen == 'r' ? s_shot_radar : s_shot_info) = false;
    Serial.printf("@%cEND\n", screen);
  }
}

}  // namespace ui::demo

#endif  // PLANE_RADAR_DEMO
