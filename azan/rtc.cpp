#include <Wire.h>
#include "rtc.h"
#include "config.h"

#define RTC_ADDR    0x51
#define REG_CTRL1   0x00
#define REG_SECONDS 0x04    // bit7 = OS, "oscillator stopped since last write"

static uint8_t bcd2dec(uint8_t v) { return (v >> 4) * 10 + (v & 0x0F); }
static uint8_t dec2bcd(uint8_t v) { return ((v / 10) << 4) | (v % 10); }

static bool rd(uint8_t reg, uint8_t *buf, uint8_t n) {
  Wire.beginTransmission(RTC_ADDR);
  Wire.write(reg);
  if (Wire.endTransmission(true) != 0) return false;
  if (Wire.requestFrom((uint8_t)RTC_ADDR, n) != n) return false;
  for (uint8_t i = 0; i < n; i++) buf[i] = Wire.read();
  return true;
}

static bool wr(uint8_t reg, const uint8_t *buf, uint8_t n) {
  Wire.beginTransmission(RTC_ADDR);
  Wire.write(reg);
  for (uint8_t i = 0; i < n; i++) Wire.write(buf[i]);
  return Wire.endTransmission(true) == 0;
}

bool rtcBegin() {
  Wire.beginTransmission(RTC_ADDR);
  if (Wire.endTransmission(true) != 0) return false;
  uint8_t c1;
  if (!rd(REG_CTRL1, &c1, 1)) return false;
  c1 &= ~(1 << 5);          // clear STOP so the counter runs
  c1 &= ~(1 << 1);          // 24-hour mode
  return wr(REG_CTRL1, &c1, 1);
}

bool rtcValid() {
  uint8_t s;
  if (!rd(REG_SECONDS, &s, 1)) return false;
  return (s & 0x80) == 0;   // OS set => oscillator stopped, contents meaningless
}

bool rtcRead(struct tm &out) {
  uint8_t b[7];
  if (!rd(REG_SECONDS, b, 7)) return false;
  if (b[0] & 0x80) return false;
  out.tm_sec  = bcd2dec(b[0] & 0x7F);
  out.tm_min  = bcd2dec(b[1] & 0x7F);
  out.tm_hour = bcd2dec(b[2] & 0x3F);
  out.tm_mday = bcd2dec(b[3] & 0x3F);
  out.tm_wday = b[4] & 0x07;
  out.tm_mon  = bcd2dec(b[5] & 0x1F) - 1;
  out.tm_year = bcd2dec(b[6]) + 100;   // chip stores 00..99 meaning 2000..2099
  out.tm_isdst = 0;
  return true;
}

bool rtcWrite(const struct tm &in) {
  uint8_t c1;
  if (!rd(REG_CTRL1, &c1, 1)) return false;

  // Datasheet wants the counter stopped while the registers are rewritten,
  // otherwise a carry can land mid-write and corrupt the date.
  uint8_t stopped = c1 | (1 << 5);
  if (!wr(REG_CTRL1, &stopped, 1)) return false;

  uint8_t b[7] = {
    dec2bcd(in.tm_sec), dec2bcd(in.tm_min), dec2bcd(in.tm_hour),
    dec2bcd(in.tm_mday), (uint8_t)(in.tm_wday & 0x07),
    dec2bcd(in.tm_mon + 1), dec2bcd(in.tm_year - 100),
  };
  bool ok = wr(REG_SECONDS, b, 7);

  uint8_t running = c1 & ~(1 << 5);
  wr(REG_CTRL1, &running, 1);
  return ok;
}
