#pragma once
#include <time.h>

// PCF85063 at 0x51. Keeps time across power cuts from the on-board cell,
// which is the whole reason the clock still knows the date after an outage.
bool rtcBegin();                    // false if the chip does not answer
bool rtcValid();                    // false if the oscillator stopped (time is junk)
bool rtcRead(struct tm &out);       // local time, as stored
bool rtcWrite(const struct tm &in); // local time
