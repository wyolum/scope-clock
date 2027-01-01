// The clock face, drawn as one path for an XY scope. Shared by the Pico program
// and the Mac simulation (sim/), so what is simulated is what runs.
//
// A frame is FRAME_SAMPLES pairs of PWM levels, one pair per PWM period.
// Low half of each word = X (PWM channel A), high half = Y (channel B).
#pragma once
#include <math.h>
#include <stdint.h>

const int PWM_COUNTS = 512;          // 150 MHz / 512 = 293 kHz, 6.4 mV per step
const int FRAME_SAMPLES = 5860;      // 20.0 ms, 50 frames a second
const float MID = PWM_COUNTS / 2.0f; // 1.65 V, the middle of the face
const float RIM = 217;               // counts, 1.40 V

const float TAU = 6.2831853f;

struct Pt { float x, y; };

// Radius r (1 = rim) at a clock angle in turns: 0 = 12 o'clock, 0.25 = 3 o'clock.
inline Pt polar(float r, float turn) {
  return {r * sinf(TAU * turn), r * cosf(TAU * turn)};
}

class Face {
 public:
  // Seconds since midnight, in [0, 86400).
  void clock(uint32_t s, uint32_t *out) {
    float sec = (s % 60) / 60.0f, min = (s % 3600) / 3600.0f, hour = (s % 43200) / 43200.0f;
    n_ = 0;
    // The rim starts and ends at the second hand, so the only jumps in the whole
    // picture are the two short hops between the rim and the second hand's tip.
    rim(sec, true);
    dwell();
    jump(polar(SECOND, sec));
    dwell();
    line({0, 0});
    hand(hour, 0.50f, 0.050f);
    hand(min, 0.78f, 0.030f);
    line(polar(SECOND, sec));
    dwell();
    render(out);
  }

  // Time never set: no hands, a big X instead. One unbroken line, no jumps.
  void not_set(uint32_t *out) {
    n_ = 0;
    rim(0.125f, false);
    line(polar(1, 0.625f));
    arc(0.625f, 0.375f);
    line(polar(1, 0.875f));
    arc(0.875f, 1.125f);
    render(out);
  }

  // False if a drawing ever had more pieces than fit, so part of it is missing.
  bool complete() const { return !full_; }

 private:
  static constexpr float SECOND = 0.90f;
  static constexpr float DWELL = 0.06f;   // pause at sharp corners, as path length, for the filter to catch up
  struct Seg { Pt a, b; float t0, t1, cost; bool is_arc; };
  static const int MAX_SEG = 128;
  Seg seg_[MAX_SEG];
  int n_ = 0;
  bool full_ = false;
  Pt at_ = {0, 1};

  void add(const Seg &s) {
    if (n_ < MAX_SEG) seg_[n_++] = s;
    else full_ = true;
    at_ = s.b;
  }
  void line(Pt b) { add({at_, b, 0, 0, hypotf(b.x - at_.x, b.y - at_.y), false}); }
  void arc(float t0, float t1) { add({at_, polar(1, t1), t0, t1, TAU * fabsf(t1 - t0), true}); }
  void dwell() { add({at_, at_, 0, 0, DWELL, false}); }
  void jump(Pt b) { at_ = b; }            // takes no time; the next piece starts there

  // Once around clockwise from t0, going in and out along each hour tick on the way.
  void rim(float t0, bool ticks) {
    at_ = polar(1, t0);
    float t = t0;
    if (ticks) {
      int first = (int)floorf(t0 * 12 + 1e-3f) + 1;
      for (int k = first; k < first + 12; k++) {
        float tk = k / 12.0f;
        arc(t, tk);
        dwell();
        line(polar(k % 3 ? 0.90f : 0.82f, tk));
        dwell();
        line(polar(1, tk));
        dwell();
        t = tk;
      }
    }
    if (t0 + 1 > t) arc(t, t0 + 1);
  }

  // A thin kite from the center: out one side, back the other.
  void hand(float turn, float len, float width) {
    Pt tip = polar(len, turn), side = polar(width, turn + 0.25f), mid = polar(len * 0.35f, turn);
    line({mid.x + side.x, mid.y + side.y});
    line(tip);
    dwell();
    line({mid.x - side.x, mid.y - side.y});
    line({0, 0});
  }

  // Walk the path at a constant speed.
  void render(uint32_t *out) {
    float total = 0;
    for (int i = 0; i < n_; i++) total += seg_[i].cost;
    int i = 0;
    float before = 0;
    for (int k = 0; k < FRAME_SAMPLES; k++) {
      float d = total * k / FRAME_SAMPLES;
      while (i < n_ - 1 && d >= before + seg_[i].cost) before += seg_[i++].cost;
      const Seg &s = seg_[i];
      float u = s.cost > 0 ? (d - before) / s.cost : 0;
      if (u > 1) u = 1;
      Pt p = s.is_arc ? polar(1, s.t0 + u * (s.t1 - s.t0))
                      : Pt{s.a.x + u * (s.b.x - s.a.x), s.a.y + u * (s.b.y - s.a.y)};
      uint32_t x = (uint32_t)lroundf(MID + RIM * p.x), y = (uint32_t)lroundf(MID + RIM * p.y);
      out[k] = y << 16 | x;
    }
  }
};
