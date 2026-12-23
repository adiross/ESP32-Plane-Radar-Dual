#include "hardware/display.h"

#include <Arduino.h>

#include "hardware/display_font.h"

LGFX tft(config::kRadarDisplayPins);
#ifdef PLANE_RADAR_DUAL
LGFX tft_info(config::kInfoDisplayPins);
#endif

void displayBeginFrame(LGFX& panel) {
#ifdef PLANE_RADAR_DUAL
  panel.setRotation(0);  // MADCTL + COLMOD, and drops the cached draw window
#else
  (void)panel;
#endif
}

void displayPark(LGFX& panel) {
#ifdef PLANE_RADAR_DUAL
  // Any parameterless command ends RAMWR; this one just repeats the current mode.
  panel.invertDisplay(false);
#else
  (void)panel;
#endif
}

void displayInit() {
#ifdef PLANE_RADAR_DUAL
  // Shared SPI bus: deselect both panels before either one is initialised, so
  // neither listens to commands meant for the other.
  for (const gpio_num_t cs :
       {config::kRadarDisplayPins.cs, config::kInfoDisplayPins.cs}) {
    pinMode(static_cast<uint8_t>(cs), OUTPUT);
    digitalWrite(static_cast<uint8_t>(cs), HIGH);
  }
#endif
  tft.init();
  tft.setRotation(0);
  tft.setBrightness(255);
  tft.setTextWrap(false);
#ifdef PLANE_RADAR_DUAL
  displayPark(tft);
  tft_info.init();
  tft_info.setRotation(0);
  tft_info.setBrightness(255);
  tft_info.setTextWrap(false);
  tft_info.fillScreen(config::kColorBlack);
  displayPark(tft_info);
  // Softer edges on the shared wires: less ringing and crosstalk into CS / DC.
  gpio_set_drive_capability(config::kRadarDisplayPins.sclk, GPIO_DRIVE_CAP_1);
  gpio_set_drive_capability(config::kRadarDisplayPins.mosi, GPIO_DRIVE_CAP_1);
#endif
  displayFontInit();
}
