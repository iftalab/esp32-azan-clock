// Azan clock - Sydney, Aladhan method 3 (MWL), non-Hanafi Asr.
//
//   PCF85063 RTC  keeps the date across power cuts
//   LittleFS      adhan.wav, a year of prayer times (3.6 KB), speech clips
//   WiFi          optional: NTP drift correction, and pulling a new year
//   ES8311 + amp  plays the adhan; ring on GPIO38 shows what is going on
//
// The device works with no network at all: the filesystem ships with prayer
// times baked in, so WiFi only improves accuracy.
//
// There is no display, so the board reports by speaking.
//
// Keys (active low, on the TCA9555):
//   Key1  tap  play the adhan; tap again while it plays to stop it
//   Key2  tap  say the next prayer and how long until it - or, during the
//              Fajr window, how long until sunrise
//   Key3  tap  cycle volume quiet / normal / loud (remembered across boots)
//         hold (1.2 s) re-sync: WiFi, NTP, refresh prayer times

#include <Wire.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include <LittleFS.h>
#include <Preferences.h>
#include <time.h>
#include <sys/time.h>

#include "config.h"
#include "secrets.h"
#include "audio.h"
#include "speech.h"
#include "ring.h"
#include "rtc.h"
#include "prayer.h"
#include "provision.h"

static uint16_t todayTimes[N_SLOTS];
static bool     haveToday = false;
static bool     fired[N_SLOTS] = {false};
static int      curYday   = -1;
static int      curYear   = -1;
static bool     timeValid = false;
static uint32_t playStart = 0;

// Volume presets. The ES8311 scale is +0.5 dB per step around reg 191 = 0 dB,
// so these are roughly -11.5 / -4 / +2.5 dB. Anything past ~78 hurts.
static const int  VOL_LEVELS[3] = {68, 72, 76};
static const char *VOL_NAMES[3] = {"quiet", "normal", "loud"};
static int volIdx = 1;
static Preferences prefs;

// ------------------------------------------------------------------- keys

static uint8_t keysRaw() {
  Wire.beginTransmission(TCA9555_ADDR);
  Wire.write(REG_INPUT_1);
  if (Wire.endTransmission(true) != 0) return 0;
  if (Wire.requestFrom((uint8_t)TCA9555_ADDR, (uint8_t)1) != 1) return 0;
  uint8_t v = Wire.read();
  return (uint8_t)(~v) & (KEY1_BIT | KEY2_BIT | KEY3_BIT);   // active low
}

// Called from inside playback, roughly every 32 ms: drives the ring and
// listens for a key to cut the adhan short. Keys are ignored for the first
// second so the press that started a test does not immediately stop it.
static bool playbackTick() {
  ringSpin(0, 110, 255);
  if (millis() - playStart < 1000) return false;
  return keysRaw() != 0;
}

// ------------------------------------------------------------------- time

// Firmware before the move to Sydney stored local Dubai time in the RTC.
// Until this build has written UTC once, the RTC contents are not trusted.
static bool rtcHoldsUtc() { return prefs.getBool("rtcutc", false); }

static void rtcWriteUtc(time_t epoch) {
  if (rtcWrite(epoch) && !rtcHoldsUtc()) prefs.putBool("rtcutc", true);
}

static void applyRtcToSystem() {
  time_t epoch;
  if (!rtcRead(epoch)) return;            // UTC, so no TZ or DST involved
  if (epoch < 1700000000) return;         // clearly nonsense, ignore
  struct timeval tv = { .tv_sec = epoch, .tv_usec = 0 };
  settimeofday(&tv, nullptr);
  timeValid = true;
}

// Parses the compiler's __DATE__ / __TIME__ ("Sep  3 2026", "23:09:41").
// Last-resort seed so a board that has never seen WiFi still runs a clock.
static void seedFromBuildTime() {
  static const char *MON = "JanFebMarAprMayJunJulAugSepOctNovDec";
  char mon[4] = {0};
  struct tm t = {};
  int day, year, hh, mm, ss;
  if (sscanf(__DATE__, "%3s %d %d", mon, &day, &year) != 3) return;
  if (sscanf(__TIME__, "%d:%d:%d", &hh, &mm, &ss) != 3) return;
  const char *p = strstr(MON, mon);
  if (!p) return;
  t.tm_mon = (p - MON) / 3;  t.tm_mday = day;  t.tm_year = year - 1900;
  t.tm_hour = hh;  t.tm_min = mm;  t.tm_sec = ss;
  t.tm_isdst = -1;                        // build host's wall clock; let TZ decide
  time_t epoch = mktime(&t);
  struct timeval tv = { .tv_sec = epoch, .tv_usec = 0 };
  settimeofday(&tv, nullptr);
  rtcWriteUtc(epoch);
  timeValid = true;
  Serial.printf("clock: seeded from build time %s %s (approximate)\n",
                __DATE__, __TIME__);
}

static bool ntpSync() {
  if (WiFi.status() != WL_CONNECTED) return false;
  configTzTime(TZ_SPEC, "pool.ntp.org", "time.google.com", "time.cloudflare.com");
  struct tm t;
  if (!getLocalTime(&t, NTP_TIMEOUT_MS)) {
    Serial.println("ntp: no answer");
    return false;
  }
  rtcWriteUtc(time(nullptr));             // RTC now survives the next outage
  timeValid = true;
  Serial.printf("ntp: %04d-%02d-%02d %02d:%02d:%02d\n", t.tm_year + 1900,
                t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec);
  return true;
}

// A network sent from a phone (hold Key2) wins over secrets.h. Until a phone
// has paired once, secrets.h is used exactly as before. The phone's network
// lives in the WiFi driver's own NVS storage; "phonewifi" just says to use it.
static bool pairedFromPhone() { return prefs.getBool("phonewifi", false); }

static bool wifiHaveCreds() {
  return pairedFromPhone() || strcmp(WIFI_SSID, "YOUR_WIFI_NAME") != 0;
}

// Starts joining the chosen network and returns at once.
static bool wifiBegin() {
  if (!wifiHaveCreds()) {
    Serial.println("wifi: no network saved - hold Key2 to pair from a phone");
    return false;
  }
  WiFi.mode(WIFI_STA);
  if (pairedFromPhone()) {
    wifi_config_t c = {};
    esp_wifi_get_config(WIFI_IF_STA, &c);
    Serial.printf("wifi: joining %s (paired from phone) ", (const char *)c.sta.ssid);
    WiFi.begin();                         // saved config
  } else {
    Serial.printf("wifi: joining %s ", WIFI_SSID);
    WiFi.begin(WIFI_SSID, WIFI_PASS);
  }
  return true;
}

static bool wifiConnect() {
  if (pairActive()) return WiFi.status() == WL_CONNECTED;   // pairing owns the radio
  if (!wifiBegin()) return false;
  uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < WIFI_TIMEOUT_MS) {
    delay(250);
    Serial.print(".");
  }
  bool ok = WiFi.status() == WL_CONNECTED;
  Serial.println(ok ? " ok" : " failed");
  if (ok) Serial.printf("wifi: %s\n", WiFi.localIP().toString().c_str());
  return ok;
}

// -------------------------------------------------------------- scheduling

// Loads the day's six times and marks anything already past as done, so a
// mid-afternoon reboot does not fire Dhuhr on the way up. Sunrise is marked
// fired unconditionally - it is announced, never sounded.
static void loadDay(const struct tm &now) {
  curYear = now.tm_year + 1900;
  curYday = now.tm_yday;
  haveToday = prayerGetDay(curYear, curYday, todayTimes);

  int nowMin = now.tm_hour * 60 + now.tm_min;
  for (int i = 0; i < N_SLOTS; i++)
    fired[i] = (!haveToday || !slotIsPrayer(i)) ? true : (todayTimes[i] <= nowMin);

  if (!haveToday) {
    Serial.printf("no prayer times cached for %04d day %d\n", curYear, curYday);
    return;
  }
  Serial.printf("%04d-%02d-%02d:", curYear, now.tm_mon + 1, now.tm_mday);
  for (int i = 0; i < N_SLOTS; i++)
    Serial.printf("  %s %02d:%02d", SLOT_NAMES[i], todayTimes[i] / 60,
                  todayTimes[i] % 60);
  Serial.println();
}

// Which slot is next, and how far away in minutes. Because sunrise sits in the
// list, the answer between Fajr and sunrise is sunrise - the end of the Fajr
// window - rather than Dhuhr, which is what you actually want to hear then.
// Rolls over midnight into tomorrow's Fajr for the evening.
static bool nextPrayer(const struct tm &now, int &idx, int &minsAway) {
  if (!haveToday) return false;
  int nowMin = now.tm_hour * 60 + now.tm_min;
  for (int i = 0; i < N_SLOTS; i++) {
    if (todayTimes[i] > nowMin) { idx = i; minsAway = todayTimes[i] - nowMin; return true; }
  }
  uint16_t tmr[N_SLOTS];
  int y = now.tm_year + 1900;
  int yd = now.tm_yday + 1;
  if (!prayerGetDay(y, yd, tmr) && !prayerGetDay(y + 1, 0, tmr)) return false;
  idx = S_FAJR;
  minsAway = (1440 - nowMin) + tmr[S_FAJR];
  return true;
}

static void playAdhan(const char *why) {
  Serial.printf("### %s - adhan\n", why);
  playStart = millis();
  audioAmplifier(true);
  bool complete = audioPlayWav(WAV_PATH, playbackTick);
  audioAmplifier(false);
  ringOff();
  Serial.println(complete ? "adhan finished" : "adhan stopped");

  // The key that stopped playback is probably still down. Wait it out, or the
  // release registers as a fresh tap and the adhan immediately starts again.
  uint32_t t0 = millis();
  while (keysRaw() && millis() - t0 < 5000) delay(20);
  delay(80);
}

static void ensureYear(int year) {
  if (prayerHaveYear(year)) return;
  if (WiFi.status() != WL_CONNECTED) {
    Serial.printf("prayer: %d missing and offline\n", year);
    return;
  }
  prayerFetchYear(year);
}

static void printStatus() {
  struct tm now;
  if (!timeValid || !getLocalTime(&now, 100)) {
    Serial.println("status: time not set");
    return;
  }
  Serial.printf("status: %02d:%02d  wifi=%s  times=%s  volume=%s\n",
                now.tm_hour, now.tm_min,
                WiFi.status() == WL_CONNECTED ? "up" : "down",
                haveToday ? "ok" : "MISSING", VOL_NAMES[volIdx]);
  int idx, mins;
  if (nextPrayer(now, idx, mins))
    Serial.printf("next: %s in %dh%02dm\n", SLOT_NAMES[idx], mins / 60, mins % 60);
}

static void sayNextPrayer() {
  struct tm now;
  int idx, mins;
  if (!timeValid || !getLocalTime(&now, 100) || !nextPrayer(now, idx, mins)) {
    speakNextPrayer(-1, 0);
    return;
  }
  speakNextPrayer(idx, mins);
}

static void startPairing() {
  if (pairStart(PAIR_TIMEOUT_MS)) speakClip("pair");
  else                            speakClip("pairend");
}

// Acts on whatever the BLE pairing reported since the last call.
static void pollPairing() {
  switch (pairPoll()) {
    case PAIR_NONE:
      return;
    case PAIR_BAD_CREDS:
      speakClip("pairbad");
      return;
    case PAIR_CONNECTED: {
      prefs.putBool("phonewifi", true);
      Serial.printf("wifi: %s\n", WiFi.localIP().toString().c_str());
      speakClip("paired");
      struct tm t;
      if (ntpSync() && getLocalTime(&t, 100)) {
        ensureYear(t.tm_year + 1900);
        loadDay(t);
      }
      printStatus();
      return;
    }
    case PAIR_STOPPED:
      speakClip("pairend");
      wifiBegin();                        // back to the previous network, if any
      return;
  }
}

static void resync() {
  Serial.println("re-sync");
  ringSolid(0, 0, 120);
  if (WiFi.status() != WL_CONNECTED) wifiConnect();
  bool ok = ntpSync();
  struct tm t;
  if (ok && getLocalTime(&t, 100)) {
    prayerFetchYear(t.tm_year + 1900);
    loadDay(t);
  }
  ringOff();
  printStatus();
  speakClip(ok ? "synced" : "offline");
}

// ------------------------------------------------------------------ setup

void setup() {
  Serial.begin(115200);
  delay(2500);                       // native USB CDC needs a moment
  Serial.println("\n=== azan clock ===");

  Wire.begin(I2C_SDA, I2C_SCL);
  ringBegin();
  ringSolid(60, 30, 0);              // amber while booting

  setenv("TZ", TZ_SPEC, 1);
  tzset();

  prefs.begin("azan", false);
  volIdx = prefs.getInt("vol", 1);
  if (volIdx < 0 || volIdx > 2) volIdx = 1;

  if (!LittleFS.begin(false)) {
    Serial.println("LittleFS mount failed");
    ringSolid(255, 0, 0);
    return;
  }

  if (!audioBegin()) { ringSolid(255, 0, 0); return; }
  audioSetVolume(VOL_LEVELS[volIdx]);
  audioAmplifier(false);

  if (!rtcBegin()) Serial.println("rtc: not responding");
  else if (!rtcHoldsUtc()) Serial.println("rtc: holds old local-time format, ignoring");
  else if (rtcValid()) { applyRtcToSystem(); Serial.println("rtc: time restored"); }
  else Serial.println("rtc: oscillator was stopped, time unknown");

  bool online = wifiConnect();
  bool pairAtBoot = !wifiHaveCreds();     // nothing to join: offer pairing
  if (online) {
    ntpSync();
    struct tm t;
    if (timeValid && getLocalTime(&t, 100)) ensureYear(t.tm_year + 1900);
  }
  if (!timeValid) seedFromBuildTime();

  if (timeValid) {
    struct tm now;
    getLocalTime(&now, 100);
    loadDay(now);
  }
  printStatus();

  // Audible proof the firmware is up, then a spoken summary. Rising chime
  // means armed; low two-tone means look at the serial log.
  bool ready = timeValid && haveToday;
  audioChime(ready);
  ringSweep(ready ? 0 : 255, ready ? 180 : 0, ready ? 80 : 0);
  if (!timeValid)      speakClip("noclock");
  else if (!online)    speakClip("offline");
  else                 speakClip("ready");
  if (pairAtBoot)      startPairing();
  delay(200);
  sayNextPrayer();

  Serial.println(ready ? "armed" : "NOT armed - see above");

#if BOOT_DEMO
  // Demo pass so a power-on visibly and audibly proves the whole chain.
  // Any key cuts it short. Does not touch fired[], so the next real prayer
  // still sounds normally.
  delay(400);
  playAdhan("boot demo");
#endif
}

// ------------------------------------------------------------------- loop

#define HOLD_MS 1200

void loop() {
  static uint8_t  prevKeys = 0;
  static uint32_t downAt[3] = {0, 0, 0};
  static bool     handledHold[3] = {false, false, false};
  static uint32_t lastTick = 0;
  static int      lastMin  = -1;
  static int      lastSyncDay = -1;

  // ---- keys: tap fires on release, hold fires as soon as the time is up
  uint8_t keys = keysRaw();
  bool consumed = false;          // set when an action blocked for a while
  for (int k = 0; k < 3; k++) {
    uint8_t bit = KEY1_BIT << k;
    bool now = keys & bit, before = prevKeys & bit;

    if (now && !before) { downAt[k] = millis(); handledHold[k] = false; }

    if (now && !handledHold[k] && millis() - downAt[k] >= HOLD_MS) {
      handledHold[k] = true;
      if (k == 1) {                               // Key2 held
        if (pairActive()) pairStop(); else startPairing();
        consumed = true;
      }
      if (k == 2) { resync(); consumed = true; }  // Key3 held
    }

    if (!now && before && !handledHold[k]) {      // tap
      if (k == 0) { playAdhan("key1"); consumed = true; }
      if (k == 1) { sayNextPrayer();  consumed = true; }
      if (k == 2) {
        volIdx = (volIdx + 1) % 3;
        prefs.putInt("vol", volIdx);
        audioSetVolume(VOL_LEVELS[volIdx]);
        Serial.printf("volume: %s (%d)\n", VOL_NAMES[volIdx], VOL_LEVELS[volIdx]);
        speakVolume(VOL_NAMES[volIdx]);
        consumed = true;
      }
    }
  }
  // After a long action the snapshot at the top of the loop is stale; re-read
  // so a key held through it is not seen as a brand new press.
  prevKeys = consumed ? keysRaw() : keys;
  if (consumed) for (int k = 0; k < 3; k++) handledHold[k] = true;

  pollPairing();

  if (millis() - lastTick < 250) { delay(10); return; }
  lastTick = millis();

  struct tm now;
  if (!timeValid || !getLocalTime(&now, 50)) {
    ringBreathe(120, 0, 0);          // red: no idea what time it is
    return;
  }

  if (now.tm_yday != curYday || now.tm_year + 1900 != curYear) loadDay(now);

  int nowMin = now.tm_hour * 60 + now.tm_min;

  if (nowMin != lastMin) {
    lastMin = nowMin;

    if (haveToday) {
      for (int i = 0; i < N_SLOTS; i++) {
        if (!fired[i] && nowMin >= todayTimes[i]) {
          fired[i] = true;
          // Only sound it if we are within a couple of minutes; a late boot or
          // a clock jump should not replay a prayer from hours ago.
          if (nowMin - todayTimes[i] <= 2) playAdhan(SLOT_NAMES[i]);
        }
      }
    }

    // Quiet hour for housekeeping: NTP drift, and next year's table.
    if (now.tm_hour == 3 && now.tm_min == 17 && lastSyncDay != now.tm_yday &&
        !pairActive()) {
      lastSyncDay = now.tm_yday;
      Serial.println("nightly sync");
      if (WiFi.status() != WL_CONNECTED) wifiConnect();
      if (ntpSync()) {
        ensureYear(now.tm_year + 1900);
        if (now.tm_mon == 11) ensureYear(now.tm_year + 1901);
      }
    }
  }

  // ---- idle ring: green normally, amber in the run-up to a prayer
  int idx, mins;
  if (pairActive())                            ringBreathe(0, 40, 255);
  else if (!haveToday)                         ringBreathe(120, 40, 0);
  else if (nextPrayer(now, idx, mins) && mins <= PREPRAYER_WARN_MIN)
                                               ringBreathe(255, 90, 0);
  else                                         ringBreathe(0, 90, 40);
}
