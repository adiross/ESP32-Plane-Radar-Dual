#include "ui/area_map.h"

#include <Arduino.h>
#include <esp_partition.h>

#include <algorithm>
#include <cmath>
#include <cstring>

#include "services/radar_location.h"
#include "ui/flight_theme.h"
#include "ui/radar_range.h"
#include "ui/radar_theme.h"

namespace ui::area_map {

namespace {

constexpr char kMagic[8] = "PRMAP01";
constexpr uint32_t kMaxSide = 4096;
constexpr double kKmPerDeg = 111.0;  // same flat projection as the radar

struct Header {
  char magic[8];
  float lat;
  float lon;
  uint32_t level_count;
};

/** One image per range preset; `rows` is the offset of its row table. */
struct Level {
  float m_per_px;
  uint32_t width;
  uint32_t height;
  uint32_t rows;
};

const uint8_t* s_map = nullptr;
uint32_t s_size = 0;

/** Map the partition into memory once; it is read straight from flash. */
bool open() {
  static bool tried = false;
  if (tried) {
    return s_map != nullptr;
  }
  tried = true;
  const esp_partition_t* part = esp_partition_find_first(
      ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_SPIFFS, nullptr);
  Header header;
  if (part == nullptr || esp_partition_read(part, 0, &header, sizeof(header)) != ESP_OK ||
      memcmp(header.magic, kMagic, sizeof(kMagic)) != 0 ||
      header.level_count != radar::kRangePresetCount) {
    Serial.println("map: none on this board");
    return false;
  }
  const void* data = nullptr;
  spi_flash_mmap_handle_t handle;
  if (esp_partition_mmap(part, 0, part->size, SPI_FLASH_MMAP_DATA, &data, &handle) !=
      ESP_OK) {
    Serial.println("map: could not be opened");
    return false;
  }
  s_map = static_cast<const uint8_t*>(data);
  s_size = part->size;
  Serial.println("map: loaded");
  return true;
}

uint8_t toRgb332(uint16_t c) {
  return ((c >> 8) & 0xE0) | ((c >> 6) & 0x1C) | ((c >> 3) & 0x03);
}

}  // namespace

void draw(uint8_t* frame) {
  if (frame == nullptr || !open()) {
    return;
  }
  const Header& header = *reinterpret_cast<const Header*>(s_map);
  const Level& level =
      reinterpret_cast<const Level*>(s_map + sizeof(Header))[radar::rangeIndex()];
  if (level.width == 0 || level.width > kMaxSide || level.height == 0 ||
      level.height > kMaxSide || level.rows % 4 != 0 ||
      level.rows + (level.height + 1) * 4 > s_size) {
    return;
  }

  const flight::Palette& p = flight::palette();
  // Class order matches scripts/build_map.py; land keeps the background.
  const uint8_t colors[8] = {toRgb332(p.background), toRgb332(p.map_city),
                             toRgb332(p.map_airport), toRgb332(p.map_water),
                             toRgb332(p.map_road), toRgb332(p.map_highway),
                             toRgb332(p.background), toRgb332(p.background)};

  // Map pixel under the top-left corner of the screen.
  const double px_per_deg = kKmPerDeg * 1000.0 / level.m_per_px;
  const double east = (services::location::lon() - header.lon) * px_per_deg *
                      cos(header.lat * 0.017453292519943295);
  const double north = (services::location::lat() - header.lat) * px_per_deg;
  if (fabs(east) > kMaxSide || fabs(north) > kMaxSide) {
    return;
  }
  const int left = static_cast<int>(level.width / 2 + lround(east)) - radar::kCenterX;
  const int top = static_cast<int>(level.height / 2 - lround(north)) - radar::kCenterY;

  const uint32_t* rows = reinterpret_cast<const uint32_t*>(s_map + level.rows);
  for (int y = 0; y < radar::kSize; ++y) {
    const int row = top + y;
    if (row < 0 || row >= static_cast<int>(level.height)) {
      continue;
    }
    const uint32_t end = std::min(rows[row + 1], s_size);
    uint8_t* out = frame + y * radar::kSize;
    int x = -left;  // screen column of the current run
    for (uint32_t i = rows[row]; i < end && x < radar::kSize; ++i) {
      const int run = s_map[i] & 0x1F;
      const int from = std::max(x, 0);
      const int to = std::min(x + run, radar::kSize);
      if (to > from) {
        memset(out + from, colors[s_map[i] >> 5], to - from);
      }
      x += run;
    }
  }
}

}  // namespace ui::area_map
