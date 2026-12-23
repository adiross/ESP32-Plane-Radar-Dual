#pragma once

#include <cstdint>

namespace ui::area_map {

/**
 * Background map written by scripts/build_map.py to the "spiffs" partition.
 * Draws it into a 240x240 RGB332 frame, centred on the radar location at the
 * current range. Does nothing when the board has no map or the area is outside it.
 */
void draw(uint8_t* frame);

}  // namespace ui::area_map
