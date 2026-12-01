/* Replay core: packets, seeded faults, schedule, reply tracker, histogram (SPEC 13, 14).
   C11, no allocation, no operating-system calls, no globals. */
#ifndef IRR_REPLAY_H
#define IRR_REPLAY_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Sizes of SPEC 9.1, 13 and 14.1. */
enum {
  IRR_FILE_HEADER_LEN = 32,
  IRR_RECORD_HEADER_LEN = 32,
  IRR_PACKET_HEADER_LEN = 20,
  IRR_MAX_PAYLOAD = 1400,
  IRR_MAX_BODY = IRR_MAX_PAYLOAD - IRR_PACKET_HEADER_LEN,
  IRR_REPLY_LEN = 40,
  IRR_COUNT_END = 65535,
  IRR_HIST_BINS = 4096
};

/* Record flags (14.1) and reply flags (13). */
enum { IRR_RECORD_WARM_UP = 1, IRR_RECORD_HASH_VALID = 2 };
enum { IRR_REPLY_GAP = 1, IRR_REPLY_END = 2, IRR_REPLY_REJECT = 4, IRR_REPLY_ECHO = 8 };

uint64_t irr_mix64(uint64_t x);

/* ---- packet.c (14.1, 14.3) ---- */

typedef struct {
  uint64_t ts_ns, first_seq, expected_hash;
  uint16_t msg_count, body_len, flags;
  const uint8_t *body; /* points into the caller's buffer; NULL if body_len is 0 */
} irr_record;

/* > 0: bytes used; 0: need more bytes; < 0: malformed. */
int irr_record_decode(const uint8_t *buf, size_t len, irr_record *out);

/* Bytes written; 0 if it does not fit or the record is not a packet. */
size_t irr_packet_build(uint8_t *out, size_t cap, const uint8_t session[10], const irr_record *r);
size_t irr_heartbeat_build(uint8_t *out, size_t cap, const uint8_t session[10], uint64_t next_seq);

/* ---- faults.c (14.4) ---- */

typedef struct {
  uint64_t seed;
  uint32_t drop_ppm[2], dup_ppm[2], delay_ppm[2]; /* 0 to 999,999 */
  uint32_t max_delay;                             /* 0 to 255; 0: nothing is delayed */
  uint32_t disjoint;                              /* not 0: line B keeps what line A drops */
} irr_fault_cfg;

typedef struct {
  uint8_t drop, dup, delay; /* delay in packets, 0 = none */
} irr_fault;

irr_fault irr_fault_decide(const irr_fault_cfg *cfg, uint32_t line, uint64_t packet_index);

/* Packet indices to send on this line when packet i is handled, in order; a copy appears twice.
   Returns how many were written. The caller gives room for 2 * (max_delay + 1). */
uint32_t irr_fault_plan(const irr_fault_cfg *cfg, uint32_t line, uint64_t i, uint64_t *out,
                        uint32_t cap);
/* The same for what is still held after packets 0 to n-1. */
uint32_t irr_fault_flush(const irr_fault_cfg *cfg, uint32_t line, uint64_t n, uint64_t *out,
                         uint32_t cap);

/* ---- schedule.c (14.5) ---- */

typedef struct {
  uint64_t prev_ts, acc_ns, cap_ns;
  uint32_t num, den, started, backwards;
} irr_schedule;

void irr_schedule_init(irr_schedule *s, uint32_t num, uint32_t den, uint64_t cap_ns);
uint64_t irr_schedule_due(irr_schedule *s, uint64_t ts_ns); /* ns after the first packet */

/* ---- reply.c (13, 14.6) ---- */

typedef struct {
  uint8_t flags;
  uint16_t count;
  uint64_t last_seq, hash, live, inside_ns;
} irr_reply;

int irr_reply_decode(const uint8_t *buf, size_t len, irr_reply *out); /* 0 ok, < 0 malformed */

typedef struct {
  uint64_t last_seq, expected_hash, sent_at; /* sent_at in the caller's unit */
  uint16_t payload_len;
  uint8_t hash_valid, timed;
} irr_sent;

typedef struct {
  irr_sent *ring; /* storage belongs to the caller */
  uint32_t cap, head, count;
  uint64_t sent, matched, hash_ok, hash_bad, hash_skipped, no_reply, unknown_reply;
} irr_tracker;

void irr_tracker_init(irr_tracker *t, irr_sent *ring, uint32_t cap);
void irr_tracker_sent(irr_tracker *t, const irr_sent *s);
/* 1: matched, *out is the entry, T = now - out->sent_at is the caller's; 0: unknown. */
int irr_tracker_reply(irr_tracker *t, const irr_reply *r, irr_sent *out);

typedef struct {
  uint32_t bins[IRR_HIST_BINS];
  uint64_t n, overflow, max;
} irr_hist;

void irr_hist_add(irr_hist *h, uint64_t us);
/* 1: *us is the bin; 0: the rank falls in the overflow; < 0: the histogram is empty. */
int irr_hist_percentile(const irr_hist *h, uint32_t p10000, uint32_t *us);

#ifdef __cplusplus
}
#endif

#endif
