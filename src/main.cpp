// Desk buddy: an animated face on the Waveshare ESP32-S3-RLCD-4.2.
//
// Tasks (kept audio-ready):
//   render task (core 1, prio 2): owns the LCD and the Face; draws a frame every FRAME_MS.
//   loop()      (core 1, prio 1): button, serial commands, SHTC3 sensor. Never blocks for long.
//   mic task + play task (core 0, prio 5/4): see audio.cpp. Core 0 also runs Wi-Fi if we add it.
// The frame buffer lives in internal RAM; PSRAM stays free for audio buffers.
//
// BEB on the PC talks to the board over USB or Wi-Fi (link.h, net.h). Then the face shows what he is doing, KEY switches his microphone
// off and on, and the logo left of the face shows whether he hears you.
// KEY without BEB: press = next mood (or wake the buddy if it dozed off); hold 1 s = speaker test.
// Hold KEY while booting = test pattern.
// Serial (115200): 0-9 set mood, n next mood, b blink, t test pattern on/off, p dump frame as hex,
//   s speaker test, c chime, h happy trill, + / - volume, l print sound levels on/off,
//   r / R sound reactions off / on.
// Sound: a sudden loud sound startles the buddy (and wakes it); ongoing sound makes it listen.
#include <Arduino.h>
#include <Wire.h>
#include <Fonts/FreeSansBold12pt7b.h>  // test pattern
#include "board.h"
#include "st7305.h"
#include "face.h"
#include "audio.h"
#include "link.h"

static const uint32_t FRAME_MS = 50;  // 20 fps; a full SPI push takes ~12 ms

ST7305 lcd(PIN_LCD_SCLK, PIN_LCD_MOSI, PIN_LCD_CS, PIN_LCD_DC, PIN_LCD_RST);
Face face;

static QueueHandle_t cmdQ;                    // chars from loop() to the render task
static volatile float g_tempC = NAN, g_hum = NAN;
static bool g_bootTest = false;

// ---------- display test pattern ----------
static void drawTestPattern() {
  lcd.clear();
  lcd.drawRect(0, 0, 400, 300, INK);
  lcd.drawRect(3, 3, 394, 294, INK);
  lcd.fillRect(10, 10, 40, 40, INK);                    // top-left square
  lcd.fillCircle(370, 30, 20, INK);                     // top-right circle
  lcd.drawLine(10, 290, 50, 250, INK);                  // bottom-left X
  lcd.drawLine(10, 250, 50, 290, INK);
  lcd.fillTriangle(390, 290, 350, 290, 390, 250, INK);  // bottom-right triangle
  lcd.setFont(&FreeSansBold12pt7b);
  lcd.setTextColor(INK);
  lcd.setCursor(150, 40); lcd.print("TOP  ^");
  lcd.setCursor(110, 140); lcd.print("Hello, desk buddy!");
  lcd.setFont();
  lcd.setCursor(110, 160); lcd.print("Press KEY to see the face");
  for (int i = 0; i < 20; i++)
    for (int j = 0; j < 2; j++)
      if ((i + j) & 1) lcd.fillRect(120 + i * 8, 190 + j * 8, 8, 8, INK);
  for (int x = 120; x < 280; x += 2) lcd.drawFastVLine(x, 215, 12, INK);
}

// ---------- top-only layout ----------
// SCREEN_TOP_ONLY (platformio.ini): this panel only shows its top ~130 rows, so the face fits in 400x130.
// Only the face is drawn; the SHTC3 and mic level are still measured, just not shown.
static FaceLayout topLayout() {
  FaceLayout l;
  // Your photo: the panel shows rows 0..~135, so the face spans about 5..130.
  l.cx = 200; l.eyeY = 50; l.mouthY = 114; l.eyeGap = 64; l.scale = 0.8f; l.mouthScale = 1.2f;
  l.zsX = 318; l.zsY = 46;
  return l;
}

// ---------- frame dump over serial (for previews on the PC) ----------
// "FRAME 400 300", then 300 rows of 100 hex digits (1 = ink, MSB = leftmost), then "END".
static void dumpFrame() {
  static const char hex[] = "0123456789abcdef";
  char line[ST7305::W / 4 + 2];
  Serial.printf("FRAME %d %d mood=%s\n", ST7305::W, ST7305::H, moodName(face.mood()));
  for (int y = 0; y < ST7305::H; y++) {
    for (int x = 0; x < ST7305::W; x += 4) {
      uint8_t n = 0;
      for (int i = 0; i < 4; i++) n = (n << 1) | (lcd.getPixel(x + i, y) == INK);
      line[x / 4] = hex[n];
    }
    line[ST7305::W / 4] = '\n';
    Serial.write((const uint8_t*)line, ST7305::W / 4 + 1);
    if (y % 8 == 7) vTaskDelay(1);  // pace it: HWCDC drops queued bytes if it thinks the host left
  }
  Serial.println("END");
}

// ---------- microphone logo, left of the face: plain = BEB hears you, crossed out = he doesn't ----------
static void drawMic(bool on) {
  const int x = 27, y = 58;  // centre of the logo
  lcd.fillRoundRect(x - 8, y - 27, 17, 34, 8, INK);
  for (int t = 0; t < 3; t++) lcd.drawCircleHelper(x, y, 14 + t, 0x4 | 0x8, INK);  // the holder: lower half of a ring
  lcd.fillRect(x - 16, y - 8, 3, 9, INK);
  lcd.fillRect(x + 14, y - 8, 3, 9, INK);
  lcd.fillRect(x - 1, y + 16, 3, 8, INK);
  lcd.fillRoundRect(x - 9, y + 23, 19, 4, 1, INK);
  if (on) return;
  for (int d = -6; d <= 6; d++) lcd.drawLine(x - 21 + d, y + 26, x + 21 + d, y - 28, PAPER);
  for (int d = -2; d <= 2; d++) lcd.drawLine(x - 21 + d, y + 26, x + 21 + d, y - 28, INK);
}

// ---------- the face follows BEB ----------
static void followBeb(uint32_t now) {
  static char shown = 0;
  char s = beb::connected() ? beb::state() : 0;
  if (s == 'l' && beb::muted()) s = 'r';  // KEY was pressed while he listened
  face.setTalking(audio::outLevel());
  if (s == shown) return;
  shown = s;
  face.setListening(s == 'l');
  switch (s) {
    case 0:   face.setMood(NEUTRAL, now); break;   // no BEB: the buddy lives on its own
    case 'l': face.setMood(NEUTRAL, now); break;
    case 't': face.setMood(THINKING, now); break;
    case 'x': face.setMood(CURIOUS, now); break;
    case 's': face.setMood(HAPPY, now); break;
    default:  face.setMood(SLEEPY, now);           // nothing to do
  }
}

// ---------- render task ----------
static void renderTask(void*) {
  lcd.begin();
  bool test = g_bootTest;
  bool reactions = true;  // sound reactions; 'r' off / 'R' on (snap.py turns them off while capturing)
#ifdef SCREEN_TOP_ONLY
  face.setLayout(topLayout());
#endif
  face.begin(millis());
  TickType_t wake = xTaskGetTickCount();
  for (;;) {
    uint32_t now = millis();
    bool snap = false;
    char c;
    while (xQueueReceive(cmdQ, &c, 0) == pdTRUE) {
      switch (c) {
        case 'k':  // KEY press
          if (test) test = false;
          else if (!face.poke(now)) face.nextMood(now);
          Serial.printf("mood: %s\n", moodName(face.mood()));
          break;
        case 'n': face.nextMood(now); Serial.printf("mood: %s\n", moodName(face.mood())); break;
        case 'b': face.blink(now); break;
        case 't': test = !test; break;
        case 'p': snap = true; break;
        case 'r': reactions = false; face.setListening(false); Serial.println("sound reactions off"); break;
        case 'R': reactions = true; Serial.println("sound reactions on"); break;
        case 'L':  // loud sudden sound
          if (!reactions || beb::connected()) break;
          face.startle(now);
          Serial.println("sound: loud -> startled");
          break;
        case 'A': if (reactions && !beb::connected()) { face.setListening(true); Serial.println("sound: listening"); } break;
        case 'Q': if (beb::connected()) break; face.setListening(false); Serial.println("sound: quiet"); break;
        default:
          if (c >= '0' && c < '0' + MOOD_COUNT) {
            face.setMood((Mood)(c - '0'), now);
            Serial.printf("mood: %s\n", moodName(face.mood()));
          }
      }
    }

    face.setSoundLevel(audio::level());
    if (test) {
      drawTestPattern();
    } else {
      followBeb(now);
      face.update(now);
      lcd.clear();
      face.draw(lcd, now);
      drawMic(beb::hearing());
    }
    lcd.display();
    if (snap) dumpFrame();

    vTaskDelayUntil(&wake, pdMS_TO_TICKS(FRAME_MS));
  }
}

// ---------- SHTC3, as a non-blocking state machine ----------
static bool shtc3Cmd(uint16_t c) {
  Wire.beginTransmission(ADDR_SHTC3);
  Wire.write(c >> 8);
  Wire.write(c & 0xFF);
  return Wire.endTransmission() == 0;
}

static void pollClimate(uint32_t now) {
  static enum { IDLE, MEASURING } state = IDLE;
  static uint32_t t0 = 0, next = 0;
  if (state == IDLE && (int32_t)(now - next) >= 0) {
    next = now + 30000;
    if (!shtc3Cmd(0x3517)) return;  // wake
    delayMicroseconds(300);
    shtc3Cmd(0x7866);               // measure: T first, normal mode, no clock stretching
    t0 = now;
    state = MEASURING;
  } else if (state == MEASURING && now - t0 >= 15) {
    if (Wire.requestFrom(ADDR_SHTC3, 6) == 6) {
      uint16_t t = (Wire.read() << 8) | Wire.read(); Wire.read();
      uint16_t h = (Wire.read() << 8) | Wire.read(); Wire.read();
      g_tempC = -45.0f + 175.0f * t / 65536.0f;
      g_hum = 100.0f * h / 65536.0f;
    }
    shtc3Cmd(0xB098);               // sleep
    state = IDLE;
  }
}

static bool showLevels = false;

static void command(char c) {
  switch (c) {
    case 's': Serial.println("speaker test"); audio::play(audio::SND_TEST); break;
    case 'c': audio::play(audio::SND_CHIME); break;
    case 'h': audio::play(audio::SND_HAPPY); break;
    case '+': audio::setVolume(audio::volume() + 10); Serial.printf("volume %d\n", audio::volume()); break;
    case '-': audio::setVolume(audio::volume() - 10); Serial.printf("volume %d\n", audio::volume()); break;
    case 'l': showLevels = !showLevels; break;
    default: if (c > ' ' && c < 127) xQueueSend(cmdQ, &c, 0);
  }
}

void setup() {
  beb::begin();
  Serial.begin(115200);
  pinMode(PIN_KEY, INPUT_PULLUP);
  delay(5);
  g_bootTest = !digitalRead(PIN_KEY);
  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL, 400000);
  randomSeed(esp_random());
  cmdQ = xQueueCreate(16, sizeof(char));
  if (audio::begin(cmdQ)) audio::play(audio::SND_CHIME);
  xTaskCreatePinnedToCore(renderTask, "render", 8192, nullptr, 2, nullptr, 1);
  beb::start(command);
  Serial.println("desk buddy up");
}

void loop() {
  uint32_t now = millis();

  // KEY with 30 ms debounce. With BEB: switches his microphone off and on, as soon as it is pressed.
  // Without him: short press on release = next mood, long press (1 s) = speaker test.
  static bool stable = true, last = true, longDone = false;
  static uint32_t changed = 0, pressedAt = 0;
  bool k = digitalRead(PIN_KEY);
  if (k != last) { last = k; changed = now; }
  if (k != stable && now - changed > 30) {
    stable = k;
    if (!stable) {
      pressedAt = now;
      longDone = beb::connected();
      if (longDone) beb::toggleMuted();
    }
    else if (!longDone) { char c = 'k'; xQueueSend(cmdQ, &c, 0); }
  }
  if (!stable && !longDone && now - pressedAt > 1000) {
    longDone = true;
    Serial.println("speaker test");
    audio::play(audio::SND_TEST);
  }

  beb::poll();
  static uint32_t nextLevel = 0;
  if (showLevels && (int32_t)(now - nextLevel) >= 0) {
    nextLevel = now + 250;
    Serial.printf("level %.1f dBFS  floor %.1f  meter %.2f  mics %.1f %.1f%s\n", audio::levelDb(), audio::floorDb(),
                  audio::level(), audio::channelDb(0), audio::channelDb(1), audio::playing() ? "  (playing)" : "");
  }

  pollClimate(now);
  vTaskDelay(pdMS_TO_TICKS(5));
}
