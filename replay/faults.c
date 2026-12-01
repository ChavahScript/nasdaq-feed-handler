#include "irr_replay.h"

enum { KIND_DROP = 1, KIND_COPY = 2, KIND_DELAY = 3 };

uint64_t irr_mix64(uint64_t x) {
  x += UINT64_C(0x9E3779B97F4A7C15);
  x = (x ^ (x >> 30)) * UINT64_C(0xBF58476D1CE4E5B9);
  x = (x ^ (x >> 27)) * UINT64_C(0x94D049BB133111EB);
  return x ^ (x >> 31);
}

static uint64_t draw(uint64_t seed, uint32_t line, uint32_t kind, uint64_t i) {
  return irr_mix64(irr_mix64(irr_mix64(seed) ^ ((uint64_t)line * 256 + kind)) ^ i);
}

static int happens(uint64_t r, uint32_t ppm) {
  return (r >> 32) < ((uint64_t)ppm << 32) / 1000000;
}

static int drop_draw(const irr_fault_cfg *cfg, uint32_t line, uint64_t i) {
  return happens(draw(cfg->seed, line, KIND_DROP, i), cfg->drop_ppm[line]);
}

irr_fault irr_fault_decide(const irr_fault_cfg *cfg, uint32_t line, uint64_t packet_index) {
  irr_fault f = {0, 0, 0};
  if (drop_draw(cfg, line, packet_index) &&
      !(cfg->disjoint && line == 1 && drop_draw(cfg, 0, packet_index))) {
    f.drop = 1; /* a dropped packet is neither copied nor delayed */
    return f;
  }
  f.dup = happens(draw(cfg->seed, line, KIND_COPY, packet_index), cfg->dup_ppm[line]) ? 1 : 0;
  if (cfg->max_delay != 0) {
    uint64_t r = draw(cfg->seed, line, KIND_DELAY, packet_index);
    if (happens(r, cfg->delay_ppm[line])) f.delay = (uint8_t)(1 + (r & 0xffffffff) % cfg->max_delay);
  }
  return f;
}

/* Appends one packet, twice if it is copied, as far as there is room. */
static uint32_t put(uint64_t index, irr_fault f, uint64_t *out, uint32_t cap, uint32_t used) {
  for (int k = 0; k <= f.dup; k++)
    if (used < cap) out[used++] = index;
  return used;
}

uint32_t irr_fault_plan(const irr_fault_cfg *cfg, uint32_t line, uint64_t i, uint64_t *out,
                        uint32_t cap) {
  uint32_t used = 0;
  irr_fault self = irr_fault_decide(cfg, line, i);
  if (!self.drop && self.delay == 0) used = put(i, self, out, cap, used);
  /* The release points of earlier packets are drawn again, the oldest packet first. */
  for (uint64_t back = i < cfg->max_delay ? i : cfg->max_delay; back > 0; back--) {
    irr_fault f = irr_fault_decide(cfg, line, i - back);
    if (f.delay == back) used = put(i - back, f, out, cap, used);
  }
  return used;
}

uint32_t irr_fault_flush(const irr_fault_cfg *cfg, uint32_t line, uint64_t n, uint64_t *out,
                         uint32_t cap) {
  uint32_t used = 0;
  for (uint64_t back = n < cfg->max_delay ? n : cfg->max_delay; back > 0; back--) {
    irr_fault f = irr_fault_decide(cfg, line, n - back);
    if (f.delay >= back) used = put(n - back, f, out, cap, used);
  }
  return used;
}
