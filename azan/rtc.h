#pragma once
#include <time.h>

// PCF85063 at 0x51. Keeps time across power cuts from the on-board cell,
// which is the whole reason the clock still knows the date after an outage.
bool rtcBegin();                    // false if the chip does not answer
bool rtcValid();                    // false if the oscillator stopped (time is junk)
// The chip holds UTC, never local time: local time is ambiguous for an hour
// every year once the zone has daylight saving.
bool rtcRead(time_t &epoch);        // UTC seconds since 1970
bool rtcWrite(time_t epoch);
