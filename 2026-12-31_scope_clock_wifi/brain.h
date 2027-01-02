// Decides when to join the saved Wi-Fi, when to open the setup hotspot, and when to ask for the time.
// The radio itself is behind the Radio interface, so sim/ runs this same code against a pretend one.
//
// The flow follows the reading clock's:
//   JOINING  try the saved network for JOIN_MS. No luck: SETUP.
//   RUNNING  joined. Ask for the time, then again every hour. Network gone for LOST_MS: JOINING.
//   SETUP    the hotspot and its page are up. With a saved network, try that again every RETRY_MS
//            unless somebody is using the hotspot.
#pragma once
#include <stdint.h>
#include <strings.h>

struct Radio {
  virtual void join(bool test) = 0;            // may take a while; test: a made-up network that doesn't exist
  virtual bool online() = 0;                   // joined, with an address
  virtual void leave() = 0;
  virtual void open_hotspot() = 0;
  virtual void close_hotspot() = 0;
  virtual int phones() = 0;
  virtual void ask(int server) = 0;            // send a time question
  virtual bool answered() = 0;                 // true once, when a good answer has set the clock
  virtual uint64_t now_ms() = 0;
};

class Brain {
 public:
  enum State { STARTING, JOINING, RUNNING, SETUP };
  static const uint32_t JOIN_MS = 30000, LOST_MS = 60000, RETRY_MS = 180000, RESCAN_MS = 600000, PAGE_IDLE_MS = 600000;
  static const uint32_t ANSWER_MS = 2000, ASK_AGAIN_MS = 15000, ASK_AGAIN_MAX_MS = 300000, REFRESH_MS = 3600000, GOODBYE_MS = 1500;

  explicit Brain(Radio &r) : r_(r) {}
  State state = STARTING;
  bool has_saved = false, join_failed = false;
  int phones = 0;

  void begin(bool saved) {
    has_saved = saved;
    if (saved) join(false); else setup();
  }
  void page_used() { page_ms_ = r_.now_ms(); }
  // Called after the web page has answered; the change waits a moment so the phone gets its reply.
  void saved() { has_saved = true; join_failed = false; pending_ = JOIN; pending_ms_ = r_.now_ms(); }
  void cleared() { has_saved = false; join_failed = false; pending_ = OPEN; pending_ms_ = r_.now_ms(); }
  void test() { pending_ = TEST; pending_ms_ = r_.now_ms(); }

  void step() {
    uint64_t now = r_.now_ms();
    if (pending_ != NOTHING && now - pending_ms_ >= GOODBYE_MS) {
      Pending p = pending_;
      pending_ = NOTHING;
      if (p == OPEN && state == SETUP) return;                 // already there, and the page shows the change
      if (state == SETUP) r_.close_hotspot(); else r_.leave();
      if (p == OPEN) setup(); else join(p == TEST);
      return;
    }
    if (state == JOINING) {
      if (r_.online()) {
        state = RUNNING;
        join_failed = false;
        last_online_ms_ = next_ask_ms_ = now;
        asked_ = false;
        wait_ms_ = ASK_AGAIN_MS;
      } else if (now - since_ms_ >= JOIN_MS) {
        join_failed = true;
        r_.leave();
        setup();
      }
    } else if (state == RUNNING) {
      if (r_.online()) last_online_ms_ = now;
      else if (now - last_online_ms_ >= LOST_MS) { r_.leave(); join(false); return; }
      if (asked_ && r_.answered()) {
        asked_ = false;
        next_ask_ms_ = now + REFRESH_MS;
        wait_ms_ = ASK_AGAIN_MS;
      } else if (asked_ && now - asked_ms_ >= ANSWER_MS) {      // no answer: the other server, waiting longer each time
        asked_ = false;
        next_ask_ms_ = now + wait_ms_;
        wait_ms_ = wait_ms_ * 2 > ASK_AGAIN_MAX_MS ? ASK_AGAIN_MAX_MS : wait_ms_ * 2;
        server_++;
      } else if (!asked_ && now >= next_ask_ms_ && r_.online()) {
        r_.ask(server_ & 1);
        asked_ = true;
        asked_ms_ = r_.now_ms();
      }
    } else if (state == SETUP) {
      phones = r_.phones();
      if (phones == 0) { if (had_phone_) alone_ms_ = now; had_phone_ = false; }
      else had_phone_ = true;
      // A phone left behind on the hotspot must not stop the retries for ever.
      uint64_t used = page_ms_ > since_ms_ ? page_ms_ : since_ms_;
      bool idle = phones == 0 ? now - alone_ms_ >= (has_saved ? RETRY_MS : RESCAN_MS) : now - used >= PAGE_IDLE_MS;
      if (idle && pending_ == NOTHING) {
        r_.close_hotspot();
        if (has_saved) join(false); else setup();              // reopening looks for nearby networks again
      }
    }
  }

 private:
  enum Pending { NOTHING, JOIN, OPEN, TEST };
  Radio &r_;
  Pending pending_ = NOTHING;
  uint64_t pending_ms_ = 0, since_ms_ = 0, last_online_ms_ = 0, next_ask_ms_ = 0, asked_ms_ = 0, alone_ms_ = 0, page_ms_ = 0;
  uint32_t wait_ms_ = ASK_AGAIN_MS;
  int server_ = 0;
  bool asked_ = false, had_phone_ = false;

  void join(bool test) {
    state = JOINING;
    phones = 0;
    since_ms_ = r_.now_ms();
    r_.join(test);
  }
  void setup() {
    state = SETUP;
    phones = 0;
    had_phone_ = false;
    r_.open_hotspot();
    since_ms_ = alone_ms_ = r_.now_ms();
  }
};

// What the scope should show. The first four can be picked on the page.
enum View { VIEW_CLOCK, VIEW_GLOBE, VIEW_TESSERACT, VIEW_CSV, VIEW_NOT_SET, VIEW_JOIN_HOTSPOT, VIEW_OPEN_PAGE };
const int N_PICKS = 4;
const char *const PICK_NAMES[N_PICKS] = {"Clock", "Globe", "Tesseract", "CSV"};

// -1 if there is no such picture. Capitals don't matter.
inline int pick_from_name(const char *name) {
  for (int i = 0; i < N_PICKS; i++) if (!strcasecmp(name, PICK_NAMES[i])) return i;
  return -1;
}

// The pick is saved as one word, apart from the Wi-Fi record, so that record never has to change.
// Anything else in flash, such as what an older version left there, means the clock.
const uint32_t PICK_MAGIC = 0x53435600;
inline uint32_t pick_to_word(int pick) { return PICK_MAGIC + pick; }
inline int pick_from_word(uint32_t w) { return w - PICK_MAGIC < (uint32_t)N_PICKS ? (int)(w - PICK_MAGIC) : (int)VIEW_CLOCK; }

// up_s: seconds since power-up. With a good time and the hotspot up, the picked picture shows
// and the setup words take over for 5 seconds in every 30.
inline View choose_view(int pick, bool time_set, bool setup, int phones, uint32_t up_s) {
  View picture = pick == VIEW_CLOCK && !time_set ? VIEW_NOT_SET : (View)pick;
  if (!setup) return picture;
  if (phones > 0) return VIEW_OPEN_PAGE;
  if (time_set && up_s % 30 < 25) return picture;
  return VIEW_JOIN_HOTSPOT;
}
