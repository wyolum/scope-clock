// Drawings sent as CSV files: kept in flash, and drawn from there.
//
// There are two places for a drawing. A new one is written to the place not in use, and its first
// page is written last. So a bad file, or a power cut half way, leaves the old drawing as it was.
#pragma once
#include <string.h>
#include "csv.h"
#include "trace.h"

const uint32_t SECTOR = 4096, SLOT_BYTES = 304 * SECTOR, LIST_SECTORS = 2;     // the list: where each picture starts
const uint32_t MAX_POINTS = 150000, MAX_PICTURES = 2000;
const float MAX_FPS = 80;

struct FlashPoint { uint32_t x, y; };                   // two floats; the lowest bit of x set means travel without drawing
static_assert((1 + LIST_SECTORS) * SECTOR + MAX_POINTS * sizeof(FlashPoint) <= SLOT_BYTES, "a full drawing must fit its place");
static_assert((MAX_PICTURES + 1) * 4 <= LIST_SECTORS * SECTOR, "the list must fit its sectors");

struct Header {
  uint32_t magic, serial, pictures, points;
  float fps, middle_x, middle_y, half;                  // on the scope: (stored - middle) / half
  uint32_t body_sum, sum;
};
const uint32_t DRAWING_MAGIC = 0x31565343;              // "CSV1"

inline uint32_t add_up(const void *p, uint32_t bytes, uint32_t h = 2166136261u) {
  const uint32_t *w = (const uint32_t *)p;
  for (uint32_t i = 0; i < bytes / 4; i++) h = (h ^ w[i]) * 16777619u;
  return h;
}

// Where one drawing sits in flash, ready to draw.
struct Drawing {
  const uint8_t *at = nullptr;
  const Header &head() const { return *(const Header *)at; }
  const uint32_t *first() const { return (const uint32_t *)(at + SECTOR); }
  const FlashPoint *points() const { return (const FlashPoint *)(at + (1 + LIST_SECTORS) * SECTOR); }

  bool good() const {
    const Header &h = head();
    if (h.magic != DRAWING_MAGIC || h.sum != add_up(&h, offsetof(Header, sum))) return false;
    if (h.pictures < 1 || h.pictures > MAX_PICTURES || h.points > MAX_POINTS || !(h.fps > 0 && h.fps <= MAX_FPS)) return false;
    if (first()[0] != 0 || first()[h.pictures] != h.points) return false;
    return h.body_sum == add_up(points(), h.points * sizeof(FlashPoint), add_up(first(), (h.pictures + 1) * 4));
  }

  // Which picture to show this long after the start.
  int picture(uint64_t us) const { return (uint64_t)(us * (double)head().fps / 1e6) % head().pictures; }

  // Draw picture i, then go back to its first point. Ends nearer than CLOSED are joined with a line.
  void view(int i, uint32_t *out) const {
    const float CLOSED = 0.02f;
    const int SETTLE = 73;                              // 250 us at each end of a travel move, for the filters to catch up
    const FlashPoint *p = points() + first()[i];
    const int n = first()[i + 1] - first()[i];
    const float mx = head().middle_x, my = head().middle_y, scale = 1 / head().half;
    auto at = [&](int k) { return Pt{(value(p[k].x & ~1u) - mx) * scale, (value(p[k].y) - my) * scale}; };
    const Pt start = at(0);
    const bool open = distance(at(n - 1), start) > CLOSED;
    auto hop = [&](int k) { return k < n ? p[k].x & 1 : open; };
    float total = 0;
    int hops = 0;
    Pt a = start;
    for (int k = 1; k <= n; k++) {
      Pt b = k < n ? at(k) : start;
      float l = distance(a, b);
      if (!hop(k)) total += l;
      else if (l > 0) hops++;
      a = b;
    }
    int settle = SETTLE;                                // many moves: shorter waits, never over half the picture
    if (hops && 2 * settle * hops > SHORT_SAMPLES / 2) settle = SHORT_SAMPLES / 4 / hops;
    Tracer t(start, total > 0 ? total / (SHORT_SAMPLES - 2 * settle * hops) : 1, out);
    a = start;
    for (int k = 1; k <= n; k++) {
      Pt b = k < n ? at(k) : start;
      if (!hop(k)) t.line(a, b);
      else if (distance(a, b) > 0) {
        for (int j = 0; j < settle; j++) t.emit(a);
        for (int j = 0; j < settle; j++) t.emit(b);
      }
      a = b;
    }
    t.finish(start);
  }

 private:
  static float value(uint32_t w) { float f; memcpy(&f, &w, 4); return f; }
};

// Erases one sector and writes it. at: from the start of the first place.
typedef void (*WriteSector)(uint32_t at, const uint8_t *data);

class Store final : public PointSink {
 public:
  // base: where the two places start, as memory.
  Store(const uint8_t *base, WriteSector write) : base_(base), write_(write) {}

  // At power-up: the newest good drawing, if there is one.
  Drawing find() {
    Drawing best;
    for (int s = 0; s < 2; s++) {
      Drawing d{base_ + s * SLOT_BYTES};
      if (d.good() && (!best.at || (int32_t)(d.head().serial - best.head().serial) > 0)) best = d;
    }
    return now_ = best;
  }

  void begin() {
    slot_ = now_.at == base_ ? 1 : 0;
    points_ = pictures_ = fill_ = 0;
    sector_ = 1 + LIST_SECTORS;
    started_ = false;
  }

  std::string point(double x, double y, bool draw, bool new_picture) override {
    if (new_picture) {
      if (pictures_ && points_ - first_[pictures_ - 1] < 2) return "starts a new picture, but the one before it has only 1 point. Each needs at least 2.";
      if (pictures_ == MAX_PICTURES) return "starts picture 2,001. The most the Pico can keep is 2,000.";
      first_[pictures_++] = points_;
    }
    if (points_ == MAX_POINTS) return "is point 150,001. The most the Pico can keep is 150,000.";
    if (!points_) { from_x_ = lo_x_ = hi_x_ = x; from_y_ = lo_y_ = hi_y_ = y; }
    lo_x_ = fmin(lo_x_, x); hi_x_ = fmax(hi_x_, x);
    lo_y_ = fmin(lo_y_, y); hi_y_ = fmax(hi_y_, y);
    float f[2] = {(float)(x - from_x_), (float)(y - from_y_)};      // from the first point, so map positions keep their detail
    FlashPoint p;
    memcpy(&p, f, sizeof p);
    p.x = (p.x & ~1u) | !draw;
    memcpy(buffer_ + fill_, &p, sizeof p);
    fill_ += sizeof p;
    points_++;
    if (fill_ == SECTOR) flush();
    return "";
  }

  // After a good file. Writes the rest, checks all of it, and switches to it. Empty, or what is wrong.
  std::string keep(float fps) {
    if (!(fps > 0 && fps <= MAX_FPS)) return "Pictures a second must be over 0, up to 80.";
    if (points_ - first_[pictures_ - 1] < 2) return "The last picture has only 1 point. Each needs at least 2.";
    double mx = (lo_x_ + hi_x_) / 2, my = (lo_y_ + hi_y_) / 2, half = fmax(hi_x_ - lo_x_, hi_y_ - lo_y_) / 2;
    if (half == 0) return "Every point is the same, so there is nothing to draw.";
    if (fmax(fmax(fabs(lo_x_), fabs(hi_x_)), fmax(fabs(lo_y_), fabs(hi_y_))) <= 1) { mx = my = 0; half = 1; }
    if (fill_) flush();
    first_[pictures_] = points_;
    for (uint32_t s = 0; s < LIST_SECTORS; s++) write_(slot_ * SLOT_BYTES + (1 + s) * SECTOR, (const uint8_t *)first_ + s * SECTOR);
    Drawing d{base_ + slot_ * SLOT_BYTES};
    Header h = {DRAWING_MAGIC, now_.at ? now_.head().serial + 1 : 1, pictures_, points_, fps,
                (float)(mx - from_x_), (float)(my - from_y_), (float)half, 0, 0};
    h.body_sum = add_up(first_, (pictures_ + 1) * 4);
    h.body_sum = add_up(d.points(), points_ * sizeof(FlashPoint), h.body_sum);
    if (written_ != add_up(d.points(), points_ * sizeof(FlashPoint))) return "The Pico couldn't save that. Try again.";
    h.sum = add_up(&h, offsetof(Header, sum));
    memset(buffer_, 0xff, SECTOR);
    memcpy(buffer_, &h, sizeof h);
    write_(slot_ * SLOT_BYTES, buffer_);
    if (!d.good()) return "The Pico couldn't save that. Try again.";
    now_ = d;
    return "";
  }
  Drawing now() const { return now_; }

 private:
  const uint8_t *base_;
  WriteSector write_;
  Drawing now_;
  int slot_ = 0;
  uint32_t points_ = 0, pictures_ = 0, fill_ = 0, sector_ = 0, written_ = 0;
  bool started_ = false;
  double from_x_ = 0, from_y_ = 0, lo_x_ = 0, hi_x_ = 0, lo_y_ = 0, hi_y_ = 0;
  alignas(4) uint8_t buffer_[SECTOR];
  uint32_t first_[LIST_SECTORS * SECTOR / 4] = {};

  void flush() {
    written_ = add_up(buffer_, fill_, started_ ? written_ : 2166136261u);
    started_ = true;
    memset(buffer_ + fill_, 0xff, SECTOR - fill_);
    write_(slot_ * SLOT_BYTES + sector_++ * SECTOR, buffer_);
    fill_ = 0;
  }
};
