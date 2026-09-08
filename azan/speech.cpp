#include <Arduino.h>
#include "speech.h"
#include "audio.h"
#include "config.h"

// Clips come from tools_gen_speech.sh already at the rate and format the I2S
// path uses, so nothing is decoded or resampled here - the firmware just
// streams bytes off flash.
//
// The sentence is cut at phrase boundaries ("Next prayer is Fazaar, in" is one
// clip) so only the numbers and units are stitched, and a short gap goes in at
// each join. Word-by-word concatenation with no gaps was unintelligible.

#define GAP_MS 150

static void play(const char *name) {
  char path[40];
  snprintf(path, sizeof(path), "/sp/%s.wav", name);
  audioPlayFile(path, nullptr, 0, false);
}

static void gap() { audioSilence(GAP_MS); }

void speakClip(const char *name) {
  audioAmplifier(true);
  audioSilence(60);              // let the amp settle before the first word
  play(name);
  audioSilence(120);
  audioAmplifier(false);
}

void speakVolume(const char *level) {
  audioAmplifier(true);
  audioSilence(60);
  play("volume");
  gap();
  play(level);
  audioSilence(120);
  audioAmplifier(false);
}

void speakNextPrayer(int slotIdx, int minutesAway) {
  if (slotIdx < 0) { speakClip("noclock"); return; }

  char clip[12];
  int h = minutesAway / 60;
  int m = minutesAway % 60;

  audioAmplifier(true);
  audioSilence(60);

  if (minutesAway <= 0) {
    snprintf(clip, sizeof(clip), "now_s%d", slotIdx);
    play(clip);
  } else {
    snprintf(clip, sizeof(clip), "next_s%d", slotIdx);
    play(clip);
    gap();

    if (h == 0 && m == 0) {
      play("lessmin");
    } else {
      if (h > 0) {
        snprintf(clip, sizeof(clip), "n%d", h);
        play(clip);
        gap();
        if (m > 0) play(h == 1 ? "hour_and" : "hours_and");
        else       play(h == 1 ? "hour"     : "hours");
        if (m > 0) gap();
      }
      if (m > 0) {
        snprintf(clip, sizeof(clip), "n%d", m);
        play(clip);
        gap();
        play(m == 1 ? "minute" : "minutes");
      }
    }
  }

  audioSilence(150);
  audioAmplifier(false);
}
