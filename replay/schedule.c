#include "irr_replay.h"

void irr_schedule_init(irr_schedule *s, uint32_t num, uint32_t den, uint64_t cap_ns) {
  *s = (irr_schedule){.cap_ns = cap_ns, .num = num, .den = den};
}

uint64_t irr_schedule_due(irr_schedule *s, uint64_t ts_ns) {
  if (!s->started) {
    s->started = 1;
    s->prev_ts = ts_ns;
  } else if (ts_ns < s->prev_ts) {
    s->backwards++;
  } else {
    uint64_t gap = ts_ns - s->prev_ts;
    if (s->cap_ns > 0 && gap > s->cap_ns) gap = s->cap_ns;
    s->acc_ns += gap;
    s->prev_ts = ts_ns;
  }
  /* acc * den need not fit in 64 bits (a day in ns is 47 bits), so divide first and
     bring the remainder in separately: it is below 2^32, and so is den. */
  return s->acc_ns / s->num * s->den + s->acc_ns % s->num * s->den / s->num;
}
