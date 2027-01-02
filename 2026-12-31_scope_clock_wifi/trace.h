// Draws the moving pictures: one closed path, drawn at an even speed. The globe and the tesseract use it.
// The scope shows 24 ms at a time. A picture takes just under half of that, so however a
// new picture falls in the window, one whole picture is always in it and nothing blinks.
#pragma once
#include "face.h"

const int SHORT_SAMPLES = 3500;      // 11.9 ms, 84 times a second
const float SHORT_RIM = 205;         // counts, 1.32 V; leaves room for the lead below
const float LEAD = 19.3f;            // samples: 3 x 220 ohm x 100 nF x 293 kHz, the delay of the two RC stages
const float LEAD2 = 41.6f;           // samples squared: (220 ohm x 100 nF x 293 kHz)^2

// The chip has a square root instruction; hypotf is many times slower.
inline float distance(Pt a, Pt b) { float x = a.x - b.x, y = a.y - b.y; return sqrtf(x * x + y * y); }

// Undoes the filters: sends p + LEAD p' + LEAD2 p'', so that what comes out of them is p.
// That takes the sample after, so it runs one behind. Clipped to what the PWM can do.
class Tracer {
 public:
  Tracer(Pt start, float step, uint32_t *out) : was_(start), now_(start), step_(step), out_(out) {}

  void emit(Pt p) {
    if (seen_ && k_ < SHORT_SAMPLES) {
      float x = now_.x + LEAD * (p.x - was_.x) * 0.5f + LEAD2 * (p.x - 2 * now_.x + was_.x);
      float y = now_.y + LEAD * (p.y - was_.y) * 0.5f + LEAD2 * (p.y - 2 * now_.y + was_.y);
      out_[k_++] = level(y) << 16 | level(x);
      was_ = now_;
    }
    seen_ = true;
    now_ = p;
  }
  void line(Pt a, Pt b) {
    float l = distance(a, b);
    if (d_ < l) {
      float ux = (b.x - a.x) / l, uy = (b.y - a.y) / l;
      for (; d_ < l; d_ += step_) emit({a.x + ux * d_, a.y + uy * d_});
    }
    d_ -= l;
  }
  void finish(Pt start) { while (k_ < SHORT_SAMPLES) emit(start); }   // rounding leaves a few

 private:
  Pt was_, now_;
  float step_, d_ = 0;                 // d_: distance already owed to the next sample
  uint32_t *out_;
  int k_ = 0;
  bool seen_ = false;

  static uint32_t level(float v) { return (uint32_t)(fminf(fmaxf(MID + SHORT_RIM * v, 1), PWM_COUNTS - 2) + 0.5f); }
};
