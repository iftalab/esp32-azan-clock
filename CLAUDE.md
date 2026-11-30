# esp32-azan

Adhan (call-to-prayer) clock on a **Waveshare ESP32-S3-AUDIO-Board**.

## Build / flash (arduino-cli, shares Arduino IDE's core dir)

    FQBN=$(cat .fqbn)          # esp32:esp32:esp32s3:PSRAM=opi,FlashSize=16M,
                               # PartitionScheme=custom,CDCOnBoot=cdc,USBMode=hwcdc
    arduino-cli compile -b "$FQBN" azan
    arduino-cli upload  -b "$FQBN" -p /dev/cu.usbmodem101 azan
    python3 /tmp/rd.py /dev/cu.usbmodem101 12    # serial reader (no pyserial needed)

Native USB CDC: the port does NOT reset when opened. To catch boot output, re-upload
and read immediately — the sketch delays 3 s before its first print.

## Hardware (verified on device 2026-09-02)

ESP32-S3R8 rev2, 2 cores @240 MHz, 16 MB flash, 8 MB OPI PSRAM.

I2C bus — SDA `GPIO11`, SCL `GPIO10`:

| Addr | Chip | Role |
|------|------|------|
| 0x18 | ES8311   | audio codec, speaker out |
| 0x20 | TCA9555  | GPIO expander (EXIO0-7) |
| 0x40 | ES7210   | mic ADC |
| 0x51 | PCF85063 | RTC, keeps time when powered off |

I2S (shared by codec and mics): MCLK `GPIO12`, BCLK/SCLK `GPIO13`, LRCK `GPIO14`,
speaker data out (ES8311 DSDIN) `GPIO16`, mic data in (ES7210 ASDOUT) `GPIO15`.

TF card: MISO `GPIO41`, MOSI `GPIO42`, SCK `GPIO40`, **CS = `EXIO3` on the TCA9555**
(not a real GPIO — the SD library needs a dummy CS and the expander held low).
Storing audio in the 9.9 MB FATFS partition avoids this entirely.

TCA9555 expander (0x20) — regs 0x02/0x03 output port 0/1, 0x06/0x07 config port 0/1 (1=input):

| EXIO | Function |
|------|----------|
| 8  (port1 bit0) | **PA_EN — amplifier enable, ACTIVE HIGH** |
| 9,10,11 (port1) | Key1/Key2/Key3, active low, hardware pull-ups |
| 3  (port0 bit3) | SD card CS |
| 6, 7 (port0)    | **NEVER DRIVE** — one of them disables USB and forces manual |
|                 | download mode before every flash. Off-by-one between sources. |

Only ever read-modify-write **port 1** registers. Leave port 0 alone.

RGB ring: `GPIO38`, 7x WS2812B, driven over RMT. Colour order reported as RGB but
WS2812B is conventionally GRB — verify visually with pure red before trusting it.

Amplifier: NS4150B mono Class-D. Audio path is
ESP32 I2S -> ES8311 (DAC) -> NS4150B -> speaker.

**Shared I2S clocks:** ES8311 (DAC) and ES7210 (mics) share BCLK/LRCK/MCLK. Only one
may drive them. Playback-only is simple; adding mic capture later needs care.

Sources: Waveshare schematic v1.1 + official demo ZIP, cross-checked against
github.com/MichalZaniewicz/esphome-waveshare-esp32-s3-audio-va (docs/HARDWARE.md).

## Libraries (from the official demo ZIP, into ~/Documents/Arduino/libraries)

`es8311`, `es7210`. I2S itself uses `ESP_I2S`, built into the ESP32 core — no extra library.
`Wire` and the ES8311 driver both use the legacy I2C driver on `I2C_NUM_0`, so
`Wire.begin(11,10)` is enough to bring up `es8311_create(I2C_NUM_0, 0x18)`.

## Storage / filesystem

Partition scheme is `custom`: `azan/partitions.csv` is a single 4 MB app slot,
no OTA, ~11.9 MB LittleFS at 0x410000. `.fqbn` matches with
`PartitionScheme=custom`.

There is **no `mkfatfs`** in the esp32 package — only `mklittlefs` and
`mkspiffs`. That is why the stock `app3M_fat9M_16MB` FFat scheme was dropped:
its filesystem cannot be built on the host.

Build + flash the filesystem image:

    MKLFS=~/Library/Arduino15/packages/esp32/tools/mklittlefs/4.0.2-db0513a/mklittlefs
    "$MKLFS" -c azan/data -b 4096 -p 256 -s $((0xBE0000)) /tmp/littlefs.bin
    ~/Library/Arduino15/packages/esp32/tools/esptool_py/5.3.1/esptool \
      --chip esp32s3 --port /dev/cu.usbmodem101 --baud 460800 \
      --before default-reset --after hard-reset \
      write-flash -z --flash-mode keep --flash-freq keep --flash-size keep \
      0x410000 /tmp/littlefs.bin

Flash the app first (it rewrites the partition table), then the image.

### Gotcha: auto-reset into download mode can stop working

Board enumerates as `USB JTAG_serial debug unit` (VID 0x303A / PID 0x1001).
After some sketches, esptool's DTR/RTS reset stops taking and every connect
fails with `No serial data received` — arduino-cli included. `lsof` shows no
process holding the port, so it is not a port-contention problem.

Fix: hold **BOOT**, tap **RESET**, release BOOT, then run esptool with
`--before no-reset`. There is no software workaround found so far.

### Audio format

Source adhan (`~/Downloads/Adhan-Madinah.mp3`) is only 8 kbps / 11.025 kHz
mono, 95.9 s. Low fidelity — worth replacing, there is plenty of room.

Converted for playback with:

    ffmpeg -i in.mp3 -af "loudnorm=I=-18:TP=-2:LRA=11" \
      -ar 16000 -ac 1 -c:a pcm_s16le azan/data/adhan.wav

16 kHz / 16-bit / mono matches the proven I2S config, so no decoder is needed;
`audio.cpp` duplicates each mono sample into both stereo slots. 3.06 MB.

## Volume

**Keep it low.** 85/100 was painfully loud in a room. Always warn before
flashing anything that makes sound.

### Volume scale is nonlinear — do not treat 0-100 as linear

`es8311_voice_volume_set` computes `reg = volume * 256 / 100 - 1` and writes
DAC register 0x32, where **0x00 = -95.5 dB and each step is +0.5 dB**:

| volume | reg | gain     |            |
|--------|-----|----------|------------|
| 30     | 75  | -58 dB   | inaudible  |
| 65     | 165 | -13 dB   | quiet      |
| 70     | 178 | -6.5 dB  | good start |
| 85     | 216 | +12.5 dB | painful    |

Usable range is ~65-78. `config.h` ships `#define VOLUME 72`.

## RGB ring colour order (verified 2026-09-03)

The 7x WS2812B ring on `GPIO38` is **RGB order, not GRB**. `NEO_GRB` made pure
red display as green — red and green were swapped everywhere, so the error
colour showed as green. `ring.cpp` uses `NEO_RGB`. Do not "correct" it back.

The boot self-test is deliberately **green**; it doubles as a check that the
colour order is still right.

## `azan/` — the clock

Modules: `azan.ino` (scheduler + keys), `audio.*` (ES8311/I2S/WAV + chime),
`speech.*` (spoken status), `provision.*` (BLE WiFi pairing), `ring.*`, `rtc.*` (PCF85063), `prayer.*` (cache +
Aladhan fetch), `config.h`, `secrets.h` (WiFi — gitignored; copy `secrets.h.example`).

**Runs fully offline.** `data/p2026.bin` and `data/p2027.bin` hold a year each:
366 days x 6 uint16 (Fajr, Sunrise, Dhuhr, Asr, Maghrib, Isha - chronological,
see `S_*` in `prayer.h`), minutes past local midnight, `0xFFFF` = unknown, indexed by
a 0-based leap-aware day of year. 4,392 bytes per year. Built on the Mac by
`tools/tools_gen_years.py`. WiFi only corrects RTC drift (~10 min/yr) and pulls new
years; `prayer.cpp` re-fetches with 12 monthly Aladhan calls.

Prayer times are **not** identical year to year: 2026 and 2027 match exactly,
2028 drifts ~1 min (leap years shift the calendar against the sun).

Config: Sydney -33.8688/151.2093, Aladhan **method 3** (MWL), **school 0**
(non-Hanafi Asr), `TZ_NAME` `Australia/Sydney` (sent to Aladhan as
`timezonestring`), TZ `AEST-10AEDT,M10.1.0,M4.1.0/3`. `tools_gen_years.py`
parses these from `config.h` and aborts if Aladhan answers in another zone.
Tables are local wall-clock **with DST**, so comparisons stay wall-clock.

**RTC holds UTC** (`rtcRead/rtcWrite` take `time_t`). Local time is ambiguous
once DST exists. NVS key `rtcutc` marks the RTC as UTC; until it is set
(boards flashed with the old Dubai firmware), the RTC is ignored and the clock
falls back to NTP, then the build time.

### Keys (TCA9555 port 1, active low)

| Key | Tap | Hold 1.2 s |
|-----|-----|------------|
| Key1 (EXIO9)  | play adhan / stop it while playing | — |
| Key2 (EXIO10) | speak next slot + time remaining (sunrise, not Dhuhr, while the Fajr window is open) | BLE WiFi pairing on/off |
| Key3 (EXIO11) | cycle volume quiet(68)/normal(72)/loud(76), saved to NVS | re-sync WiFi+NTP+times |

A press that stops playback must not re-trigger on release — `playAdhan()`
drains the keys before returning, and `loop()` re-reads `prevKeys` after any
blocking action. Without both, stopping the adhan instantly restarted it.

### BLE WiFi pairing (verified with a phone 2026-11-30)

`provision.cpp` drives ESP-IDF `network_provisioning` directly (not the
`WiFiProv` wrapper, which skips pairing if any credentials are already saved).
Phone side: Espressif **ESP BLE Provisioning** app, Security 1, name
`PAIR_NAME` `PROV_azan`, PoP `PAIR_POP` (default `azan1234`, override in
`secrets.h`). Non-blocking; `pollPairing()` in `loop()` acts on events.

- Must include `esp32-hal-alloc-ble-mem.h`, or the core frees BLE RAM at boot.
- Scheme handler is `NONE`, not `FREE_BTDM`: freeing BT memory is permanent
  until reboot and pairing must be repeatable.
- On success wait for `NETWORK_PROV_END` (<=5 s) before deinit, or the app
  reports a failure.
- NVS `phonewifi` = a phone paired once; then `WiFi.begin()` uses the driver's
  saved config and `secrets.h` is ignored. Without it, `secrets.h` as before.
- NimBLE + provisioning cost ~275 KB of app (1.40 MB of the 4 MB slot).

### Speech

No TTS on device. `tools/tools_gen_speech.sh` uses macOS `say` (voice **Daniel**,
en_GB male, rate 170) + ffmpeg to build 84 clips into `data/sp/`, already at
16 kHz/16-bit/mono so the ESP32 decodes nothing.

Cut at **phrase** boundaries, not words: `next_s0` = "Next prayer is Fazaar, in".
Clips are indexed by slot, so `next_s1`/`now_s1` are the sunrise pair.
Only numbers and units are stitched, with a 150 ms gap at each join. The first
attempt concatenated single words with no gaps and was unintelligible.

Prayer names need phonetic spellings or `say` mangles them:
`Fazaar`, `Zuhoor`, `Asaar`, `Magreeb`, `Ishaa`. ("Fajr" came out "Fajjer".)

### Boot sequence

Green ring self-test -> RTC restore -> WiFi -> NTP (writes RTC) -> load day ->
chime (rising = armed, low two-tone = problem) -> spoken status -> spoken next
prayer -> `BOOT_DEMO` plays the full adhan once (set to 0 in `config.h` to stop
that). A late boot never replays a prayer more than 2 minutes old.
