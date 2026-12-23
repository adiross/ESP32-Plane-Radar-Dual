#pragma once

#include <cstddef>
#include <cstdint>

#include "services/adsb_client.h"

namespace ui::flight {

/** Colours (RGB565) shared by both screens; a darker set is used at night. */
struct Palette {
  uint16_t background;
  uint16_t ring;
  uint16_t text;
  uint16_t muted;
  uint16_t runway;
  uint16_t alert;
  uint16_t alert_dim;
  uint16_t map_city;
  uint16_t map_airport;
  uint16_t map_water;
  uint16_t map_road;
  uint16_t map_highway;
};

/** Day or night palette, from the local time and config::kNight*Hour. */
const Palette& palette();

/** Altitude colour: amber low, green middle, blue high, grey unknown. */
uint16_t altitudeColor(int32_t alt_ft, bool bright);

/** Close and low enough for the alert ring (config::kLowFlyer*). */
bool isLowFlyer(const services::adsb::Aircraft& plane, float dist_km);

/** Alternates about once a second while an alert is showing. */
bool alertPulse();

/** "A320" -> "Airbus A320"; returns the code itself when it isn't known. */
const char* typeName(const char* icao_code);

}  // namespace ui::flight
