// Runs the Pico's own time, Wi-Fi flow, page and face code on the Mac. Used by test_all.py.
#include <stdio.h>
#include <stdlib.h>
#include <algorithm>
#include <functional>
#include "../face.h"
#include "../globe.h"
#include "../tesseract.h"
#include "../drawing.h"
#include "../timekeeping.h"
#include "../brain.h"
#include "../page.h"

int bad = 0, checks = 0;
void check(bool ok, const char *what) { checks++; if (!ok) { bad++; printf("FAILED: %s\n", what); } }

// ---- a pretend radio, network and phone ----
struct FakeRadio : Radio {
  uint64_t t = 0;
  bool joined = false, hotspot = false;
  int joins = 0, tests = 0, opens = 0, asks = 0;
  uint64_t asked = 0, last_ask = 0, min_gap = ~0ull;
  bool waiting = false, time_set = false;
  std::function<bool(uint64_t)> net = [](uint64_t) { return true; }, server = [](uint64_t) { return true; };
  std::function<int(uint64_t)> phone = [](uint64_t) { return 0; };
  uint64_t now_ms() override { return t; }
  void join(bool test) override {
    check(!hotspot, "joined while the hotspot was open");
    joins++; tests += test;
    joined = !test && net(t);
    t += joined ? 4000 : 15000;                       // the library holds this core up while it tries
  }
  bool online() override { return joined && net(t); }
  void leave() override { joined = false; }
  void open_hotspot() override { check(!joined, "opened the hotspot while joined"); hotspot = true; opens++; t += 3000; }
  void close_hotspot() override { check(hotspot, "closed a hotspot that wasn't open"); hotspot = false; }
  int phones() override { return hotspot ? phone(t) : 0; }
  void ask(int) override {
    if (asks) min_gap = std::min(min_gap, t - last_ask);
    asks++; last_ask = asked = t; waiting = server(t);
  }
  bool answered() override {
    if (!waiting || t - asked < 60) return false;
    waiting = false; time_set = true;
    return true;
  }
};

const uint64_t MIN = 60000;
struct Event { uint64_t at; std::function<void(Brain &)> run; };
void scenario(const char *name, bool saved, uint64_t minutes, std::function<void(FakeRadio &)> prepare, std::vector<Event> events,
              std::function<void(FakeRadio &, Brain &)> verify) {
  FakeRadio r;
  prepare(r);
  Brain b(r);
  b.begin(saved);
  size_t e = 0;
  int last = -1;
  while (r.t < minutes * MIN) {
    if (e < events.size() && r.t >= events[e].at) events[e++].run(b);
    b.step();
    View v = choose_view(VIEW_CLOCK, r.time_set, b.state == Brain::SETUP, b.phones, r.t / 1000);
    check(r.time_set || v != VIEW_CLOCK, "showed a clock face with no time");
    check(r.time_set || b.state == Brain::SETUP || v == VIEW_NOT_SET, "didn't show that the time isn't set");
    int code = b.state * 10 + r.time_set;
    if (code != last) printf("T|%s|%.3f|%d|%d\n", name, r.t / 60000.0, (int)b.state, r.time_set);
    last = code;
    r.t += 50;
  }
  printf("T|%s|%.3f|-1|0\n", name, (double)minutes);
  check(r.asks < 2 || r.min_gap >= 15000, "asked the time servers too often");
  verify(r, b);
}

void brain_tests() {
  scenario("First power-up, set up by phone", false, 12, [](FakeRadio &r) { r.phone = [](uint64_t t) { return t > 2 * MIN && t < 5 * MIN; }; },
           {{4 * MIN, [](Brain &b) { b.page_used(); b.saved(); }}},
           [](FakeRadio &r, Brain &b) { check(b.state == Brain::RUNNING && r.time_set && r.joins == 1, "first setup"); });
  scenario("Power-up at home, 26 hours", true, 26 * 60, [](FakeRadio &) {}, {},
           [](FakeRadio &r, Brain &b) { check(b.state == Brain::RUNNING && r.asks == 26 && r.opens == 0, "hourly refresh"); });
  scenario("Router off, back after 20 min", true, 40, [](FakeRadio &r) { r.net = [](uint64_t t) { return t > 20 * MIN; }; }, {},
           [](FakeRadio &r, Brain &b) { check(b.state == Brain::RUNNING && r.time_set && r.joins >= 5 && r.t > 0, "late router"); });
  scenario("Wrong password", true, 40, [](FakeRadio &r) { r.net = [](uint64_t) { return false; }; }, {},
           [](FakeRadio &r, Brain &b) { check(!r.time_set && r.asks == 0 && r.joins >= 10 && r.opens >= 10 && b.join_failed, "wrong password keeps trying"); });
  scenario("Router fails while running, 10 to 25 min", true, 40, [](FakeRadio &r) { r.net = [](uint64_t t) { return t < 10 * MIN || t > 25 * MIN; }; }, {},
           [](FakeRadio &r, Brain &b) { check(b.state == Brain::RUNNING && r.time_set && r.opens >= 1, "outage"); });
  scenario("Wi-Fi drops for 30 seconds", true, 12, [](FakeRadio &r) { r.net = [](uint64_t t) { return t < 5 * MIN || t > 5 * MIN + 30000; }; }, {},
           [](FakeRadio &r, Brain &b) { check(b.state == Brain::RUNNING && r.joins == 1 && r.opens == 0, "a short drop opens no hotspot"); });
  scenario("No answer from time servers for 15 min", true, 40, [](FakeRadio &r) { r.server = [](uint64_t t) { return t > 15 * MIN; }; }, {},
           [](FakeRadio &r, Brain &b) { check(b.state == Brain::RUNNING && r.time_set && r.opens == 0, "silent servers"); });
  scenario("Phone left on the hotspot", true, 40, [](FakeRadio &r) { r.net = [](uint64_t t) { return t > 5 * MIN; }; r.phone = [](uint64_t) { return 1; }; }, {},
           [](FakeRadio &r, Brain &b) { check(b.state == Brain::RUNNING && r.time_set, "a forgotten phone doesn't block retries"); });
  scenario("Saved Wi-Fi cleared at 10 min", true, 40, [](FakeRadio &) {}, {{10 * MIN, [](Brain &b) { b.cleared(); }}},
           [](FakeRadio &r, Brain &b) { check(b.state == Brain::SETUP && r.joins == 1 && !b.has_saved, "cleared"); });
  scenario("Radio test", false, 5, [](FakeRadio &) {}, {{MIN, [](Brain &b) { b.test(); }}},
           [](FakeRadio &r, Brain &b) { check(b.state == Brain::SETUP && r.tests == 1 && !b.has_saved, "radio test"); });
}

// ---- the pictures to pick ----
void pick_tests() {
  for (int i = 0; i < N_PICKS; i++) {
    check(pick_from_word(pick_to_word(i)) == i && pick_from_name(PICK_NAMES[i]) == i, "a pick survives saving");
    check(choose_view(i, true, false, 0, 7) == i, "the pick shows");
    check(choose_view(i, true, true, 0, 7) == i && choose_view(i, true, true, 0, 27) == VIEW_JOIN_HOTSPOT, "setup words take turns with the pick");
    check(choose_view(i, false, true, 0, 7) == VIEW_JOIN_HOTSPOT && choose_view(i, true, true, 1, 7) == VIEW_OPEN_PAGE, "setup shows over any pick");
    check(choose_view(i, false, false, 0, 7) == (i == VIEW_CLOCK ? VIEW_NOT_SET : i), "only the clock needs the time");
  }
  for (uint32_t w : {0u, ~0u, PICK_MAGIC - 1, PICK_MAGIC + N_PICKS, 0x53435731u}) check(pick_from_word(w) == VIEW_CLOCK, "a blank or old flash means the clock");
  check(pick_from_name("globe") == VIEW_GLOBE && pick_from_name("") < 0 && pick_from_name("Globe ") < 0, "picture names");
}

// The two filter stages, as the scope sees them.
struct Filter {
  double v[2][2] = {{256, 256}, {256, 256}};
  void in(uint32_t w, double *o) {
    const double u[2] = {(double)(w & 65535), (double)(w >> 16)}, h = 512 / 150e6 / 8 / 1e-7;
    for (int s = 0; s < 8; s++)
      for (int k = 0; k < 2; k++) {
        double i1 = (u[k] - v[0][k]) / 260, i2 = (v[0][k] - v[1][k]) / 220;
        v[0][k] += (i1 - i2) * h;
        v[1][k] += i2 * h;
      }
    o[0] = v[1][0]; o[1] = v[1][1];
  }
};

// Goes round a whole turn. Every new picture must start where the last one ended, or a stray line shows:
// the line after the change must match the same picture repeated.
template <class Draw> void handovers(const char *name, int pictures, Draw draw) {
  static uint32_t a[SHORT_SAMPLES], b[SHORT_SAMPLES];
  int stray = 0;
  double worst = 0;
  draw(0.0f, a);
  for (int t = 1; t <= pictures; t++) {
    draw((float)t / pictures, b);
    Filter f, same;
    double x[2], y[2];
    for (uint32_t w : a) f.in(w, x);
    for (uint32_t w : b) same.in(w, y);
    int off = 0;
    for (int k = 0; k < 400; k++) {
      f.in(b[k], x); same.in(b[k], y);
      if (k < 10) continue;
      double d = hypot(x[0] - y[0], x[1] - y[1]);
      off += d > 12;
      worst = std::max(worst, d);
    }
    stray += off > 5;
    memcpy(a, b, sizeof a);
  }
  printf("%s: %d of %d picture changes leave a stray line, worst %.1f counts off\n", name, stray, pictures, worst);
  check(!stray, "no stray lines between pictures");
}

Globe globe;
Tesseract tesseract;
void globe_at(float turn, uint32_t *out) { globe.view(-1.48f - TAU * turn, out); }

void moving_tests() {
  static uint32_t out[SHORT_SAMPLES];
  int hops = 0;
  for (int i = 0; i < 4800; i++) {
    globe_at(i / 4800.0f, out);
    hops += globe.hops();
    check(globe.complete(), "globe complete");
  }
  check(!hops, "the globe never jumps");
  bool seen[16][16] = {};
  for (int i = 0; i < 32; i++) {
    int a = TESSERACT_WALK[i], b = TESSERACT_WALK[i + 1], d = a ^ b;
    check(d && !(d & (d - 1)) && !seen[a][b], "a tesseract edge, drawn once");
    seen[a][b] = seen[b][a] = true;
  }
  check(TESSERACT_WALK[0] == TESSERACT_WALK[32], "the tesseract closes");
  double far = 0;
  for (int i = 0; i < 2400; i++) {
    tesseract.view(i / 2400.0f, out);
    Filter f;
    double x[2];
    for (int again = 0; again < 2; again++)
      for (uint32_t w : out) { f.in(w, x); if (again) far = std::max({far, fabs(x[0] - 256), fabs(x[1] - 256)}); }
  }
  check(far < SHORT_RIM * 1.02 && far > SHORT_RIM * 0.97, "the tesseract just fits");
  handovers("globe", 48 * 18, globe_at);                     // about what the Pico draws in a turn
  handovers("tesseract", 12 * 60, [](float t, uint32_t *o) { tesseract.view(t, o); });
}

// ---- drawings from CSV ----
// Flash as the Pico has it: whole sectors. The power can fail after a number of writes.
alignas(4) uint8_t flash[2 * SLOT_BYTES];
int writes = 0, power_fails_at = -1, bad_sector = -1;
void write_flash(uint32_t at, const uint8_t *data) {
  check(at % SECTOR == 0 && at + SECTOR <= sizeof flash, "writes stay in the drawing places");
  if (power_fails_at >= 0 && writes >= power_fails_at) return;
  writes++;
  memcpy(flash + at, data, SECTOR);
  if ((int)(at / SECTOR) == bad_sector) flash[at + 100] ^= 4;
}
std::string load_csv(Store &store, const std::string &text, float fps = 20, size_t piece = 1436) {
  Csv csv(store);
  store.begin();
  csv.begin();
  for (size_t i = 0; i < text.size(); i += piece) csv.feed(text.data() + i, std::min(piece, text.size() - i));
  return csv.finish() ? store.keep(fps) : csv.problem();
}
std::string many(int pictures, int points) {
  std::string s;
  for (int i = 0; i < pictures; i++) for (int k = 0; k < points; k++) s += std::to_string(i) + "," + std::to_string(k % 7 / 7.0) + "," + std::to_string(k % 5 / 5.0) + "\n";
  return s;
}

void csv_tests() {
  memset(flash, 0xff, sizeof flash);
  static Store s(flash, write_flash);
  check(!s.find().at, "blank flash has no drawing");
  for (size_t i = 0; i < sizeof flash; i++) flash[i] = rand();
  check(!s.find().at, "other data in flash is not a drawing");
  const std::string good = "x,y\n0,0\n1,0\n0,1\n", other = "0,0,0\n0,1,1\n1,0,0\n1,-1,1\n";
  check(load_csv(s, good).empty() && s.now().head().points == 3, "a first drawing");
  auto kept = [&](uint32_t points, const char *what) { static Store again(flash, write_flash); Drawing d = again.find(); check(d.at && d.head().points == points, what); };
  kept(3, "found again after a power cut");
  check(load_csv(s, other, 5).empty() && s.now().head().pictures == 2, "a second drawing");
  kept(4, "the newest is found");
  check(load_csv(s, good).empty(), "a third drawing");
  kept(3, "and the newest again");
  check(!load_csv(s, "0,0\n1,1\n2,zzz\n").empty(), "a bad file is refused");
  kept(3, "a bad file leaves the drawing");
  check(s.now().head().points == 3, "and the one in use");

  const std::string big = many(100, 300);                 // the power fails at every possible moment
  int total = 0;
  { writes = 0; load_csv(s, big); total = writes; load_csv(s, good); }
  for (int n = 0; n <= total; n++) {
    memset(flash, 0xff, sizeof flash);
    Store *t = new Store(flash, write_flash);
    load_csv(*t, other); load_csv(*t, good);
    writes = 0; power_fails_at = n;
    std::string w = load_csv(*t, big);
    power_fails_at = -1;
    check(w.empty() == (n >= total), "a write that fails is noticed");
    kept(n < total ? 3 : 30000, "a power cut keeps the old drawing or has the whole new one");
    delete t;
  }
  printf("CSV: power cut tried before each of %d flash writes\n", total);
  for (int k : {0, 1, 3, 10}) {
    memset(flash, 0xff, sizeof flash);
    Store *t = new Store(flash, write_flash);
    load_csv(*t, good);
    bad_sector = SLOT_BYTES / SECTOR + k; 
    if (t->now().at != flash) bad_sector -= SLOT_BYTES / SECTOR;
    bool odd = k == 0;                                   // byte 100 of the first page isn't used
    check(load_csv(*t, big).empty() == odd, "a bad flash sector is noticed");
    bad_sector = -1;
    delete t;
  }

  static Store t(flash, write_flash);
  t.find();
  for (size_t piece : {1, 2, 3, 7, 4096}) check(load_csv(t, "\xef\xbb\xbfx,y\r\n0,0\r\n\r\n1,1\r\n", 20, piece).empty() && t.now().head().points == 2, "pieces of any size");
  check(load_csv(t, many(1, MAX_POINTS)).empty() && t.now().head().points == MAX_POINTS, "a full drawing of points");
  check(load_csv(t, many(1, MAX_POINTS + 1)) == "Line 150001 is point 150,001. The most the Pico can keep is 150,000.", "one point too many");
  check(load_csv(t, many(MAX_PICTURES, 2)).empty() && t.now().head().pictures == MAX_PICTURES, "a full drawing of pictures");
  check(load_csv(t, many(MAX_PICTURES + 1, 2)) == "Line 4001 starts picture 2,001. The most the Pico can keep is 2,000.", "one picture too many");
  check(load_csv(t, many(MAX_PICTURES, 75)).empty() && t.now().good(), "full of both");
  for (float fps : {0.0f, -1.0f, 80.1f, NAN, INFINITY}) check(load_csv(t, good, fps) == "Pictures a second must be over 0, up to 80.", "a speed out of range");
  check(load_csv(t, other, 4).empty() && t.now().picture(0) == 0 && t.now().picture(249999) == 0 && t.now().picture(250001) == 1 && t.now().picture(500001) == 0 &&
        t.now().picture(86400000000ull * 365) < 2, "the speed");
  srand(1);
  for (int i = 0; i < 3000; i++) {                        // noise must never crash it, and never leave a half drawing
    std::string n = i % 2 ? good + other : "";
    for (int k = 0; k < 40; k++) n.insert(n.begin() + rand() % (n.size() + 1), "0123456789,,,.-e\n\r\"#x y"[rand() % 24]);
    load_csv(t, n, 20, 1 + rand() % 50);
    check(t.now().good(), "noise leaves a good drawing");
  }
}

// ---- time answers ----
void put64(uint8_t *p, uint64_t v) { for (int i = 0; i < 8; i++) p[i] = v >> (56 - 8 * i); }
void ntp_tests() {
  const uint64_t cookie = 0x123456789abcdef0ull;
  uint8_t q[NTP_BYTES];
  ntp_question(q, cookie);
  check(q[0] == 0x23 && q[40] == 0x12 && q[47] == 0xf0, "question");
  auto answer = [&](int64_t utc, uint8_t *p) { memset(p, 0, NTP_BYTES); p[0] = 0x24; p[1] = 2; put64(p + 24, cookie);
    put64(p + 40, (uint64_t)(uint32_t)(utc + 2208988800ll) << 32 | 0x80000000u); };
  int64_t got;
  uint8_t p[NTP_BYTES];
  for (int64_t utc : {1798740000ll, 2085978495ll, 2085978496ll, 2085978500ll, 4102444800ll}) {     // today, both sides of the 2036 rollover, 2100
    answer(utc, p);
    check(ntp_answer(p, 48, cookie, 1000, 41000, &got) && got == utc * 1000000 + 500000 + 20000, "good answer");
  }
  auto reject = [&](const char *what, std::function<void(uint8_t *)> f, int len = 48, uint64_t t = 41000) {
    answer(1798740000ll, p); f(p); check(!ntp_answer(p, len, cookie, 1000, t, &got), what); };
  reject("short answer", [](uint8_t *) {}, 47);
  reject("slow answer", [](uint8_t *) {}, 48, 1100000);
  reject("someone else's answer", [](uint8_t *p) { p[30] ^= 1; });
  reject("server not in sync", [](uint8_t *p) { p[0] |= 0xc0; });
  reject("go away answer", [](uint8_t *p) { p[1] = 0; });
  reject("not a server", [](uint8_t *p) { p[0] = 0x23; });
  reject("empty time", [](uint8_t *p) { memset(p + 40, 0, 8); });
  reject("a date before this program", [](uint8_t *p) { put64(p + 40, (uint64_t)(uint32_t)(1700000000ll + 2208988800ll) << 32); });
}

void clock_tests() {
  Clock c;
  c.set_local(86399, 5000000);
  check(c.second_of_day(5999999) == 86399 && c.second_of_day(6000000) == 0 && c.second_of_day(5000000 + 86400ll * 1000000 * 400) == 86399, "Mac time over midnight");
  check(!c.zone.set("Mars/Olympus") && !c.zone.set("") && !zone_known("america/new_york") && zone_known("US/Eastern"), "unknown zones");
  check(c.zone.set("America/New_York"), "New York");
  c.set_utc(1798761600ll * 1000000, 1000000);                // 2027-01-01 00:00 UTC
  check(c.second_of_day(1000000) == 19 * 3600, "network time in New York");
}

void page_tests() {
  std::vector<std::string> n = {"plain", "<script>alert(1)</script>", "a\"b'c&d", "caf\xc3\xa9"};
  std::string s = setup_page(n, "bad <b>", true);
  check(s.find("<script>alert") == std::string::npos && s.find("&lt;script&gt;alert") != std::string::npos, "network names are made safe");
  check(s.find("a&quot;b&#39;c&amp;d") != std::string::npos && s.find("caf\xc3\xa9") != std::string::npos, "odd names survive");
  for (int i = 0; i < N_PICKS; i++) {
    std::string p = status_page("ok", nullptr, "US/Eastern", i, "Saved drawing");
    size_t on = p.find("class=on");
    check(on != std::string::npos && p.find("class=on", on + 1) == std::string::npos && p.find(std::string("value=") + PICK_NAMES[i] + " class=on") != std::string::npos, "the page marks the pick");
  }
  check(!wifi_problem("home", "12345678") && !wifi_problem("open", "") && wifi_problem("", "12345678") && wifi_problem("home", "1234567") &&
        wifi_problem(std::string(33, 'x'), "12345678") && wifi_problem("home", std::string(64, 'x')), "name and password limits");
}

void zones() {                                                // every change from 2027 to 2045, to the second
  const int64_t A = days_from_date(2027, 1, 1) * DAY_S, B = days_from_date(2046, 1, 1) * DAY_S;
  std::vector<bool> done(256);
  for (const ZoneName &n : ZONES) {
    if (done[n.rule]) continue;
    done[n.rule] = true;
    Zone z;
    check(z.set(n.name), n.name);
    int32_t o = z.offset_s(A);
    printf("Z|%d|%lld %d", n.rule, (long long)A, o);
    for (int64_t t = A; t < B; t += 3600) {
      int32_t p = z.offset_s(t + 3600);
      if (p == o) continue;
      int64_t lo = t, hi = t + 3600;
      while (hi - lo > 1) { int64_t m = (lo + hi) / 2; (z.offset_s(m) == o ? lo : hi) = m; }
      printf(",%lld %d", (long long)hi, p);
      o = p;
    }
    printf("\n");
  }
}

int main(int argc, char **argv) {
  static uint32_t out[FRAME_SAMPLES];
  static Face f;
  if (argc > 1) {
    std::string a = argv[1];
    if (a == "join") f.text("SETUP", "JOIN", "CLOCK", out);
    else if (a == "open") f.text("SETUP", "192.168", ".42.1", out);
    else if (a == "unset") f.not_set(out);
    else if (a == "page") { printf("%s", setup_page({"Home network", "Neighbor"}, nullptr, false).c_str()); return 0; }
    else if (a == "status") { printf("%s", status_page("Connected. The time comes from the network.", nullptr, "America/Phoenix", VIEW_GLOBE, argc > 2 ? drawing_text(120, 36120, 20) : "").c_str()); return 0; }
    else if (a == "csv") {                               // FILE PIECE PICTURE: the samples; or PICTURE -1: what it made of the file
      std::string text;
      char part[4096];
      FILE *file = fopen(argv[2], "rb");
      if (!file) return 3;
      for (size_t n; (n = fread(part, 1, sizeof part, file));) text.append(part, n);
      fclose(file);
      static Store s(flash, write_flash);
      std::string w = load_csv(s, text, 20, atoi(argv[3]));
      if (!w.empty()) { printf("%s\n", w.c_str()); return 4; }
      Drawing d = s.now();
      if (atoi(argv[4]) < 0) {
        const Header &h = d.head();
        for (uint32_t i = 0, k = 0; i < h.pictures; i++) for (; k < d.first()[i + 1]; k++) {
          FlashPoint p = d.points()[k];
          float x, y;
          uint32_t u = p.x & ~1u;
          memcpy(&x, &u, 4); memcpy(&y, &p.y, 4);
          printf("%u %.6f %.6f %d\n", i, (x - h.middle_x) / h.half, (y - h.middle_y) / h.half, !(p.x & 1));
        }
        return 0;
      }
      d.view(atoi(argv[4]), out);
    }
    else if (a == "globe") globe_at(atof(argv[2]), out);
    else if (a == "tesseract") tesseract.view(atof(argv[2]), out);
    else f.clock(atoi(argv[1]), out);
    if (!f.complete()) return 2;
    for (int i = 0; i < (argc > 2 ? SHORT_SAMPLES : FRAME_SAMPLES); i++) printf("%u %u\n", out[i] & 0xffff, out[i] >> 16);
    return 0;
  }
  brain_tests(); pick_tests(); moving_tests(); csv_tests(); ntp_tests(); clock_tests(); page_tests(); zones();
  for (int s = 0; s < 86400; s += 7) { f.clock(s, out); check(f.complete(), "clock face complete"); }
  printf("%d checks, %d failed\n", checks, bad);
  return bad != 0;
}
