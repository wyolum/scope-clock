// A turning Earth, drawn as one path for an XY scope. Shared by the Pico program
// and the simulation, so what is simulated is what runs. A picture is SHORT_SAMPLES long.
//
// The beam can't be switched off, so it hides its travel: a coast that runs off the
// edge of the disk starts and ends on the edge, and the beam gets from one coast to
// the next by going over the edge or a grid line again (the grid was Justin's idea).
// Land with no line through it would need a hop; sim/make_coast.py leaves such land out.
#pragma once
#include <math.h>
#include <stdint.h>
#include <string.h>
#include "coast.h"
#include "trace.h"

const int SETTLE = 73;               // 250 us at each end of a hop, for the filters to catch up

const float VIEW_LAT = 15 * TAU / 360; // we look from above 15 degrees north

class Globe {
 public:
  Globe() {
    for (int i = 0; i < COAST_POINTS; i++) {
      float a = COAST[i][0] * TAU / 36000, b = COAST[i][1] * TAU / 36000;
      p_[i][0] = cosf(b) * cosf(a); p_[i][1] = cosf(b) * sinf(a); p_[i][2] = sinf(b);
    }
  }

  // lon = longitude facing us, in radians. Seen from above VIEW_LAT.
  void view(float lon, uint32_t *out) {
    np_ = ns_ = nl_ = n_ = hops_ = 0;
    const float c = cosf(lon), s = sinf(lon), ct = cosf(VIEW_LAT), st = sinf(VIEW_LAT);
    for (int r = 0, i = 0; r < COAST_RUNS; i += COAST_LEN[r++]) {
      const int n = COAST_LEN[r] - 1;                  // the last point repeats the first
      int hid = -1;
      for (int k = 0; k < n; k++) {
        const float *q = p_[i + k];
        float x = q[0] * c + q[1] * s;
        q_[k] = {q[1] * c - q[0] * s, q[2] * ct - x * st};
        d_[k] = x * ct + q[2] * st;
        if (d_[k] <= 0) hid = k;
      }
      if (hid < 0) {                                   // wholly in view
        int first = np_;
        for (int k = 0; k <= n; k++) put(q_[k % n]);
        if (nl_ < MAX_ST) loop_[nl_++] = {first, n + 1}; else full_ = true;
        continue;
      }
      int first = -1;
      for (int k = 0; k < n; k++) {                    // start out of sight, so every piece begins and ends on the edge
        int a = (hid + k) % n, b = (a + 1) % n;
        if ((d_[a] > 0) != (d_[b] > 0)) {
          float u = d_[a] / (d_[a] - d_[b]);
          Pt e = {q_[a].x + u * (q_[b].x - q_[a].x), q_[a].y + u * (q_[b].y - q_[a].y)};
          float l = sqrtf(e.x * e.x + e.y * e.y); e.x /= l; e.y /= l;
          if (d_[b] > 0) { first = np_; put(e); }
          else { put(e); stroke(first); }
        }
        if (d_[b] > 0) put(q_[b]);
      }
    }
    walk();
    islands();
    render(out);
  }

  // False if a picture ever had more pieces than fit, so part of it is missing.
  bool complete() const { return !full_; }
  int hops() const { return hops_; }                   // pairs, out and back

 private:
  static const int MAX_PT = COAST_POINTS + 200, MAX_ST = 64, MAX_PATH = COAST_POINTS + 900, MAX_E = 4 * MAX_ST + 1;
  struct Piece { int a, n; };
  struct Step { Pt p; bool hop; };
  float p_[COAST_POINTS][3], d_[COAST_POINTS];
  Pt q_[COAST_POINTS], pt_[MAX_PT];
  Piece st_[MAX_ST], loop_[MAX_ST];
  Step path_[MAX_PATH];
  float ang[2 * MAX_ST];                               // for walk(), kept off the small stack
  int id[2 * MAX_ST], where[2 * MAX_ST], left[2 * MAX_ST], sv[MAX_E], se[MAX_E], tour[MAX_E];
  bool used[MAX_ST];
  int np_ = 0, ns_ = 0, nl_ = 0, n_ = 0, hops_ = 0;
  bool full_ = false;

  static float gap(Pt a, Pt b) { float x = a.x - b.x, y = a.y - b.y; return sqrtf(x * x + y * y); }
  void put(Pt a) { if (np_ < MAX_PT) pt_[np_++] = a; else full_ = true; }
  void go(Pt p) { if (n_ < MAX_PATH) path_[n_++] = {p, false}; else full_ = true; }
  void stroke(int a) {
    float len = 0;
    for (int i = a + 1; i < np_; i++) len += gap(pt_[i], pt_[i - 1]);
    if (len < 0.05f) { np_ = a; return; }              // a sliver on the edge
    if (ns_ >= MAX_ST) { full_ = true; return; }
    st_[ns_++] = {a, np_ - a};
  }
  void arc(float a, float turn) {                      // along the edge, 2 degrees at a time
    int m = 1 + (int)(fabsf(turn) / 0.035f);
    for (int j = 1; j <= m; j++) go({cosf(a + turn * j / m), sinf(a + turn * j / m)});
  }

  // One closed walk over the edge and every coast that meets it. The coast ends cut
  // the edge into arcs. Going over every other arc twice makes the walk possible.
  void walk() {
    if (!ns_) { go({1, 0}); arc(0, TAU); return; }
    const int V = 2 * ns_;
    // end id: 2 * stroke + (0 start, 1 end)
    for (int e = 0; e < V; e++) {
      const Piece &s = st_[e / 2]; Pt p = pt_[e % 2 ? s.a + s.n - 1 : s.a];
      float a = atan2f(p.y, p.x); int j = e;
      for (; j && ang[j - 1] > a; j--) { ang[j] = ang[j - 1]; id[j] = id[j - 1]; }
      ang[j] = a; id[j] = e;
    }
    for (int v = 0; v < V; v++) where[id[v]] = v;
    auto span = [&](int v) { return v < V - 1 ? ang[v + 1] - ang[v] : ang[0] + TAU - ang[v]; };
    float odd = 0;
    memset(used, 0, sizeof used);
    for (int v = 1; v < V; v += 2) odd += span(v);
    for (int v = 0; v < V; v++) left[v] = (v % 2 == 1) == (odd < TAU / 2) ? 2 : 1;   // times to go over arc v
    // Hierholzer: walk until stuck, back up to any vertex with something left.
    // Edge codes: 2 * v (+1 backward) for arc v, EDGE + end id for the coast leaving that end.
    const int EDGE = 1000;
    int sp = 0, nt = 0;
    sv[sp] = 0; se[sp++] = -1;
    while (sp) {
      int v = sv[sp - 1], e = id[v], pre = (v + V - 1) % V;
      if (!used[e / 2]) { used[e / 2] = true; sv[sp] = where[e ^ 1]; se[sp++] = EDGE + e; }
      else if (left[v]) { left[v]--; sv[sp] = (v + 1) % V; se[sp++] = 2 * v; }
      else if (left[pre]) { left[pre]--; sv[sp] = pre; se[sp++] = 2 * pre + 1; }
      else tour[nt++] = se[--sp];
    }
    go({cosf(ang[0]), sinf(ang[0])});
    for (int i = nt - 2; i >= 0; i--) {                // tour is last edge first, and ends with the -1 start
      int t = tour[i];
      if (t >= EDGE) {
        const Piece &s = st_[(t - EDGE) / 2]; bool back = (t - EDGE) % 2;
        for (int j = 1; j < s.n; j++) go(pt_[back ? s.a + s.n - 1 - j : s.a + j]);
      } else if (t % 2) arc(ang[t / 2] + span(t / 2), -span(t / 2));
      else arc(ang[t / 2], span(t / 2));
    }
  }

  // Land wholly in view: leave the walk at the nearest point, go round, come back.
  void islands() {
    struct Join { int at, from, l; float gap2; };
    static Join j_[MAX_ST];
    for (int l = 0; l < nl_; l++) {
      Join b = {0, 0, l, 1e9f};
      for (int j = 0; j < loop_[l].n - 1 && b.gap2 > 0.0008f; j++) {     // close enough: 0.028 is under 6 counts
        const Pt q = pt_[loop_[l].a + j];
        for (int i = 0; i < n_; i++) {
          float x = path_[i].p.x - q.x, y = path_[i].p.y - q.y, g = x * x + y * y;
          if (g < b.gap2) { b.gap2 = g; b.at = i; b.from = j; }
        }
      }
      int k = l;                                       // last place on the walk first, so the others don't move
      for (; k && j_[k - 1].at < b.at; k--) j_[k] = j_[k - 1];
      j_[k] = b;
    }
    for (int k = 0; k < nl_; k++) {
      const Join b = j_[k]; const Piece s = loop_[b.l]; const int i = b.at;
      const bool hop = b.gap2 > 0.05f * 0.05f;         // a smaller gap is simply drawn
      hops_ += hop;
      if (n_ + s.n + 1 > MAX_PATH) { full_ = true; return; }
      memmove(path_ + i + s.n + 2, path_ + i + 1, (n_ - i - 1) * sizeof path_[0]);
      for (int j = 0; j < s.n; j++) path_[i + 1 + j] = {pt_[s.a + (b.from + j) % (s.n - 1)], hop && j == 0};
      path_[i + 1 + s.n] = {path_[i].p, hop};
      n_ += s.n + 1;
    }
  }

  void render(uint32_t *out) {
    // The path is closed, so start every picture at the same place, the left of the edge.
    // Otherwise the beam jumps between pictures, and the line right after that comes out slanted.
    const int m = n_ - 1;
    int off = 0;
    float near = 1e9f, total = 0;
    for (int i = 0; i < m; i++) {
      float x = path_[i].p.x + 1, y = path_[i].p.y, g = x * x + y * y;
      if (g < near) { near = g; off = i; }
      if (!path_[i + 1].hop) total += gap(path_[i].p, path_[i + 1].p);
    }
    const Pt start = path_[off].p;
    Tracer t(start, total / (SHORT_SAMPLES - 4 * SETTLE * hops_), out);
    for (int e = 0; e < m; e++) {
      const int i = (off + e) % m + 1;
      const Pt a = path_[i - 1].p, b = path_[i].p;
      if (!path_[i].hop) { t.line(a, b); continue; }
      for (int j = 0; j < SETTLE; j++) t.emit(a);
      for (int j = 0; j < SETTLE; j++) t.emit(b);
    }
    t.finish(start);
  }
};
