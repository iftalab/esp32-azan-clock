#!/bin/bash
# Builds the spoken-status clips with macOS `say`, in the exact format the
# firmware plays natively (16 kHz / 16-bit / mono PCM WAV, no decoding needed).
#
# Two lessons from the first attempt, which sounded robotic:
#   - Cut at phrase boundaries, not word boundaries. "Next prayer is Fazar, in"
#     is one clip so the intonation across it is natural; only the numbers and
#     units are stitched.
#   - Prayer names must be spelled phonetically or `say` mangles them.
#     Fajr -> "Fazaar" (the real spelling came out "Fajjer").
#     Dhuhr -> "Zuhoor" ("Juhaar" was heard as "Jumuah", "Zuu-hoor" sounded wrong).
set -e
VOICE=Daniel
RATE=170              # words per minute; the 175 default was slightly rushed
OUT=azan/data/sp
rm -rf "$OUT"; mkdir -p "$OUT"

gen() {
  local name="$1"; shift
  say -v "$VOICE" -r "$RATE" -o "/tmp/sp_$name.aiff" "$*"
  # Trim dead air but leave ~50 ms so words do not sound clipped; the firmware
  # adds a further gap between clips.
  ffmpeg -v error -y -i "/tmp/sp_$name.aiff" \
    -af "silenceremove=start_periods=1:start_threshold=-45dB:start_silence=0.05,areverse,silenceremove=start_periods=1:start_threshold=-45dB:start_silence=0.05,areverse,loudnorm=I=-18:TP=-2" \
    -ar 16000 -ac 1 -c:a pcm_s16le "$OUT/$name.wav"
  rm -f "/tmp/sp_$name.aiff"
}
export -f gen
export VOICE RATE OUT

# Six slots, chronological, matching S_* in prayer.h. Sunrise is in the list
# because it ends the Fazaar window - once Fazaar has passed, sunrise is the
# time that matters, not the next prayer.
NEXT=("Next prayer is Fazaar, in"
      "Sunrise is in"
      "Next prayer is Zuhoor, in"
      "Next prayer is Asaar, in"
      "Next prayer is Magreeb, in"
      "Next prayer is Ishaa, in")
NOW=("It is time for Fazaar"
     "It is sunrise"
     "It is time for Zuhoor"
     "It is time for Asaar"
     "It is time for Magreeb"
     "It is time for Ishaa")

{
  for i in 0 1 2 3 4 5; do
    echo "next_s$i|${NEXT[$i]}"
    echo "now_s$i|${NOW[$i]}"
  done
  echo "hour|hour"
  echo "hours|hours"
  # The comma is load-bearing. "hours and" renders as one blob, /aUez end/,
  # which is "thousand" without its leading /th/ - and after "two" the ear
  # supplies the missing consonant. The comma makes `say` put ~0.4 s of pause
  # inside the clip, which breaks the fusion. A full stop does nothing here.
  echo "hour_and|hour, and"
  echo "hours_and|hours, and"
  echo "minute|minute"
  echo "minutes|minutes"
  echo "lessmin|less than a minute"
  echo "volume|Volume"
  echo "quiet|quiet"
  echo "normal|normal"
  echo "loud|loud"
  echo "offline|Offline. Using stored prayer times."
  echo "noclock|The clock is not set."
  echo "synced|Time synchronised."
  echo "ready|Azan clock ready."
  echo "pair|Pairing mode. Open the E S P, B L E Provisioning app on your phone."
  echo "paired|Wi-Fi connected."
  echo "pairbad|That did not work. Check the Wi-Fi password, and try again."
  echo "pairend|Pairing stopped."
  for n in $(seq 1 59); do echo "n$n|$n"; done
} | xargs -P 8 -I{} bash -c 'IFS="|" read -r n t <<< "{}"; gen "$n" "$t"'

echo "clips: $(ls "$OUT" | wc -l | tr -d ' ')  size: $(du -sh "$OUT" | cut -f1)"
