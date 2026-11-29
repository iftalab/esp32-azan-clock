#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <LittleFS.h>
#include "prayer.h"
#include "config.h"

const char *SLOT_NAMES[N_SLOTS] = {"Fajr", "Sunrise", "Dhuhr", "Asr",
                                   "Maghrib", "Isha"};

#define DAYS 366
#define SLOTS (DAYS * N_SLOTS)
#define UNKNOWN 0xFFFF

// These keys appear in this order inside each day's "timings" object, so a
// single forward scan picks them all up; "Sunset" sits between Asr and Maghrib
// and is skipped by simply searching past it.
// The trailing quote matters: meta carries "Fajr":18.2 with no quote, and we
// must not match that.
static const char *KEYS[N_SLOTS] = {
  "\"Fajr\":\"", "\"Sunrise\":\"", "\"Dhuhr\":\"", "\"Asr\":\"",
  "\"Maghrib\":\"", "\"Isha\":\""
};

static bool isLeap(int y) { return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0; }

int prayerDayOfYear(int year, int month, int day) {
  static const int cum[12] = {0,31,59,90,120,151,181,212,243,273,304,334};
  int d = cum[month - 1] + (day - 1);
  if (month > 2 && isLeap(year)) d++;
  return d;
}

static int daysInMonth(int year, int month) {
  static const int dm[12] = {31,28,31,30,31,30,31,31,30,31,30,31};
  if (month == 2 && isLeap(year)) return 29;
  return dm[month - 1];
}

static void yearPath(int year, char *buf, size_t n) {
  snprintf(buf, n, "/p%04d.bin", year);
}

bool prayerHaveYear(int year) {
  char path[24];
  yearPath(year, path, sizeof(path));
  File f = LittleFS.open(path, "r");
  if (!f) return false;
  bool ok = f.size() == SLOTS * sizeof(uint16_t);
  f.close();
  return ok;
}

bool prayerGetDay(int year, int yday, uint16_t out[N_SLOTS]) {
  if (yday < 0 || yday >= DAYS) return false;
  char path[24];
  yearPath(year, path, sizeof(path));
  File f = LittleFS.open(path, "r");
  if (!f) return false;
  bool ok = f.seek(yday * N_SLOTS * sizeof(uint16_t)) &&
            f.read((uint8_t *)out, N_SLOTS * sizeof(uint16_t)) ==
                N_SLOTS * sizeof(uint16_t);
  f.close();
  if (!ok) return false;
  for (int i = 0; i < N_SLOTS; i++) if (out[i] == UNKNOWN) return false;
  return true;
}

// --------------------------------------------------------------- fetching

// Pulls one month and drops the parsed times into `table` at the right yday.
static bool fetchMonth(int year, int month, uint16_t *table, char *buf, size_t bufSize) {
  char url[192];
  snprintf(url, sizeof(url),
           "https://api.aladhan.com/v1/calendar/%d/%d"
           "?latitude=%s&longitude=%s&method=%d&school=%d&timezonestring=%s",
           year, month, LAT, LON, METHOD, SCHOOL, TZ_NAME);

  WiFiClientSecure client;
  client.setInsecure();          // prayer times are not a secret; no CA bundle
  client.setTimeout(15);

  HTTPClient http;
  if (!http.begin(client, url)) return false;
  http.setTimeout(20000);
  int code = http.GET();
  if (code != 200) {
    Serial.printf("  month %2d: HTTP %d\n", month, code);
    http.end();
    return false;
  }

  WiFiClient *stream = http.getStreamPtr();
  size_t len = 0;
  uint32_t lastData = millis();
  while (http.connected() && len < bufSize - 1) {
    size_t avail = stream->available();
    if (avail) {
      int got = stream->readBytes(buf + len, min(avail, bufSize - 1 - len));
      if (got <= 0) break;
      len += got;
      lastData = millis();
    } else {
      if (millis() - lastData > 8000) break;
      delay(5);
    }
  }
  buf[len] = 0;
  http.end();

  int n = daysInMonth(year, month);
  const char *pos = buf;
  int parsed = 0;
  for (int d = 1; d <= n; d++) {
    uint16_t t[N_SLOTS];
    bool dayOk = true;
    for (int k = 0; k < N_SLOTS; k++) {
      const char *p = strstr(pos, KEYS[k]);
      if (!p) { dayOk = false; break; }
      p += strlen(KEYS[k]);
      if (!isdigit((unsigned char)p[0]) || !isdigit((unsigned char)p[1]) ||
          p[2] != ':' ||
          !isdigit((unsigned char)p[3]) || !isdigit((unsigned char)p[4])) {
        dayOk = false;
        break;
      }
      int hh = (p[0] - '0') * 10 + (p[1] - '0');
      int mm = (p[3] - '0') * 10 + (p[4] - '0');
      t[k] = hh * 60 + mm;
      pos = p + 5;
    }
    if (!dayOk) break;
    int yd = prayerDayOfYear(year, month, d);
    memcpy(&table[yd * N_SLOTS], t, sizeof(t));
    parsed++;
  }

  Serial.printf("  month %2d: %d/%d days\n", month, parsed, n);
  return parsed == n;
}

int prayerFetchYear(int year) {
  // 40 KB of JSON per month. PSRAM, so it does not squeeze the audio buffers.
  const size_t BUFSZ = 96 * 1024;
  char *buf = (char *)ps_malloc(BUFSZ);
  uint16_t *table = (uint16_t *)ps_malloc(SLOTS * sizeof(uint16_t));
  if (!buf || !table) {
    Serial.println("prayer: out of memory");
    if (buf) free(buf);
    if (table) free(table);
    return 0;
  }
  for (int i = 0; i < SLOTS; i++) table[i] = UNKNOWN;

  // Start from whatever is already cached so a partial refresh cannot lose data.
  char path[24];
  yearPath(year, path, sizeof(path));
  File old = LittleFS.open(path, "r");
  if (old && old.size() == SLOTS * sizeof(uint16_t))
    old.read((uint8_t *)table, SLOTS * sizeof(uint16_t));
  if (old) old.close();

  Serial.printf("prayer: fetching %d\n", year);
  int good = 0;
  for (int m = 1; m <= 12; m++) {
    if (fetchMonth(year, m, table, buf, BUFSZ)) good++;
    delay(200);            // be polite to the API
  }

  if (good > 0) {
    File f = LittleFS.open(path, "w");
    if (f) {
      f.write((const uint8_t *)table, SLOTS * sizeof(uint16_t));
      f.close();
      Serial.printf("prayer: wrote %s (%d/12 months)\n", path, good);
    } else {
      Serial.println("prayer: could not write cache");
      good = 0;
    }
  }

  free(buf);
  free(table);
  return good;
}
