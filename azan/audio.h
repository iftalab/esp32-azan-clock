#pragma once
#include <stdint.h>

// Chain: LittleFS (WAV) -> I2S -> ES8311 -> NS4150B amp -> speaker.
typedef bool (*AbortFn)();   // return true to cut playback short; called often

bool audioBegin();
bool audioAmplifier(bool on);
void audioSetVolume(int vol);
bool audioPlayWav(const char *path, AbortFn abort);   // false if aborted

// Same, with control over the fade-in and the trailing flush. Speech clips are
// short and butt up against each other, so they want neither.
bool audioPlayFile(const char *path, AbortFn abort, uint32_t fadeMs, bool flushTail);

// Short confirmation tones. ok=true is a rising three-note chime played at
// boot; ok=false is a low two-note "something is wrong". Deliberately quiet.
void audioChime(bool ok);

// Pushes silence through I2S. Speech uses it to space words apart.
void audioSilence(uint32_t ms);
