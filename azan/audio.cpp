#include <Wire.h>
#include <LittleFS.h>
#include <ESP_I2S.h>
#include "es8311.h"
#include "audio.h"
#include "config.h"

// Two rules learned the hard way in 02_beep, do not reorder them:
//   1. Start I2S and push silence BEFORE es8311_init(), so MCLK is already
//      running when the codec latches its clock config. Otherwise: ticking.
//   2. Slot mode must be STEREO. MONO halves the frame rate and everything
//      comes out an octave low and warbly.
// The WAV is 16 kHz / 16-bit / mono, so each sample is duplicated into both
// slots at playback time.

static I2SClass i2s;
static es8311_handle_t codec = nullptr;

#define CHUNK_FRAMES 512
static int16_t inBuf[CHUNK_FRAMES];
static int16_t outBuf[CHUNK_FRAMES * 2];

struct WavInfo {
  uint32_t dataOffset;
  uint32_t dataLength;
  uint32_t sampleRate;
  uint16_t channels;
};

// --------------------------------------------------------------- expander

static bool tcaRead(uint8_t reg, uint8_t &val) {
  Wire.beginTransmission(TCA9555_ADDR);
  Wire.write(reg);
  if (Wire.endTransmission(true) != 0) return false;
  if (Wire.requestFrom((uint8_t)TCA9555_ADDR, (uint8_t)1) != 1) return false;
  val = Wire.read();
  return true;
}

static bool tcaWrite(uint8_t reg, uint8_t val) {
  Wire.beginTransmission(TCA9555_ADDR);
  Wire.write(reg);
  Wire.write(val);
  return Wire.endTransmission(true) == 0;
}

bool audioAmplifier(bool on) {
  uint8_t out, cfg;
  if (!tcaRead(REG_OUTPUT_1, out) || !tcaRead(REG_CONFIG_1, cfg)) return false;
  out = on ? (out | AMP_BIT) : (uint8_t)(out & ~AMP_BIT);
  cfg &= ~AMP_BIT;          // EXIO8 -> output; keys on 9/10/11 stay inputs
  if (!tcaWrite(REG_OUTPUT_1, out)) return false;
  if (!tcaWrite(REG_CONFIG_1, cfg)) return false;
  delay(50);
  return true;
}

// ------------------------------------------------------------------ setup

static void silence(uint32_t ms) {
  static int16_t zeros[512];
  uint32_t frames = (uint32_t)SAMPLE_RATE * ms / 1000;
  while (frames) {
    uint32_t n = frames > 256 ? 256 : frames;
    i2s.write((uint8_t *)zeros, n * 2 * sizeof(int16_t));
    frames -= n;
  }
}

bool audioBegin() {
  i2s.setPins(I2S_BCLK, I2S_LRCK, I2S_DOUT, -1, I2S_MCLK);
  if (!i2s.begin(I2S_MODE_STD, SAMPLE_RATE, I2S_DATA_BIT_WIDTH_16BIT,
                 I2S_SLOT_MODE_STEREO)) {
    Serial.println("i2s.begin failed");
    return false;
  }
  silence(200);

  codec = es8311_create(I2C_NUM_0, ES8311_ADDRESS_0);
  if (!codec) { Serial.println("es8311_create failed"); return false; }

  const es8311_clock_config_t clk = {
    .mclk_inverted      = false,
    .sclk_inverted      = false,
    .mclk_from_mclk_pin = true,
    .mclk_frequency     = SAMPLE_RATE * MCLK_MULTIPLE,
    .sample_frequency   = SAMPLE_RATE,
  };
  if (es8311_init(codec, &clk, ES8311_RESOLUTION_16, ES8311_RESOLUTION_16) != ESP_OK) {
    Serial.println("es8311_init failed");
    return false;
  }
  es8311_voice_volume_set(codec, VOLUME, nullptr);
  es8311_microphone_config(codec, false);
  es8311_voice_mute(codec, false);
  return true;
}

void audioSetVolume(int vol) {
  if (codec) es8311_voice_volume_set(codec, vol, nullptr);
}

// -------------------------------------------------------------- WAV reader

static bool wavParse(File &f, WavInfo &info) {
  char riff[12];
  if (f.read((uint8_t *)riff, 12) != 12) return false;
  if (memcmp(riff, "RIFF", 4) || memcmp(riff + 8, "WAVE", 4)) return false;

  bool haveFmt = false;
  while (f.available() >= 8) {
    char id[4];
    uint32_t size;
    f.read((uint8_t *)id, 4);
    f.read((uint8_t *)&size, 4);

    if (!memcmp(id, "fmt ", 4)) {
      uint16_t fmt, ch, bits, align;
      uint32_t rate, byteRate;
      f.read((uint8_t *)&fmt, 2);
      f.read((uint8_t *)&ch, 2);
      f.read((uint8_t *)&rate, 4);
      f.read((uint8_t *)&byteRate, 4);
      f.read((uint8_t *)&align, 2);
      f.read((uint8_t *)&bits, 2);
      if (fmt != 1 || bits != 16 || (ch != 1 && ch != 2)) return false;
      info.sampleRate = rate;
      info.channels   = ch;
      haveFmt = true;
      f.seek(f.position() + size - 16);
    } else if (!memcmp(id, "data", 4)) {
      if (!haveFmt) return false;
      info.dataOffset = f.position();
      info.dataLength = size;
      return true;
    } else {
      f.seek(f.position() + size + (size & 1));   // chunks are word-aligned
    }
  }
  return false;
}

// ---------------------------------------------------------------- playback

bool audioPlayFile(const char *path, AbortFn abort, uint32_t fadeMs, bool flushTail) {
  File f = LittleFS.open(path, "r");
  if (!f) { Serial.printf("cannot open %s\n", path); return false; }

  WavInfo info;
  if (!wavParse(f, info)) {
    Serial.println("not a 16-bit PCM WAV");
    f.close();
    return false;
  }

  f.seek(info.dataOffset);
  uint32_t remaining  = info.dataLength;
  uint32_t framesDone = 0;
  const uint32_t fadeFrames = SAMPLE_RATE * fadeMs / 1000;
  bool stopped = false;

  while (remaining) {
    if (abort && abort()) { stopped = true; break; }

    uint32_t want = CHUNK_FRAMES * info.channels * sizeof(int16_t);
    if (want > remaining) want = remaining;
    int got = f.read((uint8_t *)inBuf, want);
    if (got <= 0) break;
    remaining -= got;

    uint32_t frames = got / (sizeof(int16_t) * info.channels);
    for (uint32_t i = 0; i < frames; i++) {
      int32_t l = info.channels == 1 ? inBuf[i] : inBuf[i * 2];
      int32_t r = info.channels == 1 ? inBuf[i] : inBuf[i * 2 + 1];
      uint32_t n = framesDone + i;
      if (fadeFrames && n < fadeFrames) {
        l = l * (int32_t)n / (int32_t)fadeFrames;
        r = r * (int32_t)n / (int32_t)fadeFrames;
      }
      outBuf[i * 2]     = (int16_t)l;
      outBuf[i * 2 + 1] = (int16_t)r;
    }
    framesDone += frames;
    i2s.write((uint8_t *)outBuf, frames * 2 * sizeof(int16_t));
  }

  // On a manual stop, fade the last chunk out so it does not end on a click.
  if (stopped) {
    const int32_t n = CHUNK_FRAMES;
    for (int32_t j = 0; j < n; j++) {
      int32_t g = n - j;
      outBuf[j * 2]     = (int16_t)((int32_t)outBuf[j * 2] * g / n);
      outBuf[j * 2 + 1] = (int16_t)((int32_t)outBuf[j * 2 + 1] * g / n);
    }
    i2s.write((uint8_t *)outBuf, n * 2 * sizeof(int16_t));
  }

  f.close();
  if (flushTail) silence(100);   // flush the codec pipeline
  return !stopped;
}

// ------------------------------------------------------------------ chime

// Boot feedback. Generated rather than stored so it costs no flash, and kept
// well below adhan volume - this fires every power-on.
static void tone(float hz, uint32_t ms, float amp) {
  const uint32_t frames = SAMPLE_RATE * ms / 1000;
  const uint32_t ramp   = SAMPLE_RATE * 8 / 1000;    // 8 ms in/out, no clicks
  float phase = 0.0f;
  const float step = 2.0f * PI * hz / SAMPLE_RATE;

  for (uint32_t done = 0; done < frames; ) {
    uint32_t n = frames - done;
    if (n > CHUNK_FRAMES) n = CHUNK_FRAMES;
    for (uint32_t i = 0; i < n; i++) {
      uint32_t idx = done + i;
      float env = 1.0f;
      if (idx < ramp)              env = (float)idx / ramp;
      else if (frames - idx < ramp) env = (float)(frames - idx) / ramp;
      int16_t s = (int16_t)(sinf(phase) * 32767.0f * amp * env);
      phase += step;
      if (phase > 2.0f * PI) phase -= 2.0f * PI;
      outBuf[i * 2] = outBuf[i * 2 + 1] = s;
    }
    i2s.write((uint8_t *)outBuf, n * 2 * sizeof(int16_t));
    done += n;
  }
}

void audioChime(bool ok) {
  audioAmplifier(true);
  if (ok) {
    tone(659.3f, 110, 0.22f);   // E5
    tone(880.0f, 110, 0.22f);   // A5
    tone(1174.7f, 190, 0.20f);  // D6
  } else {
    tone(311.1f, 220, 0.22f);
    tone(233.1f, 320, 0.22f);
  }
  silence(80);
  audioAmplifier(false);
}

bool audioPlayWav(const char *path, AbortFn abort) {
  return audioPlayFile(path, abort, FADE_IN_MS, true);
}

void audioSilence(uint32_t ms) { silence(ms); }
