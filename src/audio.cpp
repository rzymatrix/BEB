#include "audio.h"
#include <math.h>
#include <driver/i2s_tdm.h>
#include <driver/i2c_master.h>
#include <esp32-hal-i2c.h>
#include "esp_codec_dev.h"
#include "esp_codec_dev_defaults.h"
#include "board.h"
#include "link.h"
#include <freertos/stream_buffer.h>
#include <freertos/idf_additions.h>

namespace audio {

static const int RATE = 16000;          // ESP-SR (wake words) wants 16 kHz, so start there
static const int BLOCK = RATE / 50;     // 20 ms of frames
static const int CH = 2;

static esp_codec_dev_handle_t s_play = nullptr, s_rec = nullptr;
static QueueHandle_t s_events = nullptr, s_sounds = nullptr;
static volatile bool s_ok = false, s_playing = false;
static volatile uint32_t s_quietAfter = 0;  // ignore the mics until this millis() (own sound + echo)
static volatile float s_level = 0, s_db = -90, s_floor = -60;
static volatile int s_vol = 70;
static StreamBufferHandle_t s_voice = nullptr;  // sound from the PC, waiting to be played
static volatile bool s_voiceEnd = false;
static volatile float s_out = 0, s_ch[CH] = {-90, -90};

bool ok() { return s_ok; }
bool playing() { return s_playing; }
int volume() { return s_vol; }
float level() { return s_level; }
float levelDb() { return s_db; }
float floorDb() { return s_floor; }
float outLevel() { return s_out; }
float channelDb(int ch) { return s_ch[ch]; }

void speak(const int16_t* mono, size_t n) {
  if (!s_voice) return;
  s_voiceEnd = false;
  xStreamBufferSend(s_voice, mono, n * 2, 0);
}

void speakEnd() {
  if (s_voice) s_voiceEnd = true;
  else beb::send('d', nullptr, 0);
}

void setVolume(int pct) {
  s_vol = constrain(pct, 0, 100);
  if (s_play) esp_codec_dev_set_out_vol(s_play, s_vol);
}

void play(Sound s) {
  if (s_sounds) xQueueSend(s_sounds, &s, 0);
}

static void post(char c) {
  if (s_events) xQueueSend(s_events, &c, 0);
}

// ---------- mic task: loudness, noise floor, events ----------
static void micTask(void*) {
  static int16_t buf[BLOCK * CH];
  float prevDb = -90;
  uint32_t lastLoud = 0, activeSince = 0, quietSince = 0;
  bool active = false;
  for (;;) {
    if (esp_codec_dev_read(s_rec, buf, sizeof(buf)) != ESP_CODEC_DEV_OK) { vTaskDelay(10); continue; }
    uint32_t now = millis();

    // Off means off: the sound is thrown away here, and nothing reacts to it.
    if (beb::connected() && beb::muted()) {
      s_level = 0; s_db = -90; prevDb = -90; active = false; activeSince = 0;
      continue;
    }
    if (beb::hearing() && (int32_t)(now - s_quietAfter) >= 0) {
      static int16_t mono[BLOCK];
      for (int i = 0; i < BLOCK; i++) mono[i] = (buf[i * 2] + buf[i * 2 + 1]) / 2;
      beb::send('a', mono, sizeof(mono));
    }
    for (int c = 0; c < CH; c++) {
      double m = 0, q = 0;
      for (int i = 0; i < BLOCK; i++) m += buf[i * CH + c];
      m /= BLOCK;
      for (int i = 0; i < BLOCK; i++) { double v = buf[i * CH + c] - m; q += v * v; }
      s_ch[c] = 20.0f * log10f(sqrt(q / BLOCK) / 32768.0f + 1e-6f);
    }

    double sum = 0, mean = 0;
    for (int i = 0; i < BLOCK * CH; i++) mean += buf[i];
    mean /= BLOCK * CH;  // remove DC offset
    for (int i = 0; i < BLOCK * CH; i++) { double v = buf[i] - mean; sum += v * v; }
    float rms = sqrt(sum / (BLOCK * CH));
    float db = 20.0f * log10f(rms / 32768.0f + 1e-6f);
    s_db = db;

    bool muted = (int32_t)(now - s_quietAfter) < 0;
    if (!muted) {
      // Noise floor: drops quickly to quieter levels, creeps up slowly (~1 dB/s)
      float fl = s_floor;
      fl = db < fl ? fl + (db - fl) * 0.2f : fl + 0.02f;
      s_floor = constrain(fl, -90.0f, -20.0f);
    }
    float above = db - s_floor;
    float target = muted ? 0 : constrain(above / 30.0f, 0.0f, 1.0f);
    s_level = s_level + (target - s_level) * (target > s_level ? 0.6f : 0.15f);

    if (!muted) {
      // Sudden loud sound: well above the floor and a sharp jump from the previous block
      if (above > 26 && db - prevDb > 14 && db > -38 && now - lastLoud > 1000) {
        lastLoud = now;
        post('L');
      }
      // Ongoing sound (talking, music): 14 dB+ above the floor for 1.5 s; quiet after 3 s below it
      if (above > 14) {
        quietSince = 0;
        if (!activeSince) activeSince = now;
        if (!active && now - activeSince > 1500) { active = true; post('A'); }
      } else {
        if (!quietSince) quietSince = now;
        if (now - quietSince > 400) activeSince = 0;
        if (active && now - quietSince > 3000) { active = false; post('Q'); }
      }
    }
    prevDb = muted ? -90 : db;
  }
}

// ---------- play task: tiny synthesiser ----------
struct Note { uint16_t hz, ms; };  // hz 0 = rest; hz > 20000 = sweep marker (see SND_TEST)

static const Note CHIME[] = {{1047, 110}, {1319, 110}, {1568, 220}, {0, 0}};
static const Note EEP[]   = {{1400, 50}, {2100, 70}, {0, 0}};
static const Note HAPPY[] = {{1319, 80}, {1568, 80}, {2093, 80}, {1568, 80}, {2093, 160}, {0, 0}};
static const Note TEST[]  = {{440, 400}, {0, 150}, {880, 400}, {0, 150}, {1760, 400}, {0, 150},
                             {65535, 2000}, {0, 0}};  // then a 200 Hz -> 4 kHz sweep

static void writeTone(float f0, float f1, int ms) {
  static int16_t out[BLOCK * CH];
  static float phase = 0;
  int total = RATE * ms / 1000, done = 0;
  int fade = RATE / 200;  // 5 ms fade in/out, no clicks
  while (done < total) {
    int n = min(BLOCK, total - done);
    for (int i = 0; i < n; i++) {
      int k = done + i;
      float f = f0 + (f1 - f0) * k / total;
      float amp = 0;
      if (f > 0) {
        amp = 0.55f;
        if (k < fade) amp *= (float)k / fade;
        if (total - k < fade) amp *= (float)(total - k) / fade;
        phase += 6.2831853f * f / RATE;
        if (phase > 6.2831853f) phase -= 6.2831853f;
      }
      // sine plus a little 3rd harmonic: carries better on a small speaker
      float v = amp * (sinf(phase) + 0.25f * sinf(3 * phase)) / 1.25f;
      out[i * 2] = out[i * 2 + 1] = (int16_t)(v * 32767);
    }
    esp_codec_dev_write(s_play, out, n * CH * sizeof(int16_t));
    done += n;
  }
}

// BEB's voice: starts when a little is waiting, ends when the PC said so and everything was played.
static void playVoice() {
  static int16_t mono[BLOCK], out[BLOCK * CH];
  s_playing = true;
  uint32_t lastData = millis();
  for (;;) {
    s_quietAfter = millis() + 60000;
    size_t got = xStreamBufferReceive(s_voice, mono, sizeof(mono), pdMS_TO_TICKS(20)) / 2;
    if (!got) {
      s_out = 0;
      if ((s_voiceEnd && xStreamBufferIsEmpty(s_voice)) || millis() - lastData > 15000 || !beb::connected()) break;
      continue;  // the next sentence is still being made
    }
    lastData = millis();
    double sum = 0;
    for (size_t i = 0; i < got; i++) {
      out[i * 2] = out[i * 2 + 1] = mono[i];
      sum += (double)mono[i] * mono[i];
    }
    s_out = constrain(sqrtf(sum / got) / 6000.0f, 0.0f, 1.0f);
    esp_codec_dev_write(s_play, out, got * CH * sizeof(int16_t));
  }
  s_out = 0;
  writeTone(0, 0, 120);  // flush the DMA buffers with silence
  s_voiceEnd = false;
  s_playing = false;
  s_quietAfter = millis() + 300;  // let the echo die down
  beb::send('d', nullptr, 0);
}

static void playTask(void*) {
  Sound s;
  for (;;) {
    if (xStreamBufferBytesAvailable(s_voice) >= RATE / 10 * 2 || s_voiceEnd) { playVoice(); continue; }
    if (xQueueReceive(s_sounds, &s, pdMS_TO_TICKS(10)) != pdTRUE) continue;
    const Note* seq = s == SND_CHIME ? CHIME : s == SND_EEP ? EEP : s == SND_HAPPY ? HAPPY : TEST;
    s_playing = true;
    s_quietAfter = millis() + 60000;
    for (const Note* n = seq; n->ms; n++) {
      if (n->hz > 20000) writeTone(200, 4000, n->ms);
      else writeTone(n->hz, n->hz, n->ms);
    }
    writeTone(0, 0, 120);  // flush the DMA buffers with silence
    s_playing = false;
    s_quietAfter = millis() + 400;  // let the echo die down
  }
}

// ---------- codec setup (mirrors Waveshare's codec_board config "S3_RLCD_4_2") ----------
bool begin(QueueHandle_t events) {
  s_events = events;
  i2c_master_bus_handle_t bus = (i2c_master_bus_handle_t)i2cBusHandle(0);
  if (!bus) { Serial.println("audio: no I2C bus (call Wire.begin first)"); return false; }

  i2s_chan_handle_t tx = nullptr, rx = nullptr;
  i2s_chan_config_t chan = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_AUTO, I2S_ROLE_MASTER);
  chan.auto_clear = true;  // silence when nothing is queued
  if (i2s_new_channel(&chan, &tx, &rx) != ESP_OK) { Serial.println("audio: no I2S channel"); return false; }
  i2s_tdm_config_t tdm = {
    .clk_cfg = I2S_TDM_CLK_DEFAULT_CONFIG((uint32_t)RATE),
    .slot_cfg = I2S_TDM_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_STEREO,
                  (i2s_tdm_slot_mask_t)(I2S_TDM_SLOT0 | I2S_TDM_SLOT1 | I2S_TDM_SLOT2 | I2S_TDM_SLOT3)),
    .gpio_cfg = {
      .mclk = (gpio_num_t)PIN_I2S_MCLK, .bclk = (gpio_num_t)PIN_I2S_BCLK, .ws = (gpio_num_t)PIN_I2S_WS,
      .dout = (gpio_num_t)PIN_I2S_DOUT, .din = (gpio_num_t)PIN_I2S_DIN,
      .invert_flags = {},
    },
  };
  tdm.slot_cfg.total_slot = 4;
  i2s_channel_init_tdm_mode(tx, &tdm);
  i2s_channel_init_tdm_mode(rx, &tdm);

  audio_codec_i2s_cfg_t i2s_cfg = {};
  i2s_cfg.rx_handle = rx;
  i2s_cfg.tx_handle = tx;
  const audio_codec_data_if_t* data = audio_codec_new_i2s_data(&i2s_cfg);
  const audio_codec_gpio_if_t* gpio = audio_codec_new_gpio();

  audio_codec_i2c_cfg_t c8311 = {};
  c8311.addr = ES8311_CODEC_DEFAULT_ADDR;
  c8311.bus_handle = bus;
  es8311_codec_cfg_t es8311 = {};
  es8311.ctrl_if = audio_codec_new_i2c_ctrl(&c8311);
  es8311.gpio_if = gpio;
  es8311.codec_mode = ESP_CODEC_DEV_WORK_MODE_DAC;
  es8311.pa_pin = PIN_PA_EN;
  es8311.use_mclk = true;
  es8311.hw_gain.pa_gain = PA_GAIN_DB;
  const audio_codec_if_t* out_if = es8311_codec_new(&es8311);

  audio_codec_i2c_cfg_t c7210 = {};
  c7210.addr = ES7210_CODEC_DEFAULT_ADDR;
  c7210.bus_handle = bus;
  es7210_codec_cfg_t es7210 = {};
  es7210.ctrl_if = audio_codec_new_i2c_ctrl(&c7210);
  es7210.mic_selected = ES7120_SEL_MIC1 | ES7120_SEL_MIC2 | ES7120_SEL_MIC3 | ES7120_SEL_MIC4;
  const audio_codec_if_t* in_if = es7210_codec_new(&es7210);

  if (!out_if || !in_if) { Serial.println("audio: codec not found on I2C"); return false; }

  esp_codec_dev_cfg_t pcfg = {.dev_type = ESP_CODEC_DEV_TYPE_OUT, .codec_if = out_if, .data_if = data};
  esp_codec_dev_cfg_t rcfg = {.dev_type = ESP_CODEC_DEV_TYPE_IN, .codec_if = in_if, .data_if = data};
  s_play = esp_codec_dev_new(&pcfg);
  s_rec = esp_codec_dev_new(&rcfg);

  esp_codec_dev_sample_info_t fs = {};
  fs.sample_rate = RATE;
  fs.channel = CH;
  fs.bits_per_sample = 16;
  if (esp_codec_dev_open(s_play, &fs) != ESP_CODEC_DEV_OK || esp_codec_dev_open(s_rec, &fs) != ESP_CODEC_DEV_OK) {
    Serial.println("audio: codec open failed");
    return false;
  }
  esp_codec_dev_set_out_vol(s_play, s_vol);
  esp_codec_dev_set_in_gain(s_rec, 30.0);

  s_sounds = xQueueCreate(4, sizeof(Sound));
  s_voice = xStreamBufferCreateWithCaps(RATE * 2 * 3, 1, MALLOC_CAP_SPIRAM);  // 3 seconds
  if (!s_voice) { Serial.println("audio: no memory for speech"); return false; }
  xTaskCreatePinnedToCore(micTask, "mic", 4096, nullptr, 5, nullptr, 0);
  xTaskCreatePinnedToCore(playTask, "play", 4096, nullptr, 4, nullptr, 0);
  s_ok = true;
  Serial.println("audio: ES8311 + ES7210 ready");
  return true;
}

}  // namespace audio
