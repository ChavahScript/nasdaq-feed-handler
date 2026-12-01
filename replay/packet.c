#include "irr_replay.h"

#include <string.h>

static uint16_t load16(const uint8_t *p) {
  return (uint16_t)((uint32_t)p[0] << 8 | p[1]);
}

static uint64_t load64(const uint8_t *p) {
  uint64_t v = 0;
  for (int i = 0; i < 8; i++) v = v << 8 | p[i];
  return v;
}

int irr_record_decode(const uint8_t *buf, size_t len, irr_record *out) {
  if (len < IRR_RECORD_HEADER_LEN) return 0;
  irr_record r = {.ts_ns = load64(buf),
                  .first_seq = load64(buf + 8),
                  .expected_hash = load64(buf + 16),
                  .msg_count = load16(buf + 24),
                  .body_len = load16(buf + 26),
                  .flags = load16(buf + 28),
                  .body = NULL};
  /* Judged on the header alone: a bad record must not make the caller wait for its body. */
  if (r.msg_count == 0 || r.body_len > IRR_MAX_BODY) return -1;
  if (r.msg_count == IRR_COUNT_END && r.body_len != 0) return -1;
  size_t used = IRR_RECORD_HEADER_LEN + (size_t)r.body_len;
  if (len < used) return 0;
  if (r.body_len != 0) r.body = buf + IRR_RECORD_HEADER_LEN;
  *out = r;
  return (int)used;
}

static void put_header(uint8_t *out, const uint8_t session[10], uint64_t seq, uint16_t count) {
  memcpy(out, session, 10);
  for (int i = 0; i < 8; i++) out[10 + i] = (uint8_t)(seq >> (56 - 8 * i));
  out[18] = (uint8_t)(count >> 8);
  out[19] = (uint8_t)(count & 0xff);
}

size_t irr_packet_build(uint8_t *out, size_t cap, const uint8_t session[10], const irr_record *r) {
  if (r->msg_count == 0 || r->body_len > IRR_MAX_BODY) return 0;
  if (r->msg_count == IRR_COUNT_END && r->body_len != 0) return 0;
  size_t size = IRR_PACKET_HEADER_LEN + (size_t)r->body_len;
  if (cap < size) return 0;
  put_header(out, session, r->first_seq, r->msg_count);
  if (r->body_len != 0) memcpy(out + IRR_PACKET_HEADER_LEN, r->body, r->body_len);
  return size;
}

size_t irr_heartbeat_build(uint8_t *out, size_t cap, const uint8_t session[10], uint64_t next_seq) {
  if (cap < IRR_PACKET_HEADER_LEN) return 0;
  put_header(out, session, next_seq, 0);
  return IRR_PACKET_HEADER_LEN;
}
