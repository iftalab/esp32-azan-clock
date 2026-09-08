#include <Adafruit_NeoPixel.h>
#include "ring.h"
#include "config.h"

// Verified on device 2026-09-03: NEO_GRB made pure red come out green, so this
// ring really is RGB order, matching Waveshare's docs rather than the usual
// WS2812B convention. With GRB set, red and green were swapped everywhere -
// which meant the error colour showed as green. Do not "correct" this back.
static Adafruit_NeoPixel ring(RING_LEDS, RING_PIN, NEO_RGB + NEO_KHZ800);

#define BRIGHTNESS 40      // out of 255

void ringBegin() {
  ring.begin();
  ring.setBrightness(BRIGHTNESS);
  ring.clear();
  ring.show();
}

void ringOff() {
  ring.clear();
  ring.show();
}

void ringSolid(uint8_t r, uint8_t g, uint8_t b) {
  for (int i = 0; i < RING_LEDS; i++) ring.setPixelColor(i, ring.Color(r, g, b));
  ring.show();
}

// Green on purpose - it is the startup colour we settled on, and it doubles as
// a check that the colour order above is still right.
void ringSelfTest() {
  ringSolid(0, 255, 0);
  delay(1000);
  ringOff();
}

// Free-running animations: each call advances one frame, so the caller can
// drive them from whatever loop it already has without blocking.

void ringBreathe(uint8_t r, uint8_t g, uint8_t b) {
  // ~6 s period, and it never goes fully dark so you can see it is alive.
  float t = (millis() % 6000) / 6000.0f;
  float k = 0.12f + 0.38f * (1.0f - cosf(2.0f * PI * t)) * 0.5f;
  for (int i = 0; i < RING_LEDS; i++)
    ring.setPixelColor(i, ring.Color(r * k, g * k, b * k));
  ring.show();
}

void ringSpin(uint8_t r, uint8_t g, uint8_t b) {
  const uint32_t period = 1400;                       // ms per lap
  float head = (millis() % period) / (float)period * RING_LEDS;
  for (int i = 0; i < RING_LEDS; i++) {
    float d = head - i;
    while (d < 0) d += RING_LEDS;
    float k = 1.0f - d / RING_LEDS;                   // trailing comet
    k = k * k;
    ring.setPixelColor(i, ring.Color(r * k, g * k, b * k));
  }
  ring.show();
}

void ringSweep(uint8_t r, uint8_t g, uint8_t b) {
  for (int i = 0; i < RING_LEDS; i++) {
    ring.clear();
    ring.setPixelColor(i, ring.Color(r, g, b));
    ring.show();
    delay(45);
  }
  ringOff();
}
