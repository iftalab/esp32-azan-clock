# esp32-azan

An offline adhan (call-to-prayer) clock on a **Waveshare ESP32-S3-AUDIO-Board**.

It keeps a year of prayer times in flash, tracks the date on a battery-backed
RTC, and plays the adhan through the on-board Class-D amp at each prayer. WiFi
is optional — it is only used to correct RTC drift and pull a new year of
times. Pull the network and it keeps working.

It also talks: a set of pre-rendered speech clips lets it announce the next
prayer and how long is left, with no TTS on the device.

## Features

- **Fully offline.** A year of prayer times per 4.4 KB table, generated on the
  host from the [Aladhan API](https://aladhan.com/prayer-times-api) and flashed
  into LittleFS. WiFi and NTP are a convenience, not a dependency.
- **Battery-backed RTC** (PCF85063) survives power cuts.
- **Spoken status.** 84 clips cut at phrase boundaries — "Next prayer is
  Maghrib, in two hours and ten minutes."
- **RGB status ring.** Green when armed, amber in the ten minutes before a
  prayer, animated during playback.
- **Three buttons** for play/stop, "what's next", and volume — no app, no
  companion phone, no cloud account.

## Hardware

Waveshare ESP32-S3-AUDIO-Board (ESP32-S3R8, 16 MB flash, 8 MB OPI PSRAM).

| Part | Address / pin | Role |
|------|---------------|------|
| ES8311   | I2C `0x18` | audio codec, speaker out |
| ES7210   | I2C `0x40` | mic ADC (unused here) |
| PCF85063 | I2C `0x51` | RTC, keeps time when powered off |
| TCA9555  | I2C `0x20` | GPIO expander — amp enable, 3 keys |
| NS4150B  | —          | mono Class-D amplifier |
| WS2812B  | `GPIO38`   | 7-LED RGB ring |

I2C is SDA `GPIO11` / SCL `GPIO10`. I2S is MCLK `GPIO12`, BCLK `GPIO13`,
LRCK `GPIO14`, data out `GPIO16`. Full pinout and the hardware gotchas are in
[CLAUDE.md](CLAUDE.md).

## Layout

```
azan/                the sketch
  azan.ino           scheduler, key handling, boot sequence
  audio.*            ES8311 + I2S bring-up, WAV streaming, chimes
  speech.*           stitches speech clips into spoken sentences
  prayer.*           prayer-time tables, Aladhan refresh
  rtc.*              PCF85063
  ring.*             WS2812B status ring
  config.h           location, volume, pins, behaviour
  secrets.h.example  copy to secrets.h for WiFi
  data/              LittleFS image contents
    adhan.wav        16 kHz/16-bit mono, plays with no decoder
    p2026.bin        366 days x 6 prayers, uint16 minutes past midnight
    sp/              84 speech clips
tools/
  tools_gen_years.py   builds pYYYY.bin from the Aladhan API
  tools_gen_speech.sh  renders the speech clips with macOS `say` + ffmpeg
```

## Build

```sh
cp azan/secrets.h.example azan/secrets.h    # optional; runs offline without it
$EDITOR azan/config.h                       # set LAT/LON/METHOD/TZ_SPEC

FQBN=$(cat .fqbn)
arduino-cli compile -b "$FQBN" azan
arduino-cli upload  -b "$FQBN" -p /dev/cu.usbmodem101 azan
```

Then flash the filesystem image (the app must go first — it rewrites the
partition table):

```sh
MKLFS=~/Library/Arduino15/packages/esp32/tools/mklittlefs/4.0.2-db0513a/mklittlefs
"$MKLFS" -c azan/data -b 4096 -p 256 -s $((0xBE0000)) /tmp/littlefs.bin
esptool --chip esp32s3 --port /dev/cu.usbmodem101 --baud 460800 \
  write-flash -z --flash-mode keep --flash-freq keep --flash-size keep \
  0x410000 /tmp/littlefs.bin
```

Libraries: `es8311` and `es7210` from Waveshare's demo ZIP. I2S uses `ESP_I2S`
from the ESP32 core.

## Configuring for your location

`azan/config.h` holds latitude, longitude, Aladhan calculation method, Asr
school and a POSIX timezone string. Defaults are Dubai, method 16, school 0.

Regenerate the prayer tables for your settings:

```sh
python3 tools/tools_gen_years.py        # writes azan/data/pYYYY.bin
```

## Controls

| Key | Tap | Hold 1.2 s |
|-----|-----|------------|
| Key1 | play the adhan / stop it while playing | — |
| Key2 | speak the next prayer and time remaining | — |
| Key3 | cycle volume quiet/normal/loud (saved to NVS) | re-sync WiFi, NTP and prayer times |

**Volume is nonlinear** and the amp is louder than you expect. `es8311` maps
`0..100` onto a register where each step is 0.5 dB — 30 is inaudible, 85 is
painful. Usable range is roughly 65–78; the default is 72.

## Notes

- `data/adhan.wav` is a recording of the Madinah adhan, included for
  convenience. Drop in any 16 kHz/16-bit mono WAV to replace it.
- Speech clips are generated with macOS `say` (voice Daniel). Prayer names are
  spelled phonetically in `tools_gen_speech.sh` or the voice mangles them.
- Prayer times are *not* identical year to year — leap years shift the calendar
  against the sun by about a minute.
