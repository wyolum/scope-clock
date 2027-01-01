"""Draw every second of 12 hours' worth of sampled times and check each frame. Usage: python3 sim/check_all.py"""
import os, subprocess, tempfile
HERE = os.path.dirname(os.path.abspath(__file__))
src = r'''
#include <stdio.h>
#include "%s/../face.h"
static uint32_t out[FRAME_SAMPLES]; static Face f;
int main() { int bad = 0; double worst = 0; int n = 0, lo = 999, hi = 0;
  auto test = [&](int s) { if (s < 0) f.not_set(out); else f.clock(s, out); n++; int hops = 0;
    for (int i = 0; i < FRAME_SAMPLES; i++) { int j = (i + 1) %% FRAME_SAMPLES, x = out[i] & 0xffff, y = out[i] >> 16;
      double h = hypot(x - (int)(out[j] & 0xffff), y - (int)(out[j] >> 16)) / PWM_COUNTS * 3.3;
      if (h > .02) hops++; if (h > worst) worst = h; if (x < lo) lo = x; if (x > hi) hi = x; if (y < lo) lo = y; if (y > hi) hi = y; }
    if (!f.complete() || hops > 2 || (s < 0 && hops)) { if (bad++ < 5) printf("bad at %%d: %%d hops, complete %%d\n", s, hops, f.complete()); } };
  test(-1); for (int s = 0; s < 86400; s += 7) test(s); for (int s = 43140; s < 43261; s++) test(s);
  printf("%%d frames, %%d bad, biggest jump %%.3f V, levels %%d to %%d of %%d\n", n, bad, worst, lo, hi, PWM_COUNTS); return bad != 0; }
''' % HERE
with tempfile.TemporaryDirectory() as t:
    open(t + "/c.cpp", "w").write(src)
    subprocess.run(["clang++", "-std=c++17", "-O2", "-Wall", "-o", t + "/c", t + "/c.cpp"], check=True)
    raise SystemExit(subprocess.run([t + "/c"]).returncode)
