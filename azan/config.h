#pragma once

// ---------------------------------------------------------------- location
// Dubai. Aladhan method 16 ("Dubai"), school 0 = non-Hanafi Asr.
#define LAT     "25.2048"
#define LON     "55.2708"
#define METHOD  16
#define SCHOOL  0

// UTC+4, no DST. POSIX TZ strings have the sign inverted - "-4" means +4.
#define TZ_SPEC "<+04>-4"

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

// Play the full adhan once at boot, with the ring animating. Handy while
// showing the thing off; set to 0 once it lives on a shelf.
#define BOOT_DEMO 1
