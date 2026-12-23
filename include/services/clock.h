#pragma once

#include <ctime>

namespace services::clock {

/** Load saved time zone and 12/24 h setting from NVS. Call once at boot. */
void init();

/** Apply the time zone and start NTP sync. Call once Wi-Fi is up (safe to repeat). */
void start();

/** True once NTP has delivered a plausible wall-clock time. */
bool timeValid();

/** Local time now; false until timeValid(). */
bool localNow(struct tm* out);

/** POSIX TZ string, e.g. "EST5EDT,M3.2.0,M11.1.0". */
const char* timeZone();
bool use24h();

/** WiFi portal: TZ text field + "T" checkbox for 24-hour clock. */
void saveFromPortal(const char* tz, const char* h24_checkbox_value);

/** Back to defaults (e.g. with WiFi credential wipe). */
void clear();

}  // namespace services::clock
