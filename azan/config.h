#pragma once

// ---------------------------------------------------------------- location
// Sydney. Aladhan method 3 (Muslim World League), school 0 = non-Hanafi Asr.
// tools/tools_gen_years.py reads these lines, so keep the format.
#define LAT     "-33.8688"
#define LON     "151.2093"
#define METHOD  3
#define SCHOOL  0
// IANA zone sent to Aladhan so its wall-clock times match TZ_SPEC below.
#define TZ_NAME "Australia/Sydney"

// AEST UTC+10, AEDT UTC+11 from the first Sunday of October 02:00 to the first
// Sunday of April 03:00. POSIX TZ strings have the sign inverted.
// The prayer tables are local wall-clock, DST included; the RTC holds UTC.
#define TZ_SPEC "AEST-10AEDT,M10.1.0,M4.1.0/3"

// ------------------------------------------------------------------- audio
// 72 -> ES8311 DAC reg 178 -> -4 dB. The 0..100 scale is NOT linear:
// reg = vol*256/100 - 1, and reg 0 = -95.5 dB with +0.5 dB per step.
// 85 was painful in a room, 30 was inaudible. Stay in 65..78.
#define VOLUME     72
#define WAV_PATH   "/adhan.wav"
#define FADE_IN_MS 150

// -------------------------------------------------------------------- pins
#define I2C_SDA  11
#define I2C_SCL  10
#define I2S_MCLK 12
#define I2S_BCLK 13
#define I2S_LRCK 14
#define I2S_DOUT 16
#define RING_PIN 38
#define RING_LEDS 7

#define SAMPLE_RATE   16000
#define MCLK_MULTIPLE 256

// ---------------------------------------------------------------- expander
// TCA9555 at 0x20. Port 0 holds EXIO6/EXIO7 which can disable USB and force
// manual download mode - never touch port 0. Everything here is port 1.
#define TCA9555_ADDR 0x20
#define REG_INPUT_1  0x01
#define REG_OUTPUT_1 0x03
#define REG_CONFIG_1 0x07
#define AMP_BIT  (1 << 0)   // EXIO8  amplifier enable, active HIGH
#define KEY1_BIT (1 << 1)   // EXIO9  active low, hardware pull-up
#define KEY2_BIT (1 << 2)   // EXIO10
#define KEY3_BIT (1 << 3)   // EXIO11

// --------------------------------------------------------------- behaviour
#define WIFI_TIMEOUT_MS   20000
#define NTP_TIMEOUT_MS    15000
#define PREPRAYER_WARN_MIN 10     // ring turns amber this long before a prayer

// BLE WiFi pairing (hold Key2). The phone side is Espressif's free
// "ESP BLE Provisioning" app; it lists devices whose name starts with PROV_.
// The proof of possession is the code the app asks for. Override it in
// secrets.h so the committed default is not the one in use.
#define PAIR_NAME       "PROV_azan"
#ifndef PAIR_POP
#define PAIR_POP        "azan1234"
#endif
#define PAIR_TIMEOUT_MS (5UL * 60 * 1000)

// Play the full adhan once at boot, with the ring animating. Handy while
// showing the thing off; set to 0 once it lives on a shelf.
#define BOOT_DEMO 1
