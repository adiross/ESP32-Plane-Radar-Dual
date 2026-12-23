#include "ui/flight_theme.h"

#include <Arduino.h>
#include <LovyanGFX.hpp>

#include <cstring>

#include "config.h"
#include "services/clock.h"
#include "ui/ui_demo.h"

namespace ui::flight {

namespace {

// Frames are RGB332, so values sit on its grid: R/G in steps of 36, B of 85.
constexpr uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) {
  return lgfx::color565(r, g, b);
}

constexpr Palette kDay = {
    rgb(0, 0, 0),        rgb(73, 73, 85),   rgb(255, 255, 255),
    rgb(146, 146, 170),  rgb(36, 73, 85),   rgb(255, 73, 85),
    rgb(109, 0, 0),
    rgb(36, 36, 0),      rgb(73, 36, 85),   rgb(0, 36, 85),
    rgb(36, 36, 85),     rgb(73, 73, 85),
};
constexpr Palette kNight = {
    rgb(0, 0, 0),        rgb(36, 36, 0),    rgb(146, 109, 85),
    rgb(73, 73, 85),     rgb(0, 36, 0),     rgb(146, 0, 0),
    rgb(36, 0, 0),
    rgb(0, 0, 0),        rgb(36, 0, 0),     rgb(0, 0, 85),
    rgb(0, 0, 0),        rgb(36, 36, 0),
};

struct AltitudeColors {
  uint16_t low;
  uint16_t mid;
  uint16_t high;
  uint16_t unknown;
};
constexpr AltitudeColors kDayBright = {rgb(255, 182, 0), rgb(73, 219, 85),
                                       rgb(109, 182, 255), rgb(182, 182, 170)};
constexpr AltitudeColors kDayDim = {rgb(146, 109, 0), rgb(36, 109, 0),
                                    rgb(36, 73, 170), rgb(109, 109, 85)};
constexpr AltitudeColors kNightBright = {rgb(146, 73, 0), rgb(36, 109, 0),
                                         rgb(36, 73, 170), rgb(109, 109, 85)};
constexpr AltitudeColors kNightDim = {rgb(73, 36, 0), rgb(0, 73, 0),
                                      rgb(0, 36, 85), rgb(36, 36, 0)};

bool isNight() {
#ifdef PLANE_RADAR_DEMO
  if (demo::forceNight()) {
    return true;
  }
#endif
  struct tm now = {};
  if (!services::clock::localNow(&now)) {
    return false;
  }
  constexpr int start = config::kNightStartHour;
  constexpr int end = config::kNightEndHour;
  if (start <= end) {
    return now.tm_hour >= start && now.tm_hour < end;
  }
  return now.tm_hour >= start || now.tm_hour < end;
}

struct TypeName {
  const char* code;
  const char* name;
};
constexpr TypeName kTypes[] = {
    {"A19N", "Airbus A319neo"},  {"A20N", "Airbus A320neo"},
    {"A21N", "Airbus A321neo"},  {"A306", "Airbus A300"},
    {"A310", "Airbus A310"},     {"A318", "Airbus A318"},
    {"A319", "Airbus A319"},     {"A320", "Airbus A320"},
    {"A321", "Airbus A321"},     {"A332", "Airbus A330-200"},
    {"A333", "Airbus A330-300"}, {"A339", "Airbus A330neo"},
    {"A343", "Airbus A340-300"}, {"A346", "Airbus A340-600"},
    {"A359", "Airbus A350-900"}, {"A35K", "Airbus A350-1000"},
    {"A388", "Airbus A380"},     {"AT72", "ATR 72"},
    {"AT75", "ATR 72-500"},      {"AT76", "ATR 72-600"},
    {"B38M", "Boeing 737 MAX 8"}, {"B39M", "Boeing 737 MAX 9"},
    {"B712", "Boeing 717"},      {"B733", "Boeing 737-300"},
    {"B734", "Boeing 737-400"},  {"B736", "Boeing 737-600"},
    {"B737", "Boeing 737-700"},  {"B738", "Boeing 737-800"},
    {"B739", "Boeing 737-900"},  {"B744", "Boeing 747-400"},
    {"B748", "Boeing 747-8"},    {"B752", "Boeing 757-200"},
    {"B753", "Boeing 757-300"},  {"B762", "Boeing 767-200"},
    {"B763", "Boeing 767-300"},  {"B764", "Boeing 767-400"},
    {"B772", "Boeing 777-200"},  {"B77L", "Boeing 777F/LR"},
    {"B77W", "Boeing 777-300ER"}, {"B788", "Boeing 787-8"},
    {"B789", "Boeing 787-9"},    {"B78X", "Boeing 787-10"},
    {"BCS1", "Airbus A220-100"}, {"BCS3", "Airbus A220-300"},
    {"BE20", "King Air 200"},    {"B350", "King Air 350"},
    {"C130", "C-130 Hercules"},  {"C17", "C-17 Globemaster"},
    {"C152", "Cessna 152"},      {"C172", "Cessna 172"},
    {"C182", "Cessna 182"},      {"C208", "Cessna Caravan"},
    {"CL30", "Challenger 300"},  {"CL35", "Challenger 350"},
    {"CL60", "Challenger 600"},  {"CRJ2", "Bombardier CRJ200"},
    {"CRJ7", "Bombardier CRJ700"}, {"CRJ9", "Bombardier CRJ900"},
    {"DA40", "Diamond DA40"},    {"DA42", "Diamond DA42"},
    {"DH8A", "Dash 8-100"},      {"DH8C", "Dash 8-300"},
    {"DH8D", "Dash 8 Q400"},     {"E135", "Embraer 135"},
    {"E145", "Embraer 145"},     {"E170", "Embraer 170"},
    {"E75L", "Embraer 175"},     {"E75S", "Embraer 175"},
    {"E190", "Embraer 190"},     {"E195", "Embraer 195"},
    {"E290", "Embraer E190-E2"}, {"E295", "Embraer E195-E2"},
    {"EC35", "Airbus H135"},     {"GLEX", "Global Express"},
    {"MD11", "MD-11"},           {"P28A", "Piper PA-28"},
    {"PC12", "Pilatus PC-12"},   {"PC24", "Pilatus PC-24"},
    {"SR20", "Cirrus SR20"},     {"SR22", "Cirrus SR22"},
    {"SW4", "Fairchild Metro"},
};

}  // namespace

const Palette& palette() { return isNight() ? kNight : kDay; }

uint16_t altitudeColor(int32_t alt_ft, bool bright) {
  const bool night = isNight();
  const AltitudeColors& c = night ? (bright ? kNightBright : kNightDim)
                                  : (bright ? kDayBright : kDayDim);
  if (alt_ft == services::adsb::kAltUnknown) {
    return c.unknown;
  }
  if (alt_ft < config::kAltLowBelowFt) {
    return c.low;
  }
  return alt_ft < config::kAltHighFromFt ? c.mid : c.high;
}

bool isLowFlyer(const services::adsb::Aircraft& plane, float dist_km) {
  return plane.alt_ft != services::adsb::kAltUnknown &&
         plane.alt_ft <= config::kLowFlyerMaxFt &&
         dist_km <= config::kLowFlyerMaxKm;
}

bool alertPulse() { return (millis() / 1000) % 2 == 0; }

const char* typeName(const char* icao_code) {
  for (const TypeName& t : kTypes) {
    if (strcmp(t.code, icao_code) == 0) {
      return t.name;
    }
  }
  return icao_code;
}

}  // namespace ui::flight
