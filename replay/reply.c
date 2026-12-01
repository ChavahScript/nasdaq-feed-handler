#include "irr_replay.h"

static uint64_t load_be(const uint8_t *p, int width) {
  uint64_t v = 0;
  for (int i = 0; i < width; i++) v = v << 8 | p[i];
  return v;
}

int irr_reply_decode(const uint8_t *buf, size_t len, irr_reply *out) {
  if (len != IRR_REPLY_LEN) return -1;
  if (load_be(buf, 4) != 0x49525231) return -1; /* IRR1 */
  if (buf[4] != 1) return -1;
  out->flags = buf[5];
  out->count = (uint16_t)load_be(buf + 6, 2);
  out->last_seq = load_be(buf + 8, 8);
  out->hash = load_be(buf + 16, 8);
  out->live = load_be(buf + 24, 8);
  out->inside_ns = load_be(buf + 32, 8);
  return 0;
}

void irr_tracker_init(irr_tracker *t, irr_sent *ring, uint32_t cap) {
  *t = (irr_tracker){.ring = ring, .cap = cap};
}

static uint32_t slot(const irr_tracker *t, uint32_t offset) {
  return (uint32_t)(((uint64_t)t->head + offset) % t->cap);
}

static void pop_oldest(irr_tracker *t, uint32_t n) {
  t->head = slot(t, n);
  t->count -= n;
}

void irr_tracker_sent(irr_tracker *t, const irr_sent *s) {
  t->sent++;
  if (t->count == t->cap) {
    t->no_reply++;
    pop_oldest(t, 1);
  }
  t->ring[slot(t, t->count)] = *s;
  t->count++;
}

int irr_tracker_reply(irr_tracker *t, const irr_reply *r, irr_sent *out) {
  uint32_t i = 0;
  while (i < t->count && t->ring[slot(t, i)].last_seq != r->last_seq) i++;
  if (i == t->count) {
    t->unknown_reply++;
    return 0;
  }
  *out = t->ring[slot(t, i)];
  /* Replies leave in sequence order (SPEC 13), so what is older will never be answered. */
  t->no_reply += i;
  pop_oldest(t, i + 1);
  t->matched++;
  if (!out->hash_valid || (r->flags & IRR_REPLY_GAP) != 0)
    t->hash_skipped++;
  else if (out->expected_hash == r->hash)
    t->hash_ok++;
  else
    t->hash_bad++;
  return 1;
}

void irr_hist_add(irr_hist *h, uint64_t us) {
  h->n++;
  if (us > h->max) h->max = us;
  if (us < IRR_HIST_BINS)
    h->bins[us]++;
  else
    h->overflow++;
}

int irr_hist_percentile(const irr_hist *h, uint32_t p10000, uint32_t *us) {
  if (h->n == 0) return -1;
  uint64_t k = (h->n * p10000 + 9999) / 10000;
  uint64_t seen = 0;
  for (uint32_t b = 0; b < IRR_HIST_BINS; b++) {
    seen += h->bins[b];
    if (seen >= k && seen > 0) { /* with p = 0 the rank is the smallest value */
      *us = b;
      return 1;
    }
  }
  return 0;
}
