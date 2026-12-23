#pragma once

#include <cstddef>

#include "services/adsb_client.h"

namespace ui {

/** Draw the static sonar/radar grid (black disc, green overlay, labels). */
void radarDisplayDraw();

/** Redraw aircraft only (blits cached grid; no full-screen clear). */
void radarDisplayRefreshAircraft();

/** Single screen: keep the quiet-sky clock away for a moment (after a range tap). */
void radarDisplayPeek();

/** An aircraft drawn inside the radar's outer ring, at its dead-reckoned position. */
struct VisibleAircraft {
  services::adsb::Aircraft plane;
  float dist_km;
  /** True bearing from the radar center: 0 = N, 90 = E. */
  float bearing_deg;
};

/**
 * Aircraft currently drawn inside the radar ring (same set and positions as
 * the radar screen), nearest first. Returns the number written to `out`.
 */
size_t radarVisibleAircraft(VisibleAircraft* out, size_t max_out);

}  // namespace ui
