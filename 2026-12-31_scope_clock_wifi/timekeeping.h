// Time: zones and their daylight saving rules, reading a network time answer, and the clock itself.
// Nothing here touches hardware, so sim/ tests this same code on the Mac.
#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "zones.h"

const int64_t DAY_S = 86400;
const int64_t EARLIEST_UTC_S = 1798700400;     // 2026-12-31 07:00 UTC: no real answer can be older than this program

// Days since 1970 of a date.
inline int64_t days_from_date(int64_t y, int m, int d) {
  y -= m <= 2;
  int64_t era = y / 400;
  int yoe = (int)(y - era * 400), doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  return era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
}

inline int64_t year_of(int64_t utc_s) {
  int64_t y = 1970 + utc_s / 31556952;         // the average year, right to within one
  while (days_from_date(y + 1, 1, 1) * DAY_S <= utc_s) y++;
  while (days_from_date(y, 1, 1) * DAY_S > utc_s) y--;
  return y;
}

// A zone's rule, from text such as "EST5EDT,M3.2.0,M11.1.0": Eastern is 5 hours behind,
// with summer time from the 2nd Sunday of March to the 1st Sunday of November.
class Zone {
 public:
  bool known = false, has_dst = false;

  // By standard name, such as America/New_York. False if the clock doesn't know it.
  bool set(const char *name) {
    known = false;
    for (int i = 0; i < N_ZONES && !known; i++)
      if (!strcmp(name, ZONES[i].name)) known = parse(ZONE_RULES[ZONES[i].rule]);
    return known;
  }

  bool dst(int64_t utc_s) const {
    if (!has_dst) return false;
    int64_t y = year_of(utc_s + std_);
    int64_t on = change(on_, y) - std_, off = change(off_, y) - dst_;
    return on < off ? utc_s >= on && utc_s < off : !(utc_s >= off && utc_s < on);   // the second form is south of the equator
  }
  int32_t offset_s(int64_t utc_s) const { return dst(utc_s) ? dst_ : std_; }

 private:
  struct Change { int month, week, weekday; int32_t at_s; };
  int32_t std_ = 0, dst_ = 0;
  Change on_, off_;

  // Local seconds since 1970 of a change in year y. Week 5 means the last one of the month.
  static int64_t change(const Change &c, int64_t y) {
    int64_t first = days_from_date(y, c.month, 1);
    int64_t next = c.month == 12 ? days_from_date(y + 1, 1, 1) : days_from_date(y, c.month + 1, 1);
    int64_t d = first + (c.weekday - (int)((first + 4) % 7) + 7) % 7 + 7 * (c.week - 1);   // 1970-01-01 was a Thursday
    while (d >= next) d -= 7;
    return d * DAY_S + c.at_s;
  }

  static void skip_name(const char *&p) {
    if (*p == '<') { while (*p && *p != '>') p++; if (*p) p++; }
    else while ((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z')) p++;
  }
  static int32_t hours(const char *&p) {       // [-]h[:mm], in seconds
    bool minus = *p == '-';
    if (*p == '-' || *p == '+') p++;
    char *e;
    int32_t s = strtol(p, &e, 10) * 3600;
    if (*e == ':') s += strtol(e + 1, &e, 10) * 60;
    p = e;
    return minus ? -s : s;
  }
  static bool change_rule(const char *&p, Change *c) {
    if (p[0] != ',' || p[1] != 'M') return false;
    char *e;
    c->month = strtol(p + 2, &e, 10);
    if (*e != '.') return false;
    c->week = strtol(e + 1, &e, 10);
    if (*e != '.') return false;
    c->weekday = strtol(e + 1, &e, 10);
    p = e;
    c->at_s = 2 * 3600;
    if (*p == '/') c->at_s = hours(++p);
    return c->month >= 1 && c->month <= 12 && c->week >= 1 && c->week <= 5 && c->weekday >= 0 && c->weekday <= 6;
  }
  bool parse(const char *p) {
    has_dst = false;
    skip_name(p);
    std_ = dst_ = -hours(p);                   // the text counts hours behind, not ahead
    if (!*p) return true;
    skip_name(p);
    dst_ = std_ + 3600;
    if (*p != ',') dst_ = -hours(p);
    has_dst = change_rule(p, &on_) && change_rule(p, &off_) && !*p;
    return has_dst;
  }
};

// ---------- network time (SNTP) ----------
const int NTP_BYTES = 48;

inline void ntp_question(uint8_t *p, uint64_t cookie) {
  memset(p, 0, NTP_BYTES);
  p[0] = 0x23;                                 // version 4, client
  for (int i = 0; i < 8; i++) p[40 + i] = cookie >> (56 - 8 * i);
}

// Reads an answer. False unless it is a usable reply to this very question.
inline bool ntp_answer(const uint8_t *p, int len, uint64_t cookie, uint64_t asked_us, uint64_t got_us, int64_t *utc_us) {
  if (len < NTP_BYTES || got_us < asked_us || got_us - asked_us > 1000000) return false;   // slow answers are poor ones
  if ((p[0] & 7) != 4 || (p[0] >> 6) == 3 || p[1] == 0 || p[1] > 15) return false;         // not a server, or not in sync itself
  uint64_t back = 0, sent = 0;
  for (int i = 0; i < 8; i++) { back = back << 8 | p[24 + i]; sent = sent << 8 | p[40 + i]; }
  if (back != cookie || sent == 0) return false;
  // 32 bits of seconds since 1900 start over in 2036: take the moment from 2026 on that fits.
  uint32_t low = (uint32_t)(sent >> 32) - 2208988800u;
  int64_t s = EARLIEST_UTC_S + (uint32_t)(low - (uint32_t)EARLIEST_UTC_S);
  if (s > EARLIEST_UTC_S + 100LL * 366 * DAY_S) return false;   // before this program was written, or nonsense
  *utc_us = s * 1000000 + (int64_t)(((sent & 0xffffffff) * 1000000) >> 32) + (int64_t)(got_us - asked_us) / 2;
  return true;
}

// ---------- the clock ----------
class Clock {
 public:
  enum Source { NOT_SET, FROM_MAC, FROM_NETWORK };
  Source source = NOT_SET;
  Zone zone;                                   // must be known before set_utc()

  // The Mac sends its own local time of day.
  void set_local(int second_of_day, uint64_t now_us) {
    base_us_ = second_of_day * 1000000LL - (int64_t)now_us;
    source = FROM_MAC;
  }
  void set_utc(int64_t utc_us, uint64_t at_us) {
    base_us_ = utc_us - (int64_t)at_us;
    source = FROM_NETWORK;
  }
  // Local seconds since midnight, 0 to 86399.
  uint32_t second_of_day(uint64_t now_us) const {
    int64_t t = base_us_ + (int64_t)now_us, s = t / 1000000 - (t % 1000000 < 0);
    if (source == FROM_NETWORK) s += zone.offset_s(s);
    return (uint32_t)(((s % DAY_S) + DAY_S) % DAY_S);
  }
  bool dst(uint64_t now_us) const { return source == FROM_NETWORK && zone.dst((base_us_ + (int64_t)now_us) / 1000000); }

 private:
  int64_t base_us_ = 0;
};
