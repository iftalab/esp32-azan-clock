#pragma once
#include <stdint.h>

// Spoken status, assembled from short clips in /sp on the filesystem. There is
// no display on this board, so the speaker is the only way to report anything
// once the USB cable is gone.
void speakClip(const char *name);
void speakNextPrayer(int slotIdx, int minutesAway);   // -1 index = unknown
void speakVolume(const char *level);
