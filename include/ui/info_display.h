#pragma once

namespace ui {

/**
 * Second screen (PLANE_RADAR_DUAL builds): details of one aircraft inside the
 * radar ring with a small clock on top, nearest first, rotating every
 * config::kInfoRotateMs. A low flyer takes over until it leaves. With no
 * aircraft in range the whole screen is a clock.
 */

/** Boot splash on the info screen. */
void infoDisplayInit();

/** Redraw clock + current aircraft card. Cheap enough to call every loop. */
void infoDisplayRefresh(bool wifi_connected);

/** Callsign of the aircraft on this screen ("" if none), to highlight on the radar. */
const char* infoFocusId();

}  // namespace ui
