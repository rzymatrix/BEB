#include "link.h"
#include "audio.h"
#include "net.h"

#ifdef TUNNEL_TEST
void tunnelIn(const uint8_t* d, size_t n);
void tunnelOut();
#endif

namespace beb {

static const uint8_t VERSION = 2;
static const size_t MAX = 1024;
static volatile uint32_t s_seen = 0;
static volatile bool s_ever = false, s_muted = false;
static volatile bool s_wifi = false;  // where BEB said hello last
static volatile char s_state = 'w';
static void (*s_command)(char) = nullptr;
static SemaphoreHandle_t s_lock = nullptr;  // messages come from two tasks: cable and Wi-Fi

bool connected() { return s_ever && millis() - s_seen < 3000; }
bool muted() { return s_muted; }
char state() { return s_state; }

static size_t frame(uint8_t* f, char type, const void* data, size_t n) {
  f[0] = 0xA5; f[1] = 0x5A; f[2] = type; f[3] = n & 0xFF; f[4] = n >> 8;
  if (n) memcpy(f + 5, data, n);
  uint8_t sum = type;
  for (size_t i = 0; i < n; i++) sum += f[5 + i];
  f[5 + n] = sum;
  return n + 6;
}

bool sendUsb(char type, const void* data, size_t n) {
  uint8_t f[MAX + 6];
  if (n > MAX) return false;
  n = frame(f, type, data, n);
  if ((size_t)Serial.availableForWrite() < n) return false;
  return Serial.write(f, n) == n;
}

bool send(char type, const void* data, size_t n) {
  if (!s_wifi) return sendUsb(type, data, n);
  uint8_t f[MAX + 6];
  if (n > MAX) return false;
  return net::send(f, frame(f, type, data, n));
}

void toggleMuted() {
  s_muted = !s_muted;
  uint8_t m = s_muted;
  send('m', &m, 1);
}

static void hello(uint8_t number) {
  uint32_t ip = net::address();
  uint8_t d[8] = {VERSION, (uint8_t)s_muted, (uint8_t)net::state()};
  memcpy(d + 3, &ip, 4);
  d[7] = number;
  send('h', d, sizeof(d));
}

static void received(char type, const uint8_t* d, size_t n, bool wifi) {
#ifdef TUNNEL_TEST
  if (type == 'T') return tunnelIn(d, n);
#endif
  if (type == 'W') { if (!wifi) net::setup(d, n); return; }
  if (type == 'H') {
    if (!connected()) s_state = 'w';
    s_wifi = wifi;
    hello(n ? d[0] : 0);
  }
  s_seen = millis();
  s_ever = true;
  switch (type) {
    case 'S': if (n) s_state = d[0]; break;
    case 'M': if (n) s_muted = d[0]; break;
    case 'V': if (n) audio::setVolume(d[0]); break;
    case 'P': audio::speak((const int16_t*)d, n / 2); break;
    case 'E': audio::speakEnd(); break;
    case 'N': net::scan([](const char* names, size_t n) { send('n', names, n); }); break;
  }
}

// Finds the messages in what comes in; plain characters outside them go to s_command.
struct Parser {
  bool wifi;
  size_t have = 0;
  uint32_t last = 0;
  alignas(4) uint8_t f[MAX + 6], payload[MAX];

  void feed(const uint8_t* in, size_t got) {
    if (have && millis() - last > (wifi ? 3000 : 300)) have = 0;  // half a frame, and then nothing
    last = millis();
    for (size_t i = 0; i < got; i++) {
      uint8_t b = in[i];
      if (have == 0 && b != 0xA5) { s_command((char)b); continue; }
      if (have == 1 && b != 0x5A) { have = 0; continue; }
      f[have++] = b;
      if (have < 5) continue;
      size_t n = f[3] | (f[4] << 8);
      if (n > MAX) { have = 0; continue; }
      if (have < n + 6) continue;
      uint8_t sum = f[2];
      for (size_t k = 0; k < n; k++) sum += f[5 + k];
      have = 0;
      if (sum != b) continue;
      memcpy(payload, f + 5, n);
      xSemaphoreTake(s_lock, portMAX_DELAY);
      received((char)f[2], payload, n, wifi);
      xSemaphoreGive(s_lock);
    }
  }
};

static Parser s_usb{false}, s_air{true};

void begin() {
  Serial.setRxBufferSize(32768);  // about a second of speech
  Serial.setTxBufferSize(16384);
}

void start(void (*command)(char)) {
  s_command = command;
  s_lock = xSemaphoreCreateMutex();
  net::begin([](const uint8_t* d, size_t n) { s_air.feed(d, n); });
}

void poll() {
  static uint8_t in[512];
  int got;
  while (Serial.available() && (got = Serial.read(in, sizeof(in))) > 0) s_usb.feed(in, got);
#ifdef TUNNEL_TEST
  tunnelOut();
#endif
}

}  // namespace beb
