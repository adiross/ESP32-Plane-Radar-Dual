#pragma once

#ifdef PLANE_RADAR_DEMO

#include <cstdint>

/**
 * Layout testing (esp32dual_demo build only). Serial commands:
 *   1 three aircraft, 2 low flyer, 3 empty sky, 4 busy sky
 *   r next range (not saved)
 *   p act as if the range was just tapped
 *   n toggle night colours, w toggle "Wi-Fi lost", s send both frames
 */
namespace ui::demo {

/** Read serial commands and keep the fake aircraft fresh. Call every loop. */
void poll();
bool forceNight();
bool forceWifiLost();

/** True while the named screen still owes a screenshot ('r' or 'i'). */
bool shotPending(char screen);
/** Send RGB332 rows as run-length hex lines; finishes at row 239. */
void sendRows(char screen, int first_row, int rows, const uint8_t* pixels);

}  // namespace ui::demo

#endif  // PLANE_RADAR_DEMO
