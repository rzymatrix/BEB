#include "face.h"
#include <math.h>

static const float LOOK_X = 28, LOOK_Y = 14;  // gaze travel in px at scale 1

static const Expr EXPR[MOOD_COUNT] = {
  //  eyeW  eyeH  rad  topLid  tilt  cheek  curve  mouthW  open
  {   72,   96,   26,  0.00,  0.00,  0.00,    6,    46,    0 },  // NEUTRAL
  {   76,   92,   28,  0.00,  0.00,  0.42,   20,    64,    0 },  // HAPPY
  {   78,   90,   26,  0.62, -0.06,  0.00,    2,    26,    0 },  // SLEEPY
  {   84,  110,   42,  0.00,  0.00,  0.00,    0,    30,    1 },  // SURPRISED
  {   70,   88,   24,  0.22, -0.30,  0.00,  -14,    44,    0 },  // SAD
};

const char* moodName(Mood m) {
  static const char* n[] = {"neutral", "happy", "sleepy", "surprised", "sad"};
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
}

void Face::applyMood(Mood m, uint32_t now) {
  mood_ = m;
  tgt_ = EXPR[m];
  if (m != SURPRISED) blinkStart_ = now;  // blink through the change; surprise is instant
}

void Face::setMood(Mood m, uint32_t now) {
  autoSlept_ = false;
  surpriseUntil_ = 0;
  lastPoke_ = now;
  applyMood(m, now);
}

bool Face::poke(uint32_t now) {
  lastPoke_ = now;
  if (!autoSlept_) return false;
  autoSlept_ = false;
  applyMood(SURPRISED, now);  // startled awake, then back to the earlier mood
  surpriseUntil_ = now + 1500;
  return true;
}

void Face::startle(uint32_t now) {
  lastPoke_ = now;
  if (autoSlept_) { poke(now); return; }
  if (!surpriseUntil_) prevMood_ = mood_;  // keep the original mood across repeated startles
  applyMood(SURPRISED, now);
  surpriseUntil_ = now + 1200;
}

void Face::update(uint32_t now) {
  float dt = (float)(now - lastUpdate_);
  if (dt > 200) dt = 200;
  lastUpdate_ = now;

  // Idle timers
  if (!autoSlept_ && mood_ != SLEEPY && now - lastPoke_ > SLEEP_AFTER_MS) {
    prevMood_ = mood_;
    autoSlept_ = true;
    applyMood(SLEEPY, now);
  }
  if (surpriseUntil_ && (int32_t)(now - surpriseUntil_) >= 0) {
    surpriseUntil_ = 0;
    applyMood(prevMood_, now);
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

  // Gaze: quick saccades to random spots, often back to centre
  if ((int32_t)(now - nextGlance_) >= 0) {
    float range = sleepy ? 0.3f : 1.0f;
    if (random(3) == 0) tLookX_ = tLookY_ = 0;
    else { tLookX_ = frand(-1, 1) * range; tLookY_ = frand(-0.7f, 0.7f) * range; }
    nextGlance_ = now + (sleepy ? random(3000, 7000) : random(1000, 3800));
  }
  float kg = 1.0f - expf(-dt / 55.0f);
  lookX_ += (tLookX_ - lookX_) * kg;
  lookY_ += (tLookY_ - lookY_) * kg;
}

void Face::drawEye(ST7305& g, float cx, float cy, float w, float h, bool left) {
  const Expr& e = cur_;
  float hh = fmaxf(4.0f, h * open_);
  int W = lroundf(w), H = lroundf(hh);
  int x0 = lroundf(cx - w / 2), y0 = lroundf(cy - hh / 2);
  int r = min((int)lroundf(e.radius * L_.scale * fminf(1.0f, hh / h + 0.2f)), min(W, H) / 2);
  g.fillRoundRect(x0, y0, W, H, r, INK);

  // Upper lid line (sloped); inner corner faces the screen centre
  bool lid = e.topLid > 0.01f || fabsf(e.tilt) > 0.01f;
  float lidY = y0 + e.topLid * H, tiltPx = e.tilt * H * 0.5f;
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
  if (e.mouthOpen > 0.3f) {  // round "O"
    float s = e.mouthOpen;
    int rx = lroundf(e.mouthW * 0.5f * s * L_.scale), ry = lroundf(19 * s * L_.scale);
    int ring = max(3, (int)lroundf(7 * L_.scale));
    fillEllipse(g, cx, cy, rx, ry, INK);
    if (rx > ring + 2 && ry > ring + 2) fillEllipse(g, cx, cy, rx - ring, ry - ring, PAPER);
    return;
  }
  // Thick parabola: ends at -curve/2, middle at +curve/2
  float w = e.mouthW * L_.scale, curve = e.mouthCurve * L_.scale;
  int thick = max(2, (int)lroundf(3 * L_.scale));
  int n = max(8, (int)(w / 2));
  for (int i = 0; i <= n; i++) {
    float u = -1.0f + 2.0f * i / n;
    float x = cx + u * w * 0.5f;
    float y = cy + curve * (1 - u * u) - curve * 0.5f;
    g.fillCircle(lroundf(x), lroundf(y), thick, INK);
  }
}

void Face::drawZs(ST7305& g, uint32_t now, int x, int y) {
  g.setFont();
  g.setTextColor(INK);
  for (int i = 0; i < 3; i++) {
    float p = ((now + i * 1400) % 4200) / 4200.0f;  // each z drifts up and grows
    int big = L_.scale < 0.8f ? 1 : 2;  // smaller z's on a small face
    g.setTextSize(big + (int)(p * (big + 1)));
    g.setCursor(x + (p * 36 + sinf(p * 6.28f) * 5) * L_.scale, y - p * 70 * L_.scale);
    g.print('z');
  }
  g.setTextSize(1);
}

void Face::draw(ST7305& g, uint32_t now) {
  bool sleepy = mood_ == SLEEPY;
  float period = sleepy ? 6000.0f : 4000.0f;
  const float S = L_.scale;
  float bob = sinf(now * 6.2832f / period) * (sleepy ? 4.0f : 2.5f) * S;  // breathing

  float lx = lookX_ * LOOK_X * S, ly = lookY_ * LOOK_Y * S;
  float cy = L_.eyeY + bob + ly;
  float sL = 1 - lookX_ * 0.07f, sR = 1 + lookX_ * 0.07f;  // nearer eye a touch bigger
  float half = (L_.eyeGap / 2 + cur_.eyeW / 2) * S;
  float grow = 1 + listen_ * (0.06f + 0.14f * sound_);  // listening: wider, pulsing with the sound
  sL *= grow; sR *= grow;
  cy -= listen_ * sound_ * 6 * S;

  drawEye(g, L_.cx - half + lx, cy, cur_.eyeW * sL * S, cur_.eyeH * sL * S, true);
  drawEye(g, L_.cx + half + lx, cy, cur_.eyeW * sR * S, cur_.eyeH * sR * S, false);
  drawMouth(g, L_.cx + lx * 0.5f, L_.mouthY + bob + ly * 0.5f);
  if (sleepy) drawZs(g, now, L_.zsX, L_.zsY + bob);
}
