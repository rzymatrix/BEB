#pragma once
#include <Arduino.h>
#include "st7305.h"

// The buddy's face: two rounded eyes with eyelids and cheeks, and a mouth.
// Each mood is a set of shape parameters (Expr); the face eases between them, so changes look smooth.
// Only the render task touches a Face.

// KEY steps through the moods in this order; serial '0'..'9' picks one directly.
enum Mood : uint8_t {
  NEUTRAL, HAPPY, EXCITED, LOVE, CURIOUS, THINKING, SURPRISED, SAD, ANGRY, SLEEPY, MOOD_COUNT
};
const char* moodName(Mood m);

struct Expr {  // all floats: the face eases every field toward the mood's values
  float eyeW, eyeH, radius;  // eye size and corner radius (px at scale 1)
  float topLid;              // 0..1 of the eye covered from the top
  float tilt;                // lid slope: + inner corners lower (cross), - outer corners lower (sad)
  float cheek;               // 0..1 of the eye pushed up from below (smiling eyes)
  float mouthCurve;          // px; + smile, - frown
  float mouthW;              // px
  float mouthOpen;           // 0 closed curve .. 1 round "O"
  float lidL, lidR;          // extra top lid per eye (left / right on screen)
  float eyeAsym;             // + right eye bigger, left smaller
  float mouthX;              // px sideways
  float mouthTilt;           // px; + right end higher (smirk)
  float heart;               // 0..1, heart-shaped eyes above 0.5
  float grin;                // 0..1, open "D" smile
};

// Where the face sits and how big it is. Mood shapes are designed at scale 1 (full 400x300 screen).
struct FaceLayout {
  float cx = 200, eyeY = 110, mouthY = 208, eyeGap = 64, scale = 1;
  float mouthScale = 1;        // extra size for the mouth on top of scale
  float zsX = 324, zsY = 84;   // where decorations (z's, ?, dots, hearts) start
};

class Face {
 public:
  void setLayout(const FaceLayout& l) { L_ = l; }
  void begin(uint32_t now);
  void update(uint32_t now);              // advance blink, gaze, easing, idle timers
  void draw(ST7305& g, uint32_t now);     // draw into the frame buffer (does not clear it)

  void setMood(Mood m, uint32_t now);     // user's choice: cancels auto sleep / temporary moods
  void nextMood(uint32_t now) { setMood((Mood)((mood_ + 1) % MOOD_COUNT), now); }
  bool poke(uint32_t now);                // any interaction; returns true if it woke the buddy
  void startle(uint32_t now);             // sudden loud sound: brief surprise (wakes it too)
  void setListening(bool on) { listening_ = on; }  // ongoing sound nearby
  void setSoundLevel(float l) { sound_ = l; }      // 0..1, makes the eyes bounce while listening
  void setTalking(float l) { talk_ = l; }          // 0..1, moves the mouth with BEB's voice
  void blink(uint32_t now) { blinkStart_ = now; }
  Mood mood() const { return mood_; }

  static const uint32_t SLEEP_AFTER_MS = 10UL * 60 * 1000;  // doze off after 10 min alone

 private:
  void applyMood(Mood m, uint32_t now);
  void tempMood(Mood m, uint32_t now, uint32_t ms);  // show m for a while, then return
  void drawEye(ST7305& g, float cx, float cy, float w, float h, bool left);
  void drawMouth(ST7305& g, float cx, float cy);
  void drawDecor(ST7305& g, uint32_t now, float bob);

  FaceLayout L_;
  Mood mood_ = NEUTRAL, prevMood_ = NEUTRAL;
  Expr cur_{}, tgt_{};
  uint32_t lastUpdate_ = 0, lastPoke_ = 0, tempUntil_ = 0, nextIdleEmote_ = 0;
  bool autoSlept_ = false;
  bool listening_ = false;
  float talk_ = 0, mouth_ = 0;    // mouth_ eases toward talk_
  float sound_ = 0, listen_ = 0;  // listen_ eases toward the listening pose

  uint32_t blinkStart_ = 0, nextBlink_ = 0, blinkDur_ = 200;
  bool doubleBlink_ = false;
  float open_ = 1;  // 1 open .. ~0 shut

  uint32_t nextGlance_ = 0;
  float lookX_ = 0, lookY_ = 0, tLookX_ = 0, tLookY_ = 0;  // -1..1
};
