#pragma once
#include <Arduino.h>
#include "st7305.h"

// The buddy's face: two rounded eyes with eyelids and cheeks, and a mouth.
// Each mood is a set of shape parameters (Expr); the face eases between them, so changes look smooth.
// Only the render task touches a Face.

enum Mood : uint8_t { NEUTRAL, HAPPY, SLEEPY, SURPRISED, SAD, MOOD_COUNT };
const char* moodName(Mood m);

struct Expr {
  float eyeW, eyeH, radius;  // eye size and corner radius (px)
  float topLid;              // 0..1 of the eye covered from the top
  float tilt;                // lid slope: + inner corners lower (cross), - outer corners lower (sad)
  float cheek;               // 0..1 of the eye pushed up from below (smiling eyes)
  float mouthCurve;          // px; + smile, - frown
  float mouthW;              // px
  float mouthOpen;           // 0 closed curve .. 1 round "O"
};

// Where the face sits and how big it is. Mood shapes are designed at scale 1 (full 400x300 screen).
struct FaceLayout {
  float cx = 200, eyeY = 110, mouthY = 208, eyeGap = 64, scale = 1;
  float zsX = 324, zsY = 84;  // where the sleepy "z"s start
};

class Face {
 public:
  void setLayout(const FaceLayout& l) { L_ = l; }
  void begin(uint32_t now);
  void update(uint32_t now);              // advance blink, gaze, easing, idle timers
  void draw(ST7305& g, uint32_t now);     // draw into the frame buffer (does not clear it)

  void setMood(Mood m, uint32_t now);     // user's choice: cancels auto sleep / surprise
  void nextMood(uint32_t now) { setMood((Mood)((mood_ + 1) % MOOD_COUNT), now); }
  bool poke(uint32_t now);                // any interaction; returns true if it woke the buddy
  void startle(uint32_t now);             // sudden loud sound: brief surprise (wakes it too)
  void setListening(bool on) { listening_ = on; }  // ongoing sound nearby
  void setSoundLevel(float l) { sound_ = l; }      // 0..1, makes the eyes bounce while listening
  void blink(uint32_t now) { blinkStart_ = now; }
  Mood mood() const { return mood_; }

  static const uint32_t SLEEP_AFTER_MS = 10UL * 60 * 1000;  // doze off after 10 min alone

 private:
  void applyMood(Mood m, uint32_t now);
  void drawEye(ST7305& g, float cx, float cy, float w, float h, bool left);
  void drawMouth(ST7305& g, float cx, float cy);
  void drawZs(ST7305& g, uint32_t now, int x, int y);

  FaceLayout L_;
  Mood mood_ = NEUTRAL, prevMood_ = NEUTRAL;
  Expr cur_{}, tgt_{};
  uint32_t lastUpdate_ = 0, lastPoke_ = 0, surpriseUntil_ = 0;
  bool autoSlept_ = false;
  bool listening_ = false;
  float sound_ = 0, listen_ = 0;  // listen_ eases toward the listening pose

  uint32_t blinkStart_ = 0, nextBlink_ = 0, blinkDur_ = 200;
  bool doubleBlink_ = false;
  float open_ = 1;  // 1 open .. ~0 shut

  uint32_t nextGlance_ = 0;
  float lookX_ = 0, lookY_ = 0, tLookX_ = 0, tLookY_ = 0;  // -1..1
};
