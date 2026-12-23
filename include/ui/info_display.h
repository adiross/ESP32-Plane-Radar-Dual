#pragma once

namespace ui {

/**
 * Second screen (PLANE_RADAR_DUAL builds): large clock on top, below it the
 * aircraft currently inside the radar ring, one at a time, nearest first,
 * rotating every config::kInfoRotateMs.
 */

/** Boot splash on the info screen. */
void infoDisplayInit();

/** Redraw clock + current aircraft card. Cheap enough to call every loop. */
void infoDisplayRefresh(bool wifi_connected);

}  // namespace ui
