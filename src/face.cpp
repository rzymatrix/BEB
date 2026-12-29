#include "face.h"
#include <math.h>

static const float LOOK_X = 28, LOOK_Y = 14;  // gaze travel in px at scale 1

static const Expr EXPR[MOOD_COUNT] = {
  // eyeW eyeH  rad  lid   tilt  cheek  curve mouthW open | lidL  lidR  asym  mX   mTilt heart grin
  {  72,  96,  26, 0.00,  0.00, 0.00,    6,   46,   0,    0.00, 0.00, 0.00,  0,    0,   0,   0 },  // NEUTRAL
  {  76,  92,  28, 0.00,  0.00, 0.42,   20,   64,   0,    0.00, 0.00, 0.00,  0,    0,   0,   0 },  // HAPPY
  {  78,  92,  30, 0.00,  0.00, 0.72,   10,   58,   0,    0.00, 0.00, 0.00,  0,    0,   0,   1 },  // EXCITED
  {  80,  84,  26, 0.00,  0.00, 0.00,   18,   54,   0,    0.00, 0.00, 0.00,  0,    0,   1,   0 },  // LOVE
  {  74,  96,  28, 0.00,  0.00, 0.00,   -2,   24,   0,    0.30, 0.00, 0.12, 14,    9,   0,   0 },  // CURIOUS
  {  72,  90,  26, 0.16,  0.00, 0.00,    0,   30,   0,    0.00, 0.14, 0.00, 18,   -9,   0,   0 },  // THINKING
  {  84, 110,  42, 0.00,  0.00, 0.00,    0,   30,   1,    0.00, 0.00, 0.00,  0,    0,   0,   0 },  // SURPRISED
  {  70,  88,  24, 0.22, -0.30, 0.00,  -14,   44,   0,    0.00, 0.00, 0.00,  0,    0,   0,   0 },  // SAD
  {  74,  84,  22, 0.24,  0.44, 0.00,  -10,   40,   0,    0.00, 0.00, 0.00,  0,    0,   0,   0 },  // ANGRY
  {  78,  90,  26, 0.62, -0.06, 0.00,    2,   26,   0,    0.00, 0.00, 0.00,  0,    0,   0,   0 },  // SLEEPY
};

const char* moodName(Mood m) {
  static const char* n[] = {"neutral", "happy",     "excited", "love",  "curious",
                            "thinking", "surprised", "sad",     "angry", "sleepy"};
  return m < MOOD_COUNT ? n[m] : "?";
}

static float frand(float lo, float hi) { return lo + (hi - lo) * (random(10001) / 10000.0f); }

static void fillEllipse(ST7305& g, int cx, int cy, int rx, int ry, uint16_t c) {
  if (rx <= 0 || ry <= 0) return;
  for (int dy = -ry; dy <= ry; dy++) {
    float f = 1.0f - (float)(dy * dy) / (ry * ry);
    int dx = lroundf(rx * sqrtf(f > 0 ? f : 0));
    g.drawFastHLine(cx - dx, cy + dy, 2 * dx + 1, c);
  }
}

// Heart centred on (cx, cy), about 4r wide and 3.3r tall
static void fillHeart(ST7305& g, float cx, float cy, float r, uint16_t c) {
  if (r < 1.5f) return;
  g.fillCircle(lroundf(cx - r), lroundf(cy - r * 0.6f), lroundf(r), c);
  g.fillCircle(lroundf(cx + r), lroundf(cy - r * 0.6f), lroundf(r), c);
  g.fillTriangle(lroundf(cx - 2 * r + 0.5f), lroundf(cy - r * 0.3f), lroundf(cx + 2 * r - 0.5f),
                 lroundf(cy - r * 0.3f), lroundf(cx), lroundf(cy + r * 1.9f), c);
}

// 0 = open, 1 = shut: close fast, hold briefly, open a little slower.
static float blinkClose(uint32_t bt, uint32_t dur) {
  if (bt >= dur) return 0;
  float p = (float)bt / dur;
  if (p < 0.4f) return p / 0.4f;
  if (p < 0.5f) return 1;
  return 1 - (p - 0.5f) / 0.5f;
}

void Face::begin(uint32_t now) {
  cur_ = tgt_ = EXPR[mood_];
  lastUpdate_ = lastPoke_ = now;
  nextBlink_ = now + 1500;
  nextGlance_ = now + 800;
  nextIdleEmote_ = now + random(20000, 40000);
}

void Face::applyMood(Mood m, uint32_t now) {
  mood_ = m;
  tgt_ = EXPR[m];
  if (m != SURPRISED) blinkStart_ = now;  // blink through the change; surprise is instant
  nextGlance_ = now;                      // new mood, new look
}

void Face::tempMood(Mood m, uint32_t now, uint32_t ms) {
  if (!tempUntil_) prevMood_ = mood_;  // keep the original mood across back-to-back temporary ones
  applyMood(m, now);
  tempUntil_ = now + ms;
}

void Face::setMood(Mood m, uint32_t now) {
  autoSlept_ = false;
  tempUntil_ = 0;
  lastPoke_ = now;
  applyMood(m, now);
}

bool Face::poke(uint32_t now) {
  lastPoke_ = now;
  if (!autoSlept_) return false;
  autoSlept_ = false;
  tempUntil_ = 0;
  tempMood(SURPRISED, now, 1500);  // startled awake, then back to the mood it had before dozing
  return true;
}

void Face::startle(uint32_t now) {
  lastPoke_ = now;
  if (autoSlept_) { poke(now); return; }
  tempMood(SURPRISED, now, 1200);
}

void Face::update(uint32_t now) {
  float dt = (float)(now - lastUpdate_);
  if (dt > 200) dt = 200;
  lastUpdate_ = now;

  // Idle timers
  if (!autoSlept_ && mood_ != SLEEPY && now - lastPoke_ > SLEEP_AFTER_MS) {
    if (tempUntil_) { mood_ = prevMood_; tempUntil_ = 0; }
    prevMood_ = mood_;
    autoSlept_ = true;
    applyMood(SLEEPY, now);
  }
  if (tempUntil_ && (int32_t)(now - tempUntil_) >= 0) {
    tempUntil_ = 0;
    applyMood(prevMood_, now);
  }
  // Left alone and neutral, it sometimes wonders about something for a few seconds
  if (mood_ == NEUTRAL && !tempUntil_ && !autoSlept_ && (int32_t)(now - nextIdleEmote_) >= 0) {
    static const Mood idle[] = {CURIOUS, THINKING, THINKING, HAPPY};
    tempMood(idle[random(4)], now, random(3000, 5500));
    nextIdleEmote_ = now + random(25000, 60000);
  }

  // Ease the expression toward the mood's shape (~0.3 s to settle)
  float k = 1.0f - expf(-dt / 110.0f);
  float* c = &cur_.eyeW;
  const float* t = &tgt_.eyeW;
  for (size_t i = 0; i < sizeof(Expr) / sizeof(float); i++) c[i] += (t[i] - c[i]) * k;

  // Listening: eyes open a little wider and bounce with the sound; counts as company
  float kl = 1.0f - expf(-dt / (listening_ ? 250.0f : 600.0f));
  listen_ += ((listening_ && mood_ != SLEEPY ? 1.0f : 0.0f) - listen_) * kl;
  if (listening_) lastPoke_ = now;

  mouth_ += (talk_ - mouth_) * (1.0f - expf(-dt / (talk_ > mouth_ ? 35.0f : 80.0f)));

  // Blinks (slower and rarer when sleepy; sometimes a double blink)
  bool sleepy = mood_ == SLEEPY;
  if ((int32_t)(now - nextBlink_) >= 0) {
    blinkStart_ = now;
    doubleBlink_ = !sleepy && random(5) == 0;
    nextBlink_ = now + (sleepy ? random(4000, 9000) : random(2200, 5500));
  }
  blinkDur_ = sleepy ? 420 : 200;
  uint32_t bt = now - blinkStart_;
  float shut = blinkClose(bt, blinkDur_);
  if (doubleBlink_ && bt >= blinkDur_ + 60) {
    shut = blinkClose(bt - blinkDur_ - 60, blinkDur_);
    if (bt >= 2 * blinkDur_ + 60) doubleBlink_ = false;
  }
  open_ = 1.0f - 0.95f * shut;

  // Gaze: quick saccades to random spots; some moods have a habit
  if ((int32_t)(now - nextGlance_) >= 0) {
    switch (mood_) {
      case THINKING:  // looks up and to the side, eyes drifting a little
        tLookX_ = 0.75f + frand(-0.15f, 0.15f); tLookY_ = -0.55f + frand(0, 0.15f);
        nextGlance_ = now + random(1200, 2600);
        break;
      case CURIOUS:   // peers at things off to the sides
        tLookX_ = random(2) ? frand(0.5f, 1) : frand(-1, -0.5f); tLookY_ = frand(-0.3f, 0.4f);
        nextGlance_ = now + random(900, 2200);
        break;
      case LOVE:      // gazes at you
        tLookX_ = frand(-0.2f, 0.2f); tLookY_ = frand(-0.2f, 0.1f);
        nextGlance_ = now + random(2000, 4000);
        break;
      default: {
        float range = sleepy ? 0.3f : 1.0f;
        if (random(3) == 0) tLookX_ = tLookY_ = 0;
        else { tLookX_ = frand(-1, 1) * range; tLookY_ = frand(-0.7f, 0.7f) * range; }
        nextGlance_ = now + (sleepy ? random(3000, 7000) : random(1000, 3800));
      }
    }
  }
  float kg = 1.0f - expf(-dt / 55.0f);
  lookX_ += (tLookX_ - lookX_) * kg;
  lookY_ += (tLookY_ - lookY_) * kg;
}

void Face::drawEye(ST7305& g, float cx, float cy, float w, float h, bool left) {
  const Expr& e = cur_;

  if (e.heart > 0.5f) {  // heart eyes, beating
    float beat = sinf(millis() * 6.2832f / 900.0f);
    float r = w * 0.27f * (1 + 0.08f * beat * beat * beat * beat) * fmaxf(0.3f, open_);
    fillHeart(g, cx, cy - r * 0.2f, r, INK);
    g.fillCircle(lroundf(cx + r * 1.0f), lroundf(cy - r * 0.9f), max(2, (int)(r * 0.28f)), PAPER);
    return;
  }

  float hh = fmaxf(4.0f, h * open_);
  int W = lroundf(w), H = lroundf(hh);
  int x0 = lroundf(cx - w / 2), y0 = lroundf(cy - hh / 2);
  int r = min((int)lroundf(e.radius * L_.scale * fminf(1.0f, hh / h + 0.2f)), min(W, H) / 2);
  g.fillRoundRect(x0, y0, W, H, r, INK);

  // Upper lid line (sloped); inner corner faces the screen centre
  float lidAmt = e.topLid + (left ? e.lidL : e.lidR);
  bool lid = lidAmt > 0.01f || fabsf(e.tilt) > 0.01f;
  float lidY = y0 + lidAmt * H, tiltPx = e.tilt * H * 0.5f;
  float yIn = lidY + tiltPx, yOut = lidY - tiltPx;
  int xl = x0 - 2, xr = x0 + W + 2;
  float yl = left ? yOut : yIn, yr = left ? yIn : yOut;

  // Catch-light, same side on both eyes (one light source), kept below the lid
  if (H > 50 * L_.scale) {
    int sr = max(4, W / 9);
    float sx = x0 + W * 0.70f, sy = y0 + H * 0.24f;
    float slope = (yr - yl) / (xr - xl);
    if (lid) sy = fmaxf(sy, yl + slope * (sx - xl) + sr * (1 + fabsf(slope)) + 4);
    if (sy + sr + 6 < y0 + H - e.cheek * H) g.fillCircle(lroundf(sx), lroundf(sy), sr, PAPER);
  }

  // Upper lid: erase everything above the line
  if (lid) {
    int top = y0 - 4 - (int)fabsf(tiltPx);
    g.fillTriangle(xl, top, xr, top, xr, lroundf(yr), PAPER);
    g.fillTriangle(xl, top, xr, lroundf(yr), xl, lroundf(yl), PAPER);
  }

  // Cheek: a big circle pushing up from below gives curved "smiling" eyes
  if (e.cheek > 0.01f) {
    float R = W * 0.85f;
    float ccy = y0 + H - e.cheek * H + R;
    g.fillCircle(lroundf(cx), lroundf(ccy), lroundf(R), PAPER);
  }
}

void Face::drawMouth(ST7305& g, float cx, float cy) {
  const Expr& e = cur_;
  const float M = L_.scale * L_.mouthScale;
  cx += e.mouthX * M;

  if (mouth_ > 0.08f) {  // speaking: opens and closes with the voice
    fillEllipse(g, cx, cy, lroundf((15 + 7 * mouth_) * M), lroundf((3 + 13 * mouth_) * M), INK);
    return;
  }
  if (e.mouthOpen > 0.3f) {  // round "O"
    float s = e.mouthOpen;
    int rx = lroundf(e.mouthW * 0.5f * s * M), ry = lroundf(19 * s * M);
    int ring = max(3, (int)lroundf(7 * M));
    fillEllipse(g, cx, cy, rx, ry, INK);
    if (rx > ring + 2 && ry > ring + 2) fillEllipse(g, cx, cy, rx - ring, ry - ring, PAPER);
    return;
  }
  if (e.grin > 0.3f) {  // open "D" smile: flat top, round bottom
    int rx = lroundf(e.mouthW * 0.5f * M), ry = lroundf(24 * e.grin * M);
    int top = lroundf(cy - ry * 0.35f);
    for (int dy = 0; dy <= ry; dy++) {
      float f = 1.0f - (float)(dy * dy) / (ry * ry);
      int dx = lroundf(rx * sqrtf(f > 0 ? f : 0));
      g.drawFastHLine(cx - dx, top + dy, 2 * dx + 1, INK);
    }
    return;
  }
  // Thick parabola: ends at -curve/2, middle at +curve/2; tilt lifts one end
  float w = e.mouthW * M, curve = e.mouthCurve * M, tilt = e.mouthTilt * M;
  int thick = max(2, (int)lroundf(3 * M));
  int n = max(8, (int)(w / 2));
  for (int i = 0; i <= n; i++) {
    float u = -1.0f + 2.0f * i / n;
    float x = cx + u * w * 0.5f;
    float y = cy + curve * (1 - u * u) - curve * 0.5f - u * tilt * 0.5f;
    g.fillCircle(lroundf(x), lroundf(y), thick, INK);
  }
}

// Small extras beside the face: z's, "?", thought dots, floating hearts, sparkles
void Face::drawDecor(ST7305& g, uint32_t now, float bob) {
  const float S = L_.scale;
  const float x = L_.zsX, y = L_.zsY + bob;
  g.setFont();
  g.setTextColor(INK);
  switch (mood_) {
    case SLEEPY:
      for (int i = 0; i < 3; i++) {
        float p = ((now + i * 1400) % 4200) / 4200.0f;  // each z drifts up and grows
        int big = S < 0.8f ? 1 : 2;
        g.setTextSize(big + (int)(p * (big + 1)));
        g.setCursor(x + (p * 36 + sinf(p * 6.28f) * 5) * S, y - p * 70 * S);
        g.print('z');
      }
      break;
    case CURIOUS: {
      int sz = S < 0.8f ? 3 : 4;
      g.setTextSize(sz);
      g.setCursor(x + 4 * S, y - 40 * S + sinf(now / 300.0f) * 3 * S);
      g.print('?');
    } break;
    case THINKING: {  // thought bubbles appear one by one, then start over
      int shown = (now / 450) % 5;
      const float bx[] = {0, 16, 38}, by[] = {10, -8, -32}, br[] = {3, 5, 8};
      for (int i = 0; i < 3 && i < shown; i++)
        g.fillCircle(lroundf(x + bx[i] * S), lroundf(y + by[i] * S), max(2, (int)lroundf(br[i] * S)), INK);
    } break;
    case LOVE:
      for (int i = 0; i < 2; i++) {  // little hearts float up
        float p = ((now + i * 1600) % 3200) / 3200.0f;
        fillHeart(g, x + (10 + sinf(p * 6.28f) * 6 + i * 22) * S, y - (p * 60 - 10) * S, (3 + p * 3) * S, INK);
      }
      break;
    case EXCITED:
      for (int side = -1; side <= 1; side += 2) {  // twinkling sparkles on both sides
        float sx = L_.cx + side * (x - L_.cx + 14 * S), sy = y - 24 * S;
        float tw = 0.5f + 0.5f * sinf(now / 160.0f + side);
        int a = lroundf((5 + 6 * tw) * S);
        g.drawFastHLine(lroundf(sx) - a, lroundf(sy), 2 * a + 1, INK);
        g.drawFastVLine(lroundf(sx), lroundf(sy) - a, 2 * a + 1, INK);
        g.drawFastHLine(lroundf(sx) - a, lroundf(sy) + 1, 2 * a + 1, INK);
        g.drawFastVLine(lroundf(sx) + 1, lroundf(sy) - a, 2 * a + 1, INK);
      }
      break;
    default: break;
  }
  g.setTextSize(1);
}

void Face::draw(ST7305& g, uint32_t now) {
  bool sleepy = mood_ == SLEEPY;
  float period = sleepy ? 6000.0f : mood_ == EXCITED ? 1600.0f : 4000.0f;
  const float S = L_.scale;
  float bob = sinf(now * 6.2832f / period) * (sleepy ? 4.0f : mood_ == EXCITED ? 3.5f : 2.5f) * S;

  float lx = lookX_ * LOOK_X * S, ly = lookY_ * LOOK_Y * S;
  float cy = L_.eyeY + bob + ly;
  float sL = 1 - lookX_ * 0.07f, sR = 1 + lookX_ * 0.07f;  // nearer eye a touch bigger
  sL *= 1 - cur_.eyeAsym; sR *= 1 + cur_.eyeAsym;
  float half = (L_.eyeGap / 2 + cur_.eyeW / 2) * S;
  float grow = 1 + listen_ * (0.06f + 0.14f * sound_);  // listening: wider, pulsing with the sound
  sL *= grow; sR *= grow;
  cy -= listen_ * sound_ * 6 * S;

  drawEye(g, L_.cx - half + lx, cy, cur_.eyeW * sL * S, cur_.eyeH * sL * S, true);
  drawEye(g, L_.cx + half + lx, cy, cur_.eyeW * sR * S, cur_.eyeH * sR * S, false);
  drawMouth(g, L_.cx + lx * 0.5f, L_.mouthY + bob + ly * 0.5f);
  drawDecor(g, now, bob);
}
