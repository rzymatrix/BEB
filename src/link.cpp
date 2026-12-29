#include "link.h"
#include "audio.h"

namespace beb {

static const uint8_t VERSION = 1;
static const size_t MAX = 1024;
static volatile uint32_t s_seen = 0;
static volatile bool s_ever = false, s_muted = false;
static volatile char s_state = 'w';

bool connected() { return s_ever && millis() - s_seen < 3000; }
bool muted() { return s_muted; }
char state() { return s_state; }

void begin() {
  Serial.setRxBufferSize(32768);  // about a second of speech
  Serial.setTxBufferSize(16384);
}

bool send(char type, const void* data, size_t n) {
  uint8_t f[MAX + 6];
  if (n > MAX) return false;
  f[0] = 0xA5; f[1] = 0x5A; f[2] = type; f[3] = n & 0xFF; f[4] = n >> 8;
  if (n) memcpy(f + 5, data, n);
  uint8_t sum = type;
  for (size_t i = 0; i < n; i++) sum += f[5 + i];
  f[5 + n] = sum;
  if ((size_t)Serial.availableForWrite() < n + 6) return false;
  return Serial.write(f, n + 6) == n + 6;
}

static void sendMuted(char type) {
  uint8_t d[2] = {VERSION, (uint8_t)s_muted};
  if (type == 'h') send('h', d, 2);
  else send('m', d + 1, 1);
}

void toggleMuted() {
  s_muted = !s_muted;
  sendMuted('m');
}

static void received(char type, const uint8_t* d, size_t n) {
  if (type == 'H' && !connected()) s_state = 'w';
  s_seen = millis();
  s_ever = true;
  switch (type) {
    case 'H': sendMuted('h'); break;
    case 'S': if (n) s_state = d[0]; break;
    case 'M': if (n) s_muted = d[0]; break;
    case 'V': if (n) audio::setVolume(d[0]); break;
    case 'P': audio::speak((const int16_t*)d, n / 2); break;
    case 'E': audio::speakEnd(); break;
  }
}

void poll(void (*command)(char)) {
  alignas(4) static uint8_t f[MAX + 6];
  static size_t have = 0;
  static uint32_t last = 0;
  if (have && millis() - last > 300) have = 0;  // half a frame, and then nothing
  static uint8_t in[512];
  int got;
  while (Serial.available() && (got = Serial.read(in, sizeof(in))) > 0) {
    last = millis();
    for (int i = 0; i < got; i++) {
      uint8_t b = in[i];
      if (have == 0 && b != 0xA5) { command((char)b); continue; }
      if (have == 1 && b != 0x5A) { have = 0; continue; }
      f[have++] = b;
      if (have < 5) continue;
      size_t n = f[3] | (f[4] << 8);
      if (n > MAX) { have = 0; continue; }
      if (have < n + 6) continue;
      uint8_t sum = f[2];
      for (size_t k = 0; k < n; k++) sum += f[5 + k];
      have = 0;
      if (sum == b) {
        alignas(4) static uint8_t payload[MAX];
        memcpy(payload, f + 5, n);
        received((char)f[2], payload, n);
      }
    }
  }
}

}  // namespace beb
