#include "services/clock.h"

#include <Arduino.h>
#include <Preferences.h>

#include <cstring>

#include "config.h"

namespace services::clock {

namespace {

constexpr char kPrefsNamespace[] = "clock";
constexpr char kKeyTz[] = "tz";
constexpr char kKeyH24[] = "h24";

/** Anything before 2023 means SNTP hasn't synced yet. */
constexpr time_t kMinValidEpoch = 1672531200;

char s_tz[64] = {};
bool s_h24 = false;
bool s_started = false;

void setDefaults() {
  strlcpy(s_tz, config::kDefaultTimeZone, sizeof(s_tz));
  s_h24 = false;
}

/** Trim surrounding spaces; reject empty or oversize strings. */
bool normalizeTz(const char* in, char* out, size_t out_len) {
  if (in == nullptr) {
    return false;
  }
  while (*in == ' ') {
    ++in;
  }
  size_t len = strlen(in);
  while (len > 0 && in[len - 1] == ' ') {
    --len;
  }
  if (len == 0 || len >= out_len) {
    return false;
  }
  memcpy(out, in, len);
  out[len] = '\0';
  return true;
}

}  // namespace

void init() {
  setDefaults();
  Preferences prefs;
  prefs.begin(kPrefsNamespace, true);
  if (prefs.isKey(kKeyTz)) {
    prefs.getString(kKeyTz, s_tz, sizeof(s_tz));
  }
  s_h24 = prefs.getBool(kKeyH24, false);
  prefs.end();
  if (s_tz[0] == '\0') {
    setDefaults();
  }
}

void start() {
  configTzTime(s_tz, config::kNtpServer1, config::kNtpServer2);
  if (!s_started) {
    Serial.printf("NTP started, TZ %s\n", s_tz);
  }
  s_started = true;
}

bool timeValid() { return time(nullptr) >= kMinValidEpoch; }

bool localNow(struct tm* out) {
  if (!timeValid()) {
    return false;
  }
  const time_t now = time(nullptr);
  localtime_r(&now, out);
  return true;
}

const char* timeZone() { return s_tz; }

bool use24h() { return s_h24; }

void saveFromPortal(const char* tz, const char* h24_checkbox_value) {
  char tz_buf[sizeof(s_tz)];
  const bool tz_ok = normalizeTz(tz, tz_buf, sizeof(tz_buf));
  if (!tz_ok) {
    Serial.println("Invalid time zone in portal — keeping previous");
  }
  const bool h24 = h24_checkbox_value != nullptr &&
                   strcmp(h24_checkbox_value, "T") == 0;

  Preferences prefs;
  prefs.begin(kPrefsNamespace, false);
  if (tz_ok) {
    prefs.putString(kKeyTz, tz_buf);
    strlcpy(s_tz, tz_buf, sizeof(s_tz));
  }
  prefs.putBool(kKeyH24, h24);
  prefs.end();
  s_h24 = h24;

  if (s_started) {
    start();  // re-apply TZ immediately
  }
}

void clear() {
  Preferences prefs;
  prefs.begin(kPrefsNamespace, false);
  prefs.remove(kKeyTz);
  prefs.remove(kKeyH24);
  prefs.end();
  setDefaults();
}

}  // namespace services::clock
