// An analog clock for an oscilloscope in XY mode, on a Raspberry Pi Pico 2 W,
// that gets the time over Wi-Fi. No computer needed once the Wi-Fi is set up.
// It can show a turning globe or tesseract instead. The clock keeps time behind them.
//
//   GP16 (pin 21) = X, through two RC stages to scope CH1
//   GP17 (pin 22) = Y, through two RC stages to scope CH2
//   GND  (pin 23) = both probe grounds
//   Each stage: 220 ohm in series, then 100 nF to ground.
//
// The second core draws the picture and handles serial. The first core does nothing but
// Wi-Fi, so waiting for a network never holds up the second hand. DMA plays the
// picture by itself, so neither core can make it stutter.
//
// With no saved Wi-Fi, or when it can't be reached, the clock opens a hotspot named
// CLOCK with a setup page (brain.h has the flow, page.h the pages). The hotspot is
// open, so the Wi-Fi password crosses the air unencrypted for that one moment.
// Network name, password and time zone are kept in the Pico's flash. They are never
// printed. Once joined, http://scopeclock.local can pick the picture,
// change the zone or forget the Wi-Fi. The pick is kept in flash too.
//
// Serial, a status line once a second, and these commands:
//   SET hh:mm:ss   set the time (set_time.py does this). The next network time replaces it.
//   SHOW CLOCK     or GLOBE or TESSERACT: the same as picking it on the page
//   WIFI CLEAR     forget the saved Wi-Fi
//   WIFI TEST      try to join a network that doesn't exist, once, to test the radio
//
// Build: arduino-cli compile -b rp2040:rp2040:rpipico2w:freq=150 .

#include <initializer_list>
#include <DNSServer.h>
#include <EEPROM.h>
#include <LEAmDNS.h>
#include <WebServer.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <algorithm>
#include "hardware/dma.h"
#include "hardware/gpio.h"
#include "hardware/pwm.h"
#include "pico/mutex.h"
#include "face.h"
#include "globe.h"
#include "tesseract.h"
#include "timekeeping.h"
#include "brain.h"
#include "page.h"

const char HOTSPOT[] = "CLOCK";   // short capitals, so the scope can draw it
const char *const TIME_SERVERS[] = {"pool.ntp.org", "time.nist.gov"};

bool core1_separate_stack = true;

// ---------- shared by the two cores ----------
auto_init_mutex(clock_lock);
Clock the_clock;                       // only with clock_lock held
volatile uint64_t synced_us = 0;       // under clock_lock too: the last network time
volatile int net_state = Brain::STARTING, net_phones = 0;
volatile int net_nearby = -1;           // networks found for the setup page; -1: the hotspot didn't open
volatile int picked = VIEW_CLOCK;      // one of the first N_PICKS views
enum Request { NONE, CLEAR_WIFI, TEST_WIFI, SHOW };     // SHOW + n: pick picture n
volatile int request = NONE;           // from serial to the Wi-Fi core

struct ClockLock {
  ClockLock() { mutex_enter_blocking(&clock_lock); }
  ~ClockLock() { mutex_exit(&clock_lock); }
};

// ---------- first core: saved settings ----------
struct Saved {
  uint32_t magic;
  char name[33], pass[64], zone[40];
  uint32_t sum;
} saved;
const uint32_t SAVED_MAGIC = 0x53435731;   // "SCW1"
const int PICK_AT = 192;                   // in flash, clear of the record above
static_assert(sizeof(Saved) == 148, "the saved Wi-Fi record must keep its shape");

uint32_t saved_sum() {
  uint32_t h = 2166136261u;
  for (size_t i = 0; i < offsetof(Saved, sum); i++) h = (h ^ ((const uint8_t *)&saved)[i]) * 16777619u;
  return h;
}

bool store() {
  saved.magic = SAVED_MAGIC;
  saved.sum = saved_sum();
  EEPROM.put(0, saved);
  return EEPROM.commit();
}

// True if a network is saved. A blank or damaged record counts as nothing saved.
bool load() {
  EEPROM.begin(256);
  EEPROM.get(0, saved);
  uint32_t word = 0;
  EEPROM.get(PICK_AT, word);
  picked = pick_from_word(word);
  bool good = saved.magic == SAVED_MAGIC && saved.sum == saved_sum() && !saved.name[32] && !saved.pass[63] && !saved.zone[39];
  if (!good) memset(&saved, 0, sizeof saved);
  if (saved.zone[0]) {
    ClockLock l;
    if (!the_clock.zone.set(saved.zone)) saved.zone[0] = 0;
  }
  return saved.name[0] && saved.zone[0];
}

// Show it now and keep it. Writes flash only if it changed.
bool pick(int n) {
  picked = n;
  EEPROM.put(PICK_AT, pick_to_word(n));
  return EEPROM.commit();
}

// ---------- first core: the radio ----------
WebServer server(80);
DNSServer dns;
WiFiUDP udp;
std::vector<std::string> nearby;

struct PicoRadio : Radio {
  uint64_t cookie = 0, asked_us = 0;
  bool serving = false;

  uint64_t now_ms() override { return time_us_64() / 1000; }

  void join(bool test) override {
    WiFi.mode(WIFI_STA);
    WiFi.setHostname("scopeclock");
    if (test) WiFi.beginNoBlock("scopeclock-test-not-a-network", "not-a-password");
    else WiFi.beginNoBlock(saved.name, saved.pass[0] ? saved.pass : nullptr);
  }
  bool online() override { return WiFi.status() == WL_CONNECTED && WiFi.localIP().isSet(); }

  void serve() {
    server.begin();
    serving = true;
  }
  void leave() override {
    if (serving) { MDNS.end(); server.stop(); udp.stop(); }
    serving = false;
    WiFi.disconnect(true);
  }
  // Joined: the page, the name scopeclock.local, and a port for time answers.
  void joined() {
    udp.begin(2390);
    if (MDNS.begin("scopeclock")) MDNS.addService("http", "tcp", 80);
    serve();
  }

  void open_hotspot() override {
    nearby.clear();
    int n = WiFi.scanNetworks();
    std::vector<std::pair<int, std::string>> found;
    for (int i = 0; i < n; i++) {
      std::string s = WiFi.SSID(i);
      if (!s.empty() && s != HOTSPOT) found.push_back({-WiFi.RSSI(i), s});
    }
    WiFi.scanDelete();
    std::sort(found.begin(), found.end());       // strongest first
    for (auto &f : found)
      if (nearby.size() < 25 && std::find(nearby.begin(), nearby.end(), f.second) == nearby.end()) nearby.push_back(f.second);
    WiFi.disconnect(true);
    WiFi.mode(WIFI_AP);
    net_nearby = WiFi.softAP(HOTSPOT) ? (int)nearby.size() : -1;
    delay(500);
    dns.start(53, "*", WiFi.softAPIP());         // every name leads here, so phones open the page by themselves
    serve();
  }
  void close_hotspot() override {
    dns.stop();
    server.stop();
    serving = false;
    WiFi.softAPdisconnect(true);
    WiFi.mode(WIFI_OFF);
  }
  int phones() override { return WiFi.softAPgetStationNum(); }

  void ask(int which) override {
    IPAddress ip;
    cookie = (uint64_t)rp2040.hwrand32() << 32 | rp2040.hwrand32();
    if (!WiFi.hostByName(TIME_SERVERS[which], ip, 3000)) return;   // no answer will come, so it tries again
    while (udp.parsePacket() > 0) {}
    uint8_t p[NTP_BYTES];
    ntp_question(p, cookie);
    udp.beginPacket(ip, 123);
    udp.write(p, NTP_BYTES);
    asked_us = time_us_64();
    udp.endPacket();
  }
  bool answered() override {
    while (udp.parsePacket() > 0) {
      uint64_t got = time_us_64();
      uint8_t p[NTP_BYTES];
      int n = udp.read(p, NTP_BYTES);
      int64_t utc;
      if (ntp_answer(p, n, cookie, asked_us, got, &utc)) {
        ClockLock l;
        the_clock.set_utc(utc, got);
        synced_us = got;
        return true;
      }
    }
    return false;
  }
} radio;

Brain brain(radio);

// ---------- first core: web pages ----------
std::string arg(const char *name) {
  const String &s = server.arg(name);
  return std::string(s.c_str(), s.length());
}

void send_page(int code, const std::string &s) {
  server.sendHeader("Cache-Control", "no-store");
  server.send(code, "text/html", s.c_str(), s.size());
}

void main_page(const char *problem) {
  brain.page_used();
  if (brain.state == Brain::SETUP) {
    if (!problem && brain.join_failed)
      problem = "The clock couldn't join the saved Wi-Fi. Check that it's in range, or enter the name and password again.";
    send_page(problem ? 400 : 200, setup_page(nearby, problem, brain.has_saved));
  } else {
    send_page(problem ? 400 : 200, status_page(synced_us ? "Connected. The time comes from the network." : "Connected, but no time from the network yet. Still trying.",
                                              problem, saved.zone, picked));
  }
}

const char NO_ZONE[] = "Pick your time zone. The clock doesn't know the one it was sent.";
const char NO_FLASH[] = "The Pico couldn't save that. Try again.";

bool take_zone(const std::string &zone) {
  if (!zone_known(zone)) return false;
  strlcpy(saved.zone, zone.c_str(), sizeof saved.zone);
  ClockLock l;
  return the_clock.zone.set(saved.zone);
}

void handle_save() {
  std::string name = arg("other"), pass = arg("pass"), zone = arg("zone");
  if (name.empty()) name = arg("pick");
  const char *problem = wifi_problem(name, pass);
  if (!problem && !zone_known(zone)) problem = NO_ZONE;
  if (problem) return main_page(problem);
  strlcpy(saved.name, name.c_str(), sizeof saved.name);
  memset(saved.pass, 0, sizeof saved.pass);
  strlcpy(saved.pass, pass.c_str(), sizeof saved.pass);
  if (!take_zone(zone)) return main_page(NO_ZONE);
  if (!store()) return main_page(NO_FLASH);
  send_page(200, page("<p><b>Saved.</b> The clock is now joining your Wi-Fi, and this hotspot goes away.</p>"
                      "<p>The scope should show the time within a minute. If it asks for setup again, the password was probably wrong.</p>"));
  brain.saved();
}

void handle_zone() {
  if (server.method() == HTTP_GET) {
    brain.page_used();
    server.send(zone_known(arg("name")) ? 200 : 404, "text/plain", zone_known(arg("name")) ? "known" : "unknown");
    return;
  }
  if (!take_zone(arg("zone"))) return main_page(NO_ZONE);
  if (!store()) return main_page(NO_FLASH);
  main_page(nullptr);
}

void handle_show() {
  int n = pick_from_name(arg("show").c_str());
  if (n < 0) return main_page("The clock doesn't have that picture.");
  if (!pick(n)) return main_page("It's on the scope, but the Pico couldn't save it. Try again.");
  brain.page_used();
  server.sendHeader("Location", "/");           // so reloading the page doesn't pick again
  server.send(303, "text/plain", "");
}

bool forget() {
  char zone[sizeof saved.zone];
  strlcpy(zone, saved.zone, sizeof zone);
  memset(&saved, 0, sizeof saved);
  strlcpy(saved.zone, zone, sizeof saved.zone);  // a zone is no secret, and setup asks for it anyway
  bool ok = store();
  brain.cleared();
  return ok;
}

void handle_forget() {
  bool ok = forget();
  send_page(200, page(ok ? "<p><b>Forgotten.</b> The clock's own hotspot, CLOCK, is open for setup.</p>"
                         : "<p class=bad>Stopped using it, but the Pico couldn't erase it. Try again.</p>"));
}

void setup() {
  Serial.begin(115200);
  server.on("/", []() { main_page(nullptr); });
  server.on("/save", HTTP_POST, handle_save);
  server.on("/zone", handle_zone);
  server.on("/show", HTTP_POST, handle_show);
  server.on("/forget", HTTP_POST, handle_forget);
  server.onNotFound([]() { main_page(nullptr); });
  brain.begin(load());
}

void loop() {
  static int was = Brain::STARTING;
  if (request == CLEAR_WIFI) forget();
  if (request == TEST_WIFI) brain.test();
  if (request >= SHOW && !pick(request - SHOW)) Serial.println("SCOPE CLOCK: couldn't save the picture choice");
  request = NONE;
  brain.step();
  if (brain.state != was && brain.state == Brain::RUNNING) radio.joined();
  was = brain.state;
  net_state = brain.state;
  net_phones = brain.phones;
  if (radio.serving) for (int i = 0; i < 4; i++) server.handleClient();
  if (brain.state == Brain::SETUP) dns.processNextRequest();
  if (brain.state == Brain::RUNNING) MDNS.update();
  delay(1);
}

// ---------- second core: the picture ----------
const uint PIN_X = 16, PIN_Y = 17;     // must be channels A and B of one slice
Face face;
Globe globe;
Tesseract tesseract;
const float GLOBE_TURN_S = 48, TESSERACT_TURN_S = 12;
uint32_t frames[2][FRAME_SAMPLES];
const uint32_t *volatile next_frame = frames[0];   // DMA reads this at the end of every frame
int shown = 0, drawn = 0;              // drawn: pictures since the last status line
int dma_data = -1, dma_ctrl = -1;

// Never fail quietly: stop the picture, so it can't show a wrong time, and say why over and over.
void die(const char *what) {
  pwm_set_enabled(pwm_gpio_to_slice_num(PIN_X), false);
  while (true) {
    Serial.printf("SCOPE CLOCK STOPPED: %s\n", what);
    delay(1000);
  }
}

// How far through a turn, 0 to 1.
float turn(float seconds) {
  uint64_t us = seconds * 1000000;
  return (float)(time_us_64() % us) / us;
}

// Draw into the buffer that isn't on screen, then swap at the end of a frame.
void redraw(View view, uint32_t second_of_day) {
  uint64_t start = time_us_64();       // wait until DMA has left the old buffer, up to one frame
  while (true) {
    uint32_t a = dma_hw->ch[dma_data].read_addr, lo = (uint32_t)frames[shown];
    if (a > lo && a < lo + sizeof frames[0]) break;
    if (time_us_64() - start > 100000) die("the picture DMA never moved on");
  }
  int spare = 1 - shown;
  uint32_t *out = frames[spare];
  switch (view) {
    case VIEW_CLOCK: face.clock(second_of_day, out); break;
    case VIEW_GLOBE: globe.view(-1.48f - TAU * turn(GLOBE_TURN_S), out); break;   // the Earth turns west to east; starts on the Americas
    case VIEW_TESSERACT: tesseract.view(turn(TESSERACT_TURN_S), out); break;
    case VIEW_NOT_SET: face.not_set(out); break;
    case VIEW_JOIN_HOTSPOT: face.text("SETUP", "JOIN", HOTSPOT, out); break;
    case VIEW_OPEN_PAGE: face.text("SETUP", "192.168", ".42.1", out); break;
  }
  if (!face.complete() || !globe.complete()) die("the drawing has too many pieces");
  __dmb();
  // The length and the buffer both take effect when the frame now playing ends, so change them together.
  uint32_t irq = save_and_disable_interrupts();
  dma_hw->ch[dma_data].transfer_count = view == VIEW_GLOBE || view == VIEW_TESSERACT ? SHORT_SAMPLES : FRAME_SAMPLES;
  next_frame = out;
  restore_interrupts(irq);
  shown = spare;
  drawn++;
}

void start_picture() {
  uint slice = pwm_gpio_to_slice_num(PIN_X);
  if (slice != pwm_gpio_to_slice_num(PIN_Y) || pwm_gpio_to_channel(PIN_X) != PWM_CHAN_A) die("X and Y are not one PWM slice");
  for (uint p : {PIN_X, PIN_Y}) {
    gpio_set_function(p, GPIO_FUNC_PWM);
    gpio_set_drive_strength(p, GPIO_DRIVE_STRENGTH_12MA);
  }
  pwm_config pc = pwm_get_default_config();
  pwm_config_set_clkdiv_int(&pc, 1);
  pwm_config_set_wrap(&pc, PWM_COUNTS - 1);
  pwm_init(slice, &pc, false);

  dma_data = dma_claim_unused_channel(false);
  dma_ctrl = dma_claim_unused_channel(false);
  if (dma_data < 0 || dma_ctrl < 0) die("no free DMA channels");

  // Data: one word per PWM period into the slice's level register, then hand over to ctrl.
  // High priority, so the Wi-Fi's own DMA can't delay a point.
  dma_channel_config d = dma_channel_get_default_config(dma_data);
  channel_config_set_transfer_data_size(&d, DMA_SIZE_32);
  channel_config_set_read_increment(&d, true);
  channel_config_set_write_increment(&d, false);
  channel_config_set_high_priority(&d, true);
  channel_config_set_dreq(&d, pwm_get_dreq(slice));
  channel_config_set_chain_to(&d, dma_ctrl);
  dma_channel_configure(dma_data, &d, &pwm_hw->slice[slice].cc, frames[0], FRAME_SAMPLES, false);

  // Ctrl: point data at next_frame and start it again.
  dma_channel_config c = dma_channel_get_default_config(dma_ctrl);
  channel_config_set_transfer_data_size(&c, DMA_SIZE_32);
  channel_config_set_read_increment(&c, false);
  channel_config_set_write_increment(&c, false);
  channel_config_set_high_priority(&c, true);
  dma_channel_configure(dma_ctrl, &c, &dma_hw->ch[dma_data].al3_read_addr_trig, &next_frame, 1, true);
  pwm_set_enabled(slice, true);
}

void check_picture() {
  uint32_t a = dma_hw->ch[dma_data].read_addr;
  delayMicroseconds(500);              // about 146 points
  if (dma_hw->ch[dma_data].read_addr == a) die("the picture DMA has stopped");
}

// ---------- second core: serial ----------
void status(Clock::Source source, uint32_t s, uint32_t since_sync_s) {
  static const char *const NET[] = {"starting", "trying to join Wi-Fi", "Wi-Fi connected", "setup hotspot CLOCK"};
  if (source == Clock::NOT_SET) Serial.print("SCOPE CLOCK: TIME NOT SET");
  else Serial.printf("SCOPE CLOCK %02lu:%02lu:%02lu", s / 3600, s / 60 % 60, s % 60);
  if (source == Clock::FROM_MAC) Serial.print(" | set from the Mac");
  if (source == Clock::FROM_NETWORK) Serial.printf(" | network time, %lu min old", since_sync_s / 60);
  if (picked != VIEW_CLOCK) Serial.printf(" | showing the %s, %d pictures", PICK_NAMES[picked], drawn);
  drawn = 0;
  Serial.printf(" | %s", NET[net_state]);
  if (net_state == Brain::SETUP && net_nearby < 0) Serial.print(" NOT WORKING: it couldn't be opened, retrying in a few minutes");
  else if (net_state == Brain::SETUP) Serial.printf(", %d joined, %d networks in its list", (int)net_phones, (int)net_nearby);
  Serial.println();
}

void command(const char *text) {
  uint h, m, s;
  char extra;
  if (!strcmp(text, "WIFI CLEAR")) {
    request = CLEAR_WIFI;
    Serial.println("SCOPE CLOCK OK, forgetting the saved Wi-Fi");
  } else if (!strcmp(text, "WIFI TEST")) {
    request = TEST_WIFI;
    Serial.println("SCOPE CLOCK OK, trying a network that doesn't exist");
  } else if (!strncasecmp(text, "SHOW ", 5) && pick_from_name(text + 5) >= 0) {
    int n = pick_from_name(text + 5);
    request = SHOW + n;
    Serial.printf("SCOPE CLOCK OK, showing the %s\n", PICK_NAMES[n]);
  } else if (sscanf(text, "SET %2u:%2u:%2u%c", &h, &m, &s, &extra) == 3 && h < 24 && m < 60 && s < 60) {
    { ClockLock l; the_clock.set_local(h * 3600 + m * 60 + s, time_us_64()); }
    Serial.printf("SCOPE CLOCK OK, set to %02u:%02u:%02u\n", h, m, s);
  } else {
    Serial.println("SCOPE CLOCK: didn't understand that. Use SET hh:mm:ss, SHOW CLOCK, SHOW GLOBE, SHOW TESSERACT, WIFI CLEAR or WIFI TEST");   // not repeated: it could be a password
  }
}

void read_serial() {
  static char line[32];
  static uint len = 0;
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\r') continue;
    if (c != '\n') {
      if (len < sizeof line - 1) line[len++] = c;
      continue;
    }
    line[len] = 0;
    if (len) command(line);
    len = 0;
  }
}

void setup1() {
  if (F_CPU != 150000000) die("built for the wrong clock: build with freq=150");
  face.not_set(frames[0]);
  start_picture();
}

void loop1() {
  static uint32_t last = UINT32_MAX;
  static int last_view = -1;
  read_serial();
  uint64_t now = time_us_64();
  Clock::Source source;
  uint32_t s, since;
  {
    ClockLock l;
    source = the_clock.source;
    s = the_clock.second_of_day(now);
    since = (now - synced_us) / 1000000;
  }
  uint32_t up = now / 1000000, tick = source == Clock::NOT_SET ? up : s;
  View view = choose_view(picked, source != Clock::NOT_SET, net_state == Brain::SETUP, net_phones, up);
  bool moving = view == VIEW_GLOBE || view == VIEW_TESSERACT;
  if (tick == last && view == last_view && !moving) return;
  bool new_second = tick != last;
  last = tick;
  last_view = view;
  redraw(view, s);
  if (!new_second) return;
  check_picture();
  status(source, s, since);
}
