#pragma once
#include <stdint.h>

// WiFi setup from a phone over BLE. Speaks Espressif's provisioning protocol,
// so the free "ESP BLE Provisioning" app (iOS / Android) is the phone side -
// no custom app. Non-blocking: the prayer scheduler keeps running throughout.

enum PairEvent {
  PAIR_NONE,        // nothing new (idle, or still waiting for the phone)
  PAIR_CONNECTED,   // phone sent credentials and the clock joined that network
  PAIR_BAD_CREDS,   // join failed; still pairing, the phone can retry
  PAIR_STOPPED,     // timed out or cancelled without a new network
};

bool      pairStart(uint32_t timeoutMs);  // false if BLE could not start
void      pairStop();                     // cancel; reported as PAIR_STOPPED
bool      pairActive();
PairEvent pairPoll();                     // call from loop(); each event once
