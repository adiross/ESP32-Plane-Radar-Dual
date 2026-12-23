#pragma once

#define LGFX_USE_V1
#include <LovyanGFX.hpp>

#include "config.h"

/** LovyanGFX device: GC9A01 on SPI. Pin values come from config.h. */
class LGFX : public lgfx::LGFX_Device {
  lgfx::Bus_SPI _bus;
  lgfx::Panel_GC9A01 _panel;

public:
  explicit LGFX(const config::DisplayPins& pins) {
    {
      auto cfg = _bus.config();
      cfg.spi_host = static_cast<spi_host_device_t>(pins.spi_host);
      cfg.freq_write = config::kDisplaySpiWriteHz;
      cfg.pin_sclk = static_cast<int>(pins.sclk);
      cfg.pin_mosi = static_cast<int>(pins.mosi);
      cfg.pin_miso = -1;
      cfg.pin_dc = static_cast<int>(pins.dc);
      _bus.config(cfg);
      _panel.setBus(&_bus);
    }
    {
      auto cfg = _panel.config();
      cfg.pin_cs = static_cast<int>(pins.cs);
      cfg.pin_rst = static_cast<int>(pins.rst);
      cfg.invert = config::kDisplayInvert;
      cfg.rgb_order = config::kDisplayRgbOrder;
      _panel.config(cfg);
    }
    setPanel(&_panel);
  }
};
