# esp32-azan

An adhan clock that owns its own time.

No app. No account. No service to deprecate. It holds a year of prayer times in
flash, keeps the date on a battery-backed clock, and calls the adhan five times
a day through a speaker the size of a coin.

Cut the network and it does not care.

<p align="center">
  <img src="docs/img/board.jpg" width="480" alt="Waveshare ESP32-S3-AUDIO-Board">
</p>

## Demo

https://github.com/user-attachments/assets/049043a8-0a8f-44ad-95f1-d51a2bce29c5

Sound on. Green is the boot self-test, blue is the sync, and the rest is the
buttons answering out loud.

## The prayer people miss

Fajr is the one that gets missed. Not because anyone forgets it exists, but
because it is the only prayer with a closing time. It opens at dawn and it ends
at sunrise. Once the sun is up, the window is gone.

So the clock refuses to answer the wrong question.

Press the middle button at three in the afternoon and it tells you Maghrib is
two hours out. Press it at five in the morning, inside the Fajr window, and it
does not mention Dhuhr at all:

> **Sunrise is in forty-one minutes.**

Dhuhr is seven hours away. It is not the answer. The answer is how much of the
window is left, and that is the only thing worth saying at five in the morning.

One button. One sentence, out loud, in the dark. Nothing to read, nothing to
unlock, no arithmetic before dawn.

## It keeps its own time

Every dependency is an outage with a future date on it. A prayer clock that
phones an API goes quiet the morning that API rotates its authentication, or
the router reboots, or the company behind the service is acquired and the
endpoint stops answering.

So this one carries the whole year. Three hundred and sixty-six days, six times
each, one unsigned 16-bit integer of minutes past midnight: **4,392 bytes**. A
decade of prayer times fits in flash with room left for the audio. The table is
built on a Mac from the Aladhan API and shipped inside the filesystem image. On
the device it costs one array lookup a minute.

A PCF85063 on a coin cell carries the date through power cuts. WiFi exists to
correct the ten minutes a year the crystal drifts and to fetch next year when
the calendar turns. Neither is load-bearing. Unplug the router in January and
the clock is still right in December.

## It speaks

There is no text-to-speech on a chip this size, and there does not need to be.
Eighty-four clips are rendered on a Mac and stitched at runtime.

The clips are cut at phrase boundaries, not words. *"Next prayer is Maghrib,
in"* is one recording, not five. Only the numbers and units are joined, with a
150 ms gap at each seam. Concatenating single words produces something that is
not speech — it is noise with pauses in it, and no one can parse it. Cut at the
phrase and the sentence survives.

The audio path is just as blunt. The adhan is a 16 kHz mono WAV streamed from
flash straight into I2S: no MP3 library, no decoder, no PSRAM buffer. The
processor copies bytes and duplicates each mono sample into both stereo slots.
It is the least clever approach available and it has never dropped a sample.

## What it will not do

It will not call home. It will not ask for an account. It will not route a
prayer through a notification on a phone you are trying not to look at.

It sits on a shelf and it works, whether or not anything else in the house
does.

---

# Reference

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

<p align="center">
  <img src="docs/img/board-annotated.jpg" width="620" alt="Peripheral and pin map">
</p>

Four rules. Break them and you will lose an evening.

**Never write to port 0 of the TCA9555.** Two of those pins disable USB and
force manual download mode before every flash. Which two depends on the source
— the schematic and Waveshare's own demo code disagree by one. Read-modify-write
port 1 and nothing else.

**The ring is RGB order, not GRB.** WS2812B is conventionally GRB and every
example says so. This board is not. Get it wrong and red renders as green,
which means the error colour is the success colour.

**The I2S data pins are labelled from the codec's side.** The map above says
`GPIO15 = I2S_DOUT` and `GPIO16 = I2S_DIN`, which reads as though the ESP32
transmits on 15. It does not. GPIO16 drives the ES8311's DSDIN and produces the
sound; GPIO15 is the microphone ADC talking back. `audio.cpp` passes 16 as DOUT
and `-1` as DIN.

**Volume is not a percentage.** See below before you connect a speaker.

## Controls

A tap fires on release. A hold fires at 1.2 seconds. Every action answers out
loud, so the device never needs to be looked at.

| Key | Tap | Hold 1.2 s |
|-----|-----|------------|
| 1 | play the adhan; press again to stop it | — |
| 2 | speak the next prayer and the time remaining | pair WiFi from a phone over BLE (hold again to cancel) |
| 3 | volume: quiet, normal, loud — saved to NVS | re-sync WiFi, NTP and prayer times |

**Key 2** is the feature described above. Sunrise occupies slot 1 of the
six-slot table, so `nextPrayer()` walking the day in chronological order
returns it during the Fajr window without a special case or a branch. The
speech clips are indexed by slot, and slot 1 is phrased *"Sunrise is in"*
rather than *"Next prayer is…"*. Past Isha the walk runs off the end of the
day, reaches into tomorrow's table and counts across midnight to tomorrow's
Fajr.

**Key 3** speaks the level it lands on, so volume can be set in the dark.
Holding it forces a full re-sync — WiFi, NTP into the RTC, then a fresh pull of
the year — with the ring blue while it runs and *"synced"* or *"offline"* at
the end. This is the only operation in the project that requires a network, and
it has to be asked for by hand.

**Holding Key 2** sets up WiFi from a phone, no reflash needed. The ring
pulses blue and the clock advertises over BLE as `PROV_azan` for five minutes.
On the phone, Espressif's free **ESP BLE Provisioning** app (iOS / Android):
*Provision Device* → *I don't have a QR code* → `PROV_azan` → proof of
possession `azan1234` (override with `#define PAIR_POP` in `secrets.h`) → pick
a 2.4 GHz network. The clock says *"Wi-Fi connected"* and syncs its time. A
wrong password keeps pairing open for a retry. A network paired this way takes
precedence over `secrets.h` from then on. With no network known at all, the
clock offers pairing by itself at boot.

**Key 1** carries a subtlety worth knowing before you copy the pattern. The
press that stops the adhan is still physically down when playback ends, so its
release registers as a fresh tap and restarts the adhan. Two fixes are
required, not one: `playAdhan()` drains the keys before returning, and the main
loop re-reads key state after any blocking action rather than trusting the
snapshot it took on entry. Implement either alone and it still restarts.

## Build

```sh
cp azan/secrets.h.example azan/secrets.h    # optional
$EDITOR azan/config.h                       # LAT, LON, METHOD, TZ_SPEC

FQBN=$(cat .fqbn)
arduino-cli compile -b "$FQBN" azan
arduino-cli upload  -b "$FQBN" -p /dev/cu.usbmodem101 azan
```

Then the filesystem. Flash the app first — it rewrites the partition table and
will take your data with it.

```sh
MKLFS=~/Library/Arduino15/packages/esp32/tools/mklittlefs/4.0.2-db0513a/mklittlefs
"$MKLFS" -c azan/data -b 4096 -p 256 -s $((0xBE0000)) /tmp/littlefs.bin
esptool --chip esp32s3 --port /dev/cu.usbmodem101 --baud 460800 \
  write-flash -z --flash-mode keep --flash-freq keep --flash-size keep \
  0x410000 /tmp/littlefs.bin
```

`es8311` and `es7210` come from Waveshare's demo ZIP. I2S comes from `ESP_I2S`
in the core.

Auto-reset into download mode will eventually stop working, with no warning and
no process holding the port. Hold BOOT, tap RESET, release BOOT, and run
esptool with `--before no-reset`. There is no software fix.

## Configuration

`azan/config.h` holds latitude, longitude, the Aladhan calculation method, the
Asr school, the IANA zone name and a POSIX timezone string. It ships set for
Sydney, method 3 (Muslim World League), school 0, zone `Australia/Sydney`.
POSIX inverts the sign and spells out daylight saving:
`AEST-10AEDT,M10.1.0,M4.1.0/3`. The table generator reads `config.h` directly.

Change those, then rebuild the tables:

```sh
python3 tools/tools_gen_years.py     # writes azan/data/pYYYY.bin
```

Rebuild every couple of years. The times are not identical year to year — leap
days shift the calendar against the sun, and 2028 runs about a minute off 2026.

## Volume

The ES8311 driver takes 0 to 100 and looks like a percentage. It is not. It
computes `reg = volume * 256 / 100 - 1` and writes a register where 0 is
−95.5 dB and every step is half a decibel.

| volume | gain | in practice |
|--------|------|-------------|
| 30 | −58 dB | silence |
| 65 | −13 dB | quiet |
| 72 | −4 dB | correct |
| 85 | +12.5 dB | clears the room |

Below 65 is inaudible. Above 78 carries outside the building. The default is
72, with a 150 ms fade-in so the first sample does not crack the speaker.

Test at 68 before trusting it at three in the morning.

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
  secrets.h.example  copy to secrets.h for WiFi
  data/              goes into LittleFS
    adhan.wav        16 kHz/16-bit mono
    p2026.bin        one year, 4,392 bytes
    sp/              84 speech clips
tools/
  tools_gen_years.py   builds the tables
  tools_gen_speech.sh  builds the clips
```

## Notes

`data/adhan.wav` is a Madinah recording, included so the device works out of
the box. Any 16 kHz/16-bit mono WAV replaces it. The MIT licence on this repo
covers the code, not that file.

Speech comes from macOS `say`, voice Daniel. Prayer names must be misspelled to
be pronounced: `Fazaar`, `Zuhoor`, `Asaar`, `Magreeb`, `Ishaa`. Spell Fajr
correctly and Daniel says "Fajjer".

`BOOT_DEMO` in `config.h` plays the full adhan on every boot. Useful while
demonstrating it. Turn it off before the device lives on a shelf.

Board photos and the pin map are Waveshare's, from the
[ESP32-S3-AUDIO-Board wiki](https://www.waveshare.com/wiki/ESP32-S3-AUDIO-Board).
