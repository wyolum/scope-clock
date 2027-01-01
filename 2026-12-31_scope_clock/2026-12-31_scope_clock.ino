// An analog clock for an oscilloscope in XY mode, on a Raspberry Pi Pico 2 W.
//
//   GP16 (pin 21) = X, through two RC stages to scope CH1
//   GP17 (pin 22) = Y, through two RC stages to scope CH2
//   GND  (pin 23) = both probe grounds
//   Each stage: 220 ohm in series, then 100 nF to ground.
//
// The two pins are the two halves of one PWM slice, so X and Y always change
// together. DMA feeds it one point per PWM period, with no help from the CPU, so
// the picture can't stutter. The drawing itself is in face.h.
//
// Serial: the clock says "SCOPE CLOCK ..." once a second.
//   SET hh:mm:ss    set the time (set_time.py does this from the Mac's clock)
// Until then it says so, and the face shows a big X and no hands.
// The time is lost when the power goes off.
//
// Build: arduino-cli compile -b rp2040:rp2040:rpipico2w:freq=150 .

#include <initializer_list>
#include "hardware/dma.h"
#include "hardware/gpio.h"
#include "hardware/pwm.h"
#include "face.h"

const uint PIN_X = 16, PIN_Y = 17;     // must be channels A and B of one slice
const uint32_t DAY_S = 86400;

Face face;
uint32_t frames[2][FRAME_SAMPLES];
const uint32_t *volatile next_frame = frames[0];   // DMA reads this at the end of every frame
int shown = 0;
int dma_data = -1, dma_ctrl = -1;

bool time_set = false;
uint64_t midnight_us = 0;              // time_us_64() at the last midnight, may wrap below 0
char line_in[32];
uint line_len = 0;

// Never fail quietly: stop, and say what is wrong over and over.
void die(const char *what) {
  while (true) {
    Serial.printf("SCOPE CLOCK STOPPED: %s\n", what);
    delay(1000);
  }
}

uint32_t now_s() {                     // in [0, DAY_S)
  return (uint32_t)((time_us_64() - midnight_us) / 1000000) % DAY_S;
}

// Draw into the buffer that isn't on screen, then swap at the end of a frame.
void redraw() {
  static uint64_t swapped_us = 0;
  while (time_us_64() - swapped_us < 45000) {}     // let DMA leave the old buffer: over 2 frames
  int spare = 1 - shown;
  if (time_set) face.clock(now_s(), frames[spare]);
  else face.not_set(frames[spare]);
  if (!face.complete()) die("the drawing has too many pieces");
  __dmb();
  next_frame = frames[spare];
  shown = spare;
  swapped_us = time_us_64();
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
  dma_channel_config d = dma_channel_get_default_config(dma_data);
  channel_config_set_transfer_data_size(&d, DMA_SIZE_32);
  channel_config_set_read_increment(&d, true);
  channel_config_set_write_increment(&d, false);
  channel_config_set_dreq(&d, pwm_get_dreq(slice));
  channel_config_set_chain_to(&d, dma_ctrl);
  dma_channel_configure(dma_data, &d, &pwm_hw->slice[slice].cc, frames[0], FRAME_SAMPLES, false);

  // Ctrl: point data at next_frame and start it again.
  dma_channel_config c = dma_channel_get_default_config(dma_ctrl);
  channel_config_set_transfer_data_size(&c, DMA_SIZE_32);
  channel_config_set_read_increment(&c, false);
  channel_config_set_write_increment(&c, false);
  dma_channel_configure(dma_ctrl, &c, &dma_hw->ch[dma_data].al3_read_addr_trig, &next_frame, 1, true);
  pwm_set_enabled(slice, true);
}

void check_picture() {
  uint32_t a = dma_hw->ch[dma_data].read_addr;
  delayMicroseconds(500);              // about 146 points
  if (dma_hw->ch[dma_data].read_addr == a) die("the picture DMA has stopped");
}

void status() {
  if (!time_set) {
    Serial.println("SCOPE CLOCK: TIME NOT SET. Send SET hh:mm:ss, or run set_time.py on the Mac.");
    return;
  }
  uint32_t s = now_s();
  Serial.printf("SCOPE CLOCK %02lu:%02lu:%02lu\n", s / 3600, s / 60 % 60, s % 60);
}

void command(const char *text) {
  uint h, m, s;
  char extra;
  if (sscanf(text, "SET %2u:%2u:%2u%c", &h, &m, &s, &extra) != 3 || h > 23 || m > 59 || s > 59) {
    Serial.printf("SCOPE CLOCK: didn't understand \"%s\". Use SET hh:mm:ss\n", text);
    return;
  }
  midnight_us = time_us_64() - (uint64_t)(h * 3600 + m * 60 + s) * 1000000;
  time_set = true;
  Serial.printf("SCOPE CLOCK OK, set to %02u:%02u:%02u\n", h, m, s);
}

void read_serial() {
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\r') continue;
    if (c != '\n') {
      if (line_len < sizeof line_in - 1) line_in[line_len++] = c;
      continue;
    }
    line_in[line_len] = 0;
    if (line_len) command(line_in);
    line_len = 0;
  }
}

void setup() {
  Serial.begin(115200);
  if (F_CPU != 150000000) die("built for the wrong clock: build with freq=150");
  face.not_set(frames[0]);
  start_picture();
}

void loop() {
  static uint32_t last = UINT32_MAX;
  static bool was_set = false;
  read_serial();
  uint32_t s = time_set ? now_s() : (uint32_t)(time_us_64() / 1000000);
  if (s == last && was_set == time_set) return;
  last = s;
  was_set = time_set;
  redraw();
  check_picture();
  status();
}
