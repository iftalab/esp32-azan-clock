#pragma once
#include <stdint.h>

// 7x WS2812B on GPIO38. Kept dim on purpose - at full brightness these are
// unpleasant in a dark room, which is exactly where a Fajr alarm lives.
void ringBegin();
void ringSelfTest();                       // 1 s pure red: proves colour order
void ringOff();
void ringSolid(uint8_t r, uint8_t g, uint8_t b);
void ringBreathe(uint8_t r, uint8_t g, uint8_t b);   // slow idle pulse
void ringSpin(uint8_t r, uint8_t g, uint8_t b);      // comet, for playback
void ringSweep(uint8_t r, uint8_t g, uint8_t b);     // one lap, blocking
