# esp32-azan

A clock that knows when to pray.

No app. No account. No cloud service that will be sunset in three years. It
sits on a shelf, keeps its own time, and five times a day it calls the adhan
through a speaker about the size of a coin.

Unplug the router and it keeps calling.

<p align="center">
  <img src="docs/img/board.jpg" width="480" alt="Waveshare ESP32-S3-AUDIO-Board">
</p>

## Demo

<!-- Video goes here. GitHub renders an uploaded .mp4 inline: drag it into an
     issue comment, copy the resulting URL, and drop it on its own line. -->

_Coming soon._

## How it works

The hard part of a prayer clock isn't the audio. It's knowing what time Asr is
in February without asking anyone.

So it doesn't ask. A year of prayer times is 366 days x 6 prayers x one
`uint16` of minutes past midnight — 4,392 bytes. That fits in flash with room
left over for a decade of it. `tools/tools_gen_years.py` pulls a year from the
Aladhan API on the host, packs it, and you flash it with the filesystem. The
device does one array lookup a minute and otherwise leaves the network alone.

A PCF85063 with a coin cell holds the date through a power cut. WiFi exists
only to fix the ~10 minutes a year the RTC drifts, and to fetch next year when
the time comes. Neither is load-bearing.

The adhan is a 16 kHz mono WAV, streamed off LittleFS straight into I2S. No
decoder, no PSRAM buffer, no MP3 library. The ESP32 does nothing but copy bytes
from flash to the codec and duplicate each mono sample into both stereo slots.
It's the least clever way to do it and it has never once glitched.

It also talks. There's no TTS on a microcontroller this size, so 84 clips get
rendered on a Mac with `say` and stitched at runtime — "Next prayer is Maghrib,
in two hours and ten minutes." The trick is cutting at phrase boundaries, not
words. My first attempt concatenated single words with no gaps and produced
something no human could parse.

One button asks it what's next. Ask during the Fajr window and it answers with
sunrise instead, because that's the deadline that actually matters. See
[Buttons](#buttons).

## Hardware

Waveshare ESP32-S3-AUDIO-Board. ESP32-S3R8, 16 MB flash, 8 MB OPI PSRAM, and
most of the peripherals already soldered on.

<p align="center">
  <img src="docs/img/board-features.jpg" width="640" alt="Board, front and back">
</p>

| Part | Where | Job |
|------|-------|-----|
| ES8311   | I2C `0x18` | audio codec, speaker out |
| ES7210   | I2C `0x40` | mic ADC, unused here |
| PCF85063 | I2C `0x51` | RTC, survives power loss |
| TCA9555  | I2C `0x20` | GPIO expander — amp enable, 3 keys |
| NS4150B  | —          | mono Class-D amp |
| WS2812B  | `GPIO38`   | 7-LED status ring |

I2C is SDA `GPIO11`, SCL `GPIO10`. I2S is MCLK `GPIO12`, BCLK `GPIO13`,
LRCK `GPIO14`, data out `GPIO16`.

Waveshare's own map of the board, which is worth pinning up somewhere:

<p align="center">
  <img src="docs/img/board-annotated.jpg" width="620" alt="Peripheral and pin map">
</p>

Four things that cost me an evening each, so they won't cost you one:

**Never write to port 0 of the TCA9555.** Two of those pins will disable USB
and force you into manual download mode before every single flash. Which two
depends on who you ask — the schematic and Waveshare's own demo code disagree
by one. I stopped caring and only ever read-modify-write port 1.

**The ring is RGB order, not GRB.** WS2812B is conventionally GRB and every
example you'll find says so. This one isn't. I spent a while wondering why the
error colour was green.

**The I2S data pins are labelled from the codec's side.** That map says
`GPIO15 = I2S_DOUT` and `GPIO16 = I2S_DIN`, which reads like the ESP32 should
transmit on 15. It shouldn't. GPIO16 goes to the ES8311's DSDIN and that's the
one that makes sound; GPIO15 is the microphone ADC talking back. `setPins()`
in `audio.cpp` passes 16 as DOUT and `-1` as DIN.

**Volume is not a percentage.** More on that below.

## Layout

```
azan/                the sketch
  azan.ino           scheduler, keys, boot sequence
  audio.*            ES8311 + I2S bring-up, WAV streaming, chimes
  speech.*           stitches clips into sentences
  prayer.*           the tables, and the Aladhan refresh
  rtc.*              PCF85063
  ring.*             status ring
  config.h           location, volume, pins, behaviour
  secrets.h.example  copy to secrets.h if you want WiFi
  data/              goes into LittleFS
    adhan.wav        16 kHz/16-bit mono
    p2026.bin        a year, 4,392 bytes
    sp/              84 speech clips
tools/
  tools_gen_years.py   builds the tables
  tools_gen_speech.sh  builds the clips
```

## Build

```sh
cp azan/secrets.h.example azan/secrets.h    # optional
$EDITOR azan/config.h                       # LAT, LON, METHOD, TZ_SPEC

FQBN=$(cat .fqbn)
arduino-cli compile -b "$FQBN" azan
arduino-cli upload  -b "$FQBN" -p /dev/cu.usbmodem101 azan
```

Then the filesystem. App first — it rewrites the partition table, and it will
happily take your data with it.

```sh
MKLFS=~/Library/Arduino15/packages/esp32/tools/mklittlefs/4.0.2-db0513a/mklittlefs
"$MKLFS" -c azan/data -b 4096 -p 256 -s $((0xBE0000)) /tmp/littlefs.bin
esptool --chip esp32s3 --port /dev/cu.usbmodem101 --baud 460800 \
  write-flash -z --flash-mode keep --flash-freq keep --flash-size keep \
  0x410000 /tmp/littlefs.bin
```

You need `es8311` and `es7210` from Waveshare's demo ZIP. I2S comes from
`ESP_I2S` in the core.

If auto-reset into download mode stops working — and it will, eventually, with
no warning and no process holding the port — hold BOOT, tap RESET, release
BOOT, and run esptool with `--before no-reset`. I never found the software
fix.

## Making it yours

`azan/config.h` holds latitude, longitude, the Aladhan calculation method, the
Asr school, and a POSIX timezone string. It ships set for Dubai, method 16,
school 0. Note that POSIX inverts the sign: UTC+4 is written `<+04>-4`.

Change those, then rebuild the tables:

```sh
python3 tools/tools_gen_years.py     # writes azan/data/pYYYY.bin
```

Regenerate them every couple of years. The times aren't identical year to
year — leap days shift the calendar against the sun, so 2028 drifts about a
minute off 2026.

## Buttons

Three buttons, no screen. A tap fires on release, a hold fires at 1.2 seconds,
and every action answers out loud so you never have to look at the thing.

| Key | Tap | Hold 1.2 s |
|-----|-----|------------|
| 1 | play the adhan; press again to stop it | — |
| 2 | **how long until the next prayer** | — |
| 3 | volume: quiet, normal, loud — saved to NVS | re-sync WiFi, NTP and prayer times |

### Key 2 is the one that matters

Ask it at three in the afternoon and it says *"Next prayer is Maghrib, in two
hours and ten minutes."* Fine. Useful.

But ask it at five in the morning and it says **"Sunrise is in forty-one
minutes."**

That's the feature. Fajr isn't a moment, it's a window, and the window closes
at sunrise — miss it and you've missed the prayer. So sunrise sits in the
prayer table as a full slot of its own, and between Fajr and sunrise the
"what's next" answer is deliberately *not* Dhuhr. Dhuhr is seven hours away and
nobody standing in a dark kitchen at 5 a.m. cares. What you want to know is how
much of the window is left.

`nextPrayer()` walks the six slots in chronological order and returns the first
one still ahead. Because sunrise is slot 1, it falls out of the same loop for
free — no special case, no branch. The speech clips are indexed by slot, so
slot 1 just happens to be phrased *"Sunrise is in"* instead of *"Next prayer
is…"*. Past Isha the loop runs off the end, so it reaches into tomorrow's table
and counts across midnight to tomorrow's Fajr.

One press. No screen, no phone, no arithmetic before dawn.

### The rest of it

The volume clip speaks the level you just landed on, so you can cycle it in the
dark and hear where you are without waking anyone.

Holding Key 3 forces a full re-sync: WiFi, then NTP into the RTC, then a fresh
pull of the year's times. The ring goes blue while it works, and it tells you
*"synced"* or *"offline"* at the end. This is the only thing in the whole
project that needs a network, and you have to ask for it by hand.

Key 1 has a subtlety that took two goes to get right. The press that stops the
adhan is still physically down when playback ends, so its release used to
register as a brand new tap and start the adhan over again. `playAdhan()` now
drains the keys before returning, and the main loop re-reads the key state
after any blocking action instead of trusting the snapshot it took on the way
in. Both halves are needed. With only one, it still restarts.

## A word about volume

The ES8311 driver takes 0 to 100 and it looks like a percentage. It is not.
It computes `reg = volume * 256 / 100 - 1` and writes a register where 0 is
−95.5 dB and every step is half a decibel.

| volume | gain | in practice |
|--------|------|-------------|
| 30 | −58 dB | silence |
| 65 | −13 dB | quiet |
| 72 | −4 dB | correct |
| 85 | +12.5 dB | clears the room |

Anything below 65 you won't hear. Anything above 78 you'll hear from outside.
The default is 72, with a 150 ms fade-in so it doesn't crack the speaker on the
first sample.

Test at 68 before you trust it at 3 a.m.

## Notes

`data/adhan.wav` is a Madinah recording, included so the thing works out of the
box. Any 16 kHz/16-bit mono WAV will do — the MIT licence on this repo covers
the code, not that file.

The speech clips come from macOS `say`, voice Daniel. Prayer names have to be
misspelled to come out right: `Fazaar`, `Juhaar`, `Asaar`, `Magreeb`, `Ishaa`.
Spell Fajr correctly and Daniel calls it "Fajjer".

`BOOT_DEMO` in `config.h` plays the full adhan once on every boot. Useful while
you're showing it off. Turn it off before it lives on a shelf.

Board photos and the pin map are Waveshare's, from the
[ESP32-S3-AUDIO-Board wiki](https://www.waveshare.com/wiki/ESP32-S3-AUDIO-Board),
reproduced here for reference.
