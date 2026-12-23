#pragma once

#include <cstdint>

#include <driver/gpio.h>
#include <hal/spi_types.h>

namespace config {

// --- Wi-Fi portal ---
constexpr char kPortalApName[] = "PlaneRadar-Setup";
constexpr char kPortalIp[] = "192.168.4.1";
/** mDNS host (no ".local" suffix); browser: http://plane-radar.local */
constexpr char kPortalHostname[] = "plane-radar";
constexpr char kPortalHostUrl[] = "plane-radar.local";

/** Per-attempt STA connect wait (ms); retried kWifiConnectAttempts times. */
constexpr unsigned long kWifiConnectAttemptMs = 15000;
constexpr uint8_t kWifiConnectAttempts = 3;
constexpr unsigned long kWifiPortalTimeoutSec = 0;  // 0 = no timeout while configuring
constexpr unsigned long kWifiConnectingFrameMs = 50;
/** Wait after disconnect before reconnecting (avoids portal on brief drops). */
constexpr unsigned long kWifiDownGraceMs = 4000;
/** Minimum interval between background reconnect tries. */
constexpr unsigned long kWifiReconnectIntervalMs = 15000;

// --- BOOT button (active LOW): GPIO9 on the C3 Super Mini, GPIO0 on ESP32 DevKit ---
#ifdef PLANE_RADAR_DUAL
constexpr gpio_num_t kBootPin = GPIO_NUM_0;
#else
constexpr gpio_num_t kBootPin = GPIO_NUM_9;
#endif
constexpr unsigned long kBootResetHoldMs = 3000UL;
/** Ignore BOOT taps shorter than this (debounce). */
constexpr unsigned long kBootTapMinMs = 40UL;

// --- Display: GC9A01 1.28" round 240×240 (SPI) ---
struct DisplayPins {
  int spi_host;
  gpio_num_t sclk;  // display SCL
  gpio_num_t mosi;  // display SDA
  gpio_num_t dc;
  gpio_num_t cs;
  gpio_num_t rst;
};

#ifdef PLANE_RADAR_DUAL
// ESP32 DevKit: both screens share one SPI bus (SCL=D18, SDA=D23); each has its
// own CS / DC / RST. Only draw to them from one task.
/** Screen 1 — radar. */
constexpr DisplayPins kRadarDisplayPins = {SPI3_HOST,   GPIO_NUM_18, GPIO_NUM_23,
                                           GPIO_NUM_2,  GPIO_NUM_5,  GPIO_NUM_4};
/** Screen 2 — clock + aircraft details (DC = board label TX2, CS = RX2). */
constexpr DisplayPins kInfoDisplayPins = {SPI3_HOST,   GPIO_NUM_18, GPIO_NUM_23,
                                          GPIO_NUM_17, GPIO_NUM_16, GPIO_NUM_21};
#else
constexpr DisplayPins kRadarDisplayPins = {SPI2_HOST,   GPIO_NUM_4, GPIO_NUM_3,
                                           GPIO_NUM_10, GPIO_NUM_1, GPIO_NUM_0};
#endif

constexpr int kDisplayWidth = 240;
constexpr int kDisplayHeight = 240;

#ifdef PLANE_RADAR_DUAL
// Two panels on one set of jumper wires: 40 MHz showed static, so run slower.
constexpr uint32_t kDisplaySpiWriteHz = 20000000;
#else
constexpr uint32_t kDisplaySpiWriteHz = 40000000;
#endif
// GC9A01 modules often need invert + BGR for correct black/green output
constexpr bool kDisplayInvert = true;
// BGR panel driven as BGR, so colours need no swapping anywhere in the UI.
constexpr bool kDisplayRgbOrder = false;

// --- Radar center defaults (overridden via WiFi setup portal) ---
constexpr double kDefaultRadarLat = 52.3676;
constexpr double kDefaultRadarLon = 4.9041;

/** Poll adsb.fi (API public limit: 1 req/s). */
constexpr unsigned long kAdsbFetchIntervalMs = 5000;
/** Redraw cadence; aircraft are dead-reckoned along their track/speed so motion
 *  is smooth. ~4 Hz = 250 ms (panel scanout caps at ~24 Hz; the full-frame
 *  recompose+present is the practical limit ~10-15 Hz). */
constexpr unsigned long kRadarRedrawIntervalMs = 250;
/** Legacy scale unused — fetch uses radar::fetchRadiusKm() to screen edge. */
constexpr float kAdsbFetchRadiusScale = 1.0f;
/** false = hide aircraft with alt_baro "ground"; true = show them too. */
constexpr bool kAdsbShowGroundAircraft = false;

// --- Highlighted aircraft and clock ---
/** How long each aircraft stays highlighted before the next one. */
constexpr unsigned long kInfoRotateMs = 5000;
/** Single screen: show the radar this long after a range tap, even if it is empty. */
constexpr unsigned long kRangePeekMs = 6000;
/** Info screen redraw cadence (clock seconds + rotation). */
constexpr unsigned long kInfoRedrawIntervalMs = 500;
/** Altitude colours: amber below the first, blue from the second, green between. */
constexpr int kAltLowBelowFt = 10000;
constexpr int kAltHighFromFt = 25000;
/** Climb / descent arrow appears at this vertical speed (ft/min) or more. */
constexpr int kClimbArrowMinFpm = 300;
/** Alert ring: at or below this altitude (above sea level) and this close. */
constexpr int kLowFlyerMaxFt = 2500;
constexpr float kLowFlyerMaxKm = 3.0f;
/** Local hours for the darker night colours (start may be later than end). */
constexpr int kNightStartHour = 22;
constexpr int kNightEndHour = 7;
/** Default POSIX TZ (Eastern, with DST); changeable in the setup portal. */
constexpr char kDefaultTimeZone[] = "EST5EDT,M3.2.0,M11.1.0";
constexpr char kNtpServer1[] = "pool.ntp.org";
constexpr char kNtpServer2[] = "time.google.com";

// --- UI colors (RGB565) — status screens ---
constexpr uint16_t kColorBlack = 0x0000;
constexpr uint16_t kColorYellow = 0xFFE0;
constexpr uint16_t kTextOnYellow = kColorBlack;
constexpr uint16_t kTextOnBlack = 0xFFFF;

}  // namespace config
