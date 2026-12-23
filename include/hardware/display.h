#pragma once

#include "hardware/lgfx_config.hpp"

/** Radar panel (the only panel on single-screen builds). */
extern LGFX tft;
#ifdef PLANE_RADAR_DUAL
/** Second panel: clock + rotating aircraft details. */
extern LGFX tft_info;
#endif

void displayInit();

/**
 * Dual builds share one SPI bus, so noise on a CS wire can make the idle panel
 * hear the other panel's traffic. Wrap every full-frame push in these two:
 *  - displayBeginFrame re-sends orientation, colour mode and draw window, which
 *    LovyanGFX otherwise sends once and caches, so a corrupted panel recovers.
 *  - displayPark takes the panel out of memory-write mode, so stray bytes are
 *    not drawn as pixels.
 * No-ops on single-screen builds.
 */
void displayBeginFrame(LGFX& panel);
void displayPark(LGFX& panel);
