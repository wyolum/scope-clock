// A tesseract (a cube in four dimensions) turning in 4D, seen in perspective twice: 4D to 3D to the screen.
// Four edges meet at every corner, an even number, so all 32 edges make one closed line with no jumps.
#pragma once
#include "trace.h"

// Corners in drawing order. The four bits of a corner's number say which side it is on, along each axis.
const uint8_t TESSERACT_WALK[33] = {0, 1, 5, 4, 6, 7, 5, 13, 12, 14, 15, 13, 9, 8, 10, 11, 9,
                                    1, 3, 7, 15, 11, 3, 2, 6, 14, 10, 2, 0, 4, 12, 8, 0};

class Tesseract {
 public:
  // turn: 0 to 1 is one turn
  void view(float turn, uint32_t *out) {
    Pt p[16];
    for (int v = 0; v < 16; v++) {
      float q[4];
      for (int b = 0; b < 4; b++) q[b] = v >> b & 1 ? 1 : -1;
      rotate(q[0], q[3], TAU * turn);
      rotate(q[1], q[2], 0.45f);
      rotate(q[0], q[2], TAU * turn + 0.35f);
      rotate(q[1], q[2], 0.35f);
      float s = 1 / (3.2f - q[3]);
      float t = s / (3.5f - q[2] * s) / SIZE;
      p[v] = {q[0] * t, q[1] * t};
    }
    float total = 0;
    for (int i = 0; i < 32; i++) total += gap(p[TESSERACT_WALK[i]], p[TESSERACT_WALK[i + 1]]);
    Tracer t(p[0], total / SHORT_SAMPLES, out);
    for (int i = 0; i < 32; i++) t.line(p[TESSERACT_WALK[i]], p[TESSERACT_WALK[i + 1]]);
    t.finish(p[0]);
  }

 private:
  static constexpr float SIZE = 0.23329f;              // the farthest any corner gets in a turn, so it just fits
  static float gap(Pt a, Pt b) { return hypotf(a.x - b.x, a.y - b.y); }
  static void rotate(float &a, float &b, float angle) {
    float c = cosf(angle), s = sinf(angle), a0 = a;
    a = a0 * c - b * s;
    b = a0 * s + b * c;
  }
};
