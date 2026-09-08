#pragma once
#include <stdint.h>

// Six slots per day, in chronological order. Sunrise is not a prayer, but it
// is the end of the Fajr window, so it belongs in the sequence: once Fajr has
// passed, the time you actually want to hear is sunrise, not Dhuhr.
#define S_FAJR    0
#define S_SUNRISE 1
#define S_DHUHR   2
#define S_ASR     3
#define S_MAGHRIB 4
#define S_ISHA    5
#define N_SLOTS   6

extern const char *SLOT_NAMES[N_SLOTS];

// True for the five slots that should sound the adhan.
static inline bool slotIsPrayer(int s) { return s != S_SUNRISE; }

// A whole year is 366 * 6 * uint16 = 4392 bytes, so the device caches years,
// not months, and runs entirely offline once it has one. Values are minutes
// past local midnight; 0xFFFF means "unknown".

bool prayerHaveYear(int year);
bool prayerGetDay(int year, int yday, uint16_t out[N_SLOTS]);   // yday 0-based

// Pulls a year from the Aladhan API as 12 monthly requests. Needs WiFi.
// Returns the number of months successfully stored (12 = complete).
int  prayerFetchYear(int year);

int  prayerDayOfYear(int year, int month, int day);             // 0-based
