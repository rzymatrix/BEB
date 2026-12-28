#pragma once
#include <Arduino.h>

// Microphones (ES7210) and speaker (ES8311) on one full-duplex I2S bus, driven by esp_codec_dev.
// Two tasks on core 0: the mic task measures sound level and reports events; the play task synthesises
// and plays sounds. Call audio::begin() after Wire.begin(): the codecs share Wire's I2C bus.

namespace audio {

enum Sound : uint8_t { SND_CHIME, SND_TEST, SND_EEP, SND_HAPPY };

// Events posted (as chars) to the queue given to begin():
//   'L' loud sudden sound (clap, bang)   'A' ongoing sound started   'Q' quiet again
bool begin(QueueHandle_t events);
bool ok();                      // codecs found and running

void play(Sound s);             // queue a sound; mic events are ignored while it plays
bool playing();
void setVolume(int pct);        // 0..100
int volume();

float level();                  // smoothed loudness above the noise floor, 0..1 (for animation)
float levelDb();                // last block, dBFS
float floorDb();                // tracked noise floor, dBFS

}  // namespace audio
