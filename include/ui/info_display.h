#pragma once

#include <LovyanGFX.hpp>

namespace ui {

/**
 * Second screen (PLANE_RADAR_DUAL builds): details of one aircraft inside the
 * radar ring with a small clock on top, nearest first, rotating every
 * config::kInfoRotateMs. A low flyer takes over until it leaves. With no
 * aircraft in range the whole screen is a clock.
 *
 * Single-screen builds use the same selection to highlight an aircraft on the
 * radar, and show the clock in place of an empty radar.
 */

#ifdef PLANE_RADAR_DUAL

/** Boot splash on the info screen. */
void infoDisplayInit();

/** Redraw clock + current aircraft card. Cheap enough to call every loop. */
void infoDisplayRefresh(bool wifi_connected);
#else
/** Pick the aircraft to highlight and read the clock. Throttled; call per frame. */
void infoUpdate();
/** No aircraft in range: show infoDrawClock() instead of the radar. */
bool infoSkyIsQuiet();
void infoDrawClock(lgfx::LovyanGFX& gfx);
#endif

/** Callsign of the aircraft to highlight on the radar ("" if none). */
const char* infoFocusId();

}  // namespace ui
