/* Software sender around the replay core (SPEC 14.7, 15).

   Reads a replay stream, sends every packet on two multicast lines with seeded faults, and
   matches the replies. Which packets go out is decided by irr_fault_plan; this file holds
   the pacing loop, the heartbeats and the end of the session. */
#include "irr_replay.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

enum {
  DATA_PORT = 30777,
  REPLY_PORT = 30778,
  RING = 1024,       /* tracker entries, and the largest window */
  HISTORY = 256,     /* packets kept for delayed sending; max_delay is at most 255 */
  PLAN_CAP = 2 * HISTORY,
  WARM_UP_WINDOW = 64,
  END_PACKETS = 3
};
enum { EXIT_FAILED = 1, EXIT_TRUNCATED = 4, EXIT_GAP = 5, EXIT_WRONG_HASH = 6 };

static const uint64_t MS = 1000000;
static const uint64_t NEVER = UINT64_MAX;
static const char *const GROUP[2] = {"239.192.77.1", "239.192.77.2"};

enum pace_mode { PACE_WINDOW, PACE_RECORDED, PACE_FIXED };

typedef struct {
  const char *input, *if_addr, *pace_text, *out;
  enum pace_mode mode;
  uint32_t window, num, den, pps;
  uint64_t cap_ns;
  irr_fault_cfg faults;
} options;

typedef struct {
  uint64_t datagrams, bytes, heartbeats, end_packets, dropped, copied, delayed;
} line_counts;

typedef struct {
  options opt;
  int in_fd, send_fd, reply_fd;
  int started; /* the session is known, so heartbeats can be built */
  struct sockaddr_in group[2];
  uint8_t session[10];

  /* input */
  uint8_t in[1 << 16];
  size_t in_len, in_pos;

  /* sending */
  uint8_t packet[HISTORY][IRR_MAX_PAYLOAD];
  size_t packet_len[HISTORY];
  uint64_t packets, messages, warm_up, first_seq, next_seq;
  uint64_t last_tx[2];
  line_counts line[2];

  /* replies */
  irr_sent ring[RING];
  irr_tracker tracker;
  irr_hist hist;
  uint64_t window_seq[RING]; /* last sequence numbers still open for window pacing */
  uint32_t window_head, window_count;
  uint64_t last_reply, malformed, overlapping, reply_timeout;
  int gap_flag, reject_flag, end_seen, end_reply_missing;

  /* sequence numbers that no reply covered */
  uint64_t covered; /* first sequence number not yet covered or reported missing */
  uint64_t (*missing)[2];
  size_t missing_len, missing_cap;
  uint64_t missing_messages;
} sender;

static _Noreturn void fail(const char *what) {
  fprintf(stderr, "irr_send: %s: %s\n", what, strerror(errno));
  exit(EXIT_FAILED);
}

static _Noreturn void die(const char *message) {
  fprintf(stderr, "irr_send: %s\n", message);
  exit(EXIT_FAILED);
}

static _Noreturn void usage(const char *message) {
  fprintf(stderr,
          "irr_send: %s\n"
          "usage: irr_send --input FILE|- --if ADDR [--pace window:W|recorded:NUM/DEN:CAP_US|fixed:PPS]\n"
          "  [--seed N] [--drop-a PPM] [--drop-b PPM] [--dup-a PPM] [--dup-b PPM]\n"
          "  [--delay-a PPM] [--delay-b PPM] [--max-delay N] [--disjoint] [--out FILE]\n",
          message);
  exit(EXIT_FAILED);
}

static uint64_t now_ns(void) {
  struct timespec t;
  if (clock_gettime(CLOCK_MONOTONIC, &t) != 0) fail("clock_gettime");
  return (uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec;
}

/* ---- arguments ---- */

/* Reads digits up to `stop` and returns what follows it; NULL if that is not what is there. */
static const char *number(const char *s, char stop, uint64_t max, uint64_t *out) {
  uint64_t v = 0;
  if (*s < '0' || *s > '9') return NULL;
  for (; *s >= '0' && *s <= '9'; s++) {
    uint64_t digit = (uint64_t)(*s - '0');
    if (v > (max - digit) / 10) return NULL;
    v = v * 10 + digit;
  }
  if (*s != stop) return NULL;
  *out = v;
  return stop == '\0' ? s : s + 1;
}

static void parse_pace(options *o) {
  const char *s = o->pace_text;
  uint64_t a = 0, b = 0, c = 0;
  if (strncmp(s, "window:", 7) == 0 && number(s + 7, '\0', RING, &a) && a >= 1) {
    o->mode = PACE_WINDOW;
    o->window = (uint32_t)a;
    return;
  }
  if (strncmp(s, "fixed:", 6) == 0 && number(s + 6, '\0', 10000000, &a) && a >= 1) {
    o->mode = PACE_FIXED;
    o->pps = (uint32_t)a;
    return;
  }
  if (strncmp(s, "recorded:", 9) == 0 && (s = number(s + 9, '/', UINT32_MAX, &a)) != NULL &&
      (s = number(s, ':', UINT32_MAX, &b)) != NULL &&
      number(s, '\0', UINT64_MAX / 1000, &c) != NULL && a >= 1 && b >= 1) {
    o->mode = PACE_RECORDED;
    o->num = (uint32_t)a;
    o->den = (uint32_t)b;
    o->cap_ns = c * 1000;
    return;
  }
  usage("--pace is window:W (1 to 1024), recorded:NUM/DEN:CAP_US or fixed:PPS");
}

static void parse_options(int argc, char **argv, options *o) {
  *o = (options){.pace_text = "window:64"};
  o->faults.max_delay = 4;
  struct {
    const char *name;
    uint32_t *value;
  } rates[] = {
      {"--drop-a", &o->faults.drop_ppm[0]},   {"--drop-b", &o->faults.drop_ppm[1]},
      {"--dup-a", &o->faults.dup_ppm[0]},     {"--dup-b", &o->faults.dup_ppm[1]},
      {"--delay-a", &o->faults.delay_ppm[0]}, {"--delay-b", &o->faults.delay_ppm[1]},
  };
  for (int i = 1; i < argc; i++) {
    const char *name = argv[i];
    if (strcmp(name, "--disjoint") == 0) {
      o->faults.disjoint = 1;
      continue;
    }
    if (i + 1 == argc) usage("an option is unknown or its value is missing");
    const char *value = argv[++i];
    uint64_t n = 0;
    if (strcmp(name, "--input") == 0) {
      o->input = value;
    } else if (strcmp(name, "--if") == 0) {
      o->if_addr = value;
    } else if (strcmp(name, "--pace") == 0) {
      o->pace_text = value;
    } else if (strcmp(name, "--out") == 0) {
      o->out = value;
    } else if (strcmp(name, "--seed") == 0) {
      if (!number(value, '\0', UINT64_MAX, &o->faults.seed)) usage("--seed is a number below 2^64");
    } else if (strcmp(name, "--max-delay") == 0) {
      if (!number(value, '\0', 255, &n)) usage("--max-delay is 0 to 255");
      o->faults.max_delay = (uint32_t)n;
    } else {
      size_t k = 0, count = sizeof rates / sizeof rates[0];
      while (k < count && strcmp(name, rates[k].name) != 0) k++;
      if (k == count) usage("unknown option");
      if (!number(value, '\0', 999999, &n)) usage("a rate is 0 to 999999 ppm");
      *rates[k].value = (uint32_t)n;
    }
  }
  if (o->input == NULL || o->if_addr == NULL) usage("--input and --if are needed");
  parse_pace(o);
}

/* ---- sockets ---- */

static void open_sockets(sender *s) {
  struct in_addr local;
  if (inet_pton(AF_INET, s->opt.if_addr, &local) != 1) usage("--if is an IPv4 address");

  s->send_fd = socket(AF_INET, SOCK_DGRAM, 0);
  if (s->send_fd < 0) fail("socket");
  if (setsockopt(s->send_fd, IPPROTO_IP, IP_MULTICAST_IF, &local, sizeof local) != 0)
    fail("IP_MULTICAST_IF");
  unsigned char ttl = 1, loop = 0;
  if (setsockopt(s->send_fd, IPPROTO_IP, IP_MULTICAST_TTL, &ttl, sizeof ttl) != 0)
    fail("IP_MULTICAST_TTL");
  if (setsockopt(s->send_fd, IPPROTO_IP, IP_MULTICAST_LOOP, &loop, sizeof loop) != 0)
    fail("IP_MULTICAST_LOOP");
  for (int line = 0; line < 2; line++) {
    s->group[line] = (struct sockaddr_in){.sin_family = AF_INET, .sin_port = htons(DATA_PORT)};
    if (inet_pton(AF_INET, GROUP[line], &s->group[line].sin_addr) != 1) die("bad group address");
  }

  s->reply_fd = socket(AF_INET, SOCK_DGRAM, 0);
  if (s->reply_fd < 0) fail("socket");
  int size = 1 << 20; /* asked for, not needed: the kernel may give less */
  if (setsockopt(s->reply_fd, SOL_SOCKET, SO_RCVBUF, &size, sizeof size) != 0) fail("SO_RCVBUF");
  struct sockaddr_in at = {.sin_family = AF_INET, .sin_port = htons(REPLY_PORT), .sin_addr = local};
  if (bind(s->reply_fd, (const struct sockaddr *)&at, sizeof at) != 0) fail("bind the reply port");
  int flags = fcntl(s->reply_fd, F_GETFL);
  if (flags < 0 || fcntl(s->reply_fd, F_SETFL, flags | O_NONBLOCK) != 0) fail("fcntl");
}

/* A packet that cannot be sent would falsify the prediction, so it ends the run. */
static void transmit(sender *s, int line, const uint8_t *data, size_t len) {
  ssize_t n;
  do {
    n = sendto(s->send_fd, data, len, 0, (const struct sockaddr *)&s->group[line],
               sizeof s->group[line]);
  } while (n < 0 && errno == EINTR);
  if (n < 0) fail("sendto");
  s->last_tx[line] = now_ns();
}

/* ---- replies ---- */

static void add_missing(sender *s, uint64_t first, uint64_t last) {
  if (s->missing_len == s->missing_cap) {
    s->missing_cap = s->missing_cap == 0 ? 64 : 2 * s->missing_cap;
    void *grown = realloc(s->missing, s->missing_cap * sizeof *s->missing);
    if (grown == NULL) fail("realloc");
    s->missing = grown;
  }
  s->missing[s->missing_len][0] = first;
  s->missing[s->missing_len][1] = last;
  s->missing_len++;
  s->missing_messages += last - first + 1;
}

/* Replies come in sequence order, one per run, so the holes between them are what the
   receiver did not deliver. A lost reply would show as a hole too. */
static void cover(sender *s, const irr_reply *r) {
  uint64_t first = r->last_seq - r->count + 1;
  if (r->count == 0 || r->last_seq < r->count || first < s->covered) {
    s->overlapping++;
    return;
  }
  if (first > s->covered) add_missing(s, s->covered, first - 1);
  s->covered = r->last_seq + 1;
}

static void on_reply(sender *s, const uint8_t *data, size_t len, uint64_t now) {
  irr_reply r;
  if (irr_reply_decode(data, len, &r) != 0) {
    s->malformed++;
    return;
  }
  s->last_reply = now;
  if ((r.flags & IRR_REPLY_GAP) != 0) s->gap_flag = 1;
  if ((r.flags & IRR_REPLY_REJECT) != 0) s->reject_flag = 1;
  if ((r.flags & IRR_REPLY_END) != 0) {
    s->end_seen = 1;
    return;
  }
  cover(s, &r);
  while (s->window_count > 0 && s->window_seq[s->window_head] <= r.last_seq) {
    s->window_head = (s->window_head + 1) % RING;
    s->window_count--;
  }
  irr_sent entry;
  if (irr_tracker_reply(&s->tracker, &r, &entry) == 1 && entry.timed)
    irr_hist_add(&s->hist, (now - entry.sent_at) / 1000);
}

static void drain_replies(sender *s) {
  for (;;) {
    uint8_t buf[64]; /* longer than a reply, so that a longer datagram is seen as malformed */
    ssize_t n = recv(s->reply_fd, buf, sizeof buf, 0);
    if (n < 0) {
      if (errno == EINTR) continue;
      if (errno == EAGAIN || errno == EWOULDBLOCK) return;
      fail("recv");
    }
    on_reply(s, buf, (size_t)n, now_ns());
  }
}

static void heartbeats(sender *s) {
  if (!s->started) return;
  uint64_t now = now_ns();
  for (int line = 0; line < 2; line++) {
    if (now - s->last_tx[line] < 100 * MS) continue;
    uint8_t buf[IRR_PACKET_HEADER_LEN];
    size_t len = irr_heartbeat_build(buf, sizeof buf, s->session, s->next_seq);
    transmit(s, line, buf, len);
    s->line[line].heartbeats++;
  }
}

/* Serves replies and heartbeats once. Waits until `deadline` at the latest, and no longer
   than until a reply comes or, with `input`, until the input can be read.
   Returns whether the input can be read. */
static int serve(sender *s, uint64_t deadline, int input) {
  heartbeats(s);
  uint64_t now = now_ns();
  if (deadline > now + 100 * MS) deadline = now + 100 * MS;
  for (int line = 0; s->started && line < 2; line++)
    if (s->last_tx[line] + 100 * MS < deadline) deadline = s->last_tx[line] + 100 * MS;
  /* poll counts in ms; the last one before a deadline is spent in turns that do not wait. */
  int timeout = deadline > now + MS ? (int)((deadline - now) / MS) : 0;
  struct pollfd fds[2] = {{.fd = s->reply_fd, .events = POLLIN}, {.fd = s->in_fd, .events = POLLIN}};
  int n = poll(fds, input ? 2 : 1, timeout);
  if (n < 0 && errno != EINTR) fail("poll");
  drain_replies(s);
  return n > 0 && input && fds[1].revents != 0;
}

/* ---- input ---- */

/* Makes at least `need` bytes available, or returns 0 at the end of the input. */
static int fill(sender *s, size_t need) {
  if (s->in_pos > 0 && s->in_len - s->in_pos < need) {
    memmove(s->in, s->in + s->in_pos, s->in_len - s->in_pos);
    s->in_len -= s->in_pos;
    s->in_pos = 0;
  }
  while (s->in_len - s->in_pos < need) {
    while (!serve(s, NEVER, 1)) {
    }
    if (s->in_len >= sizeof s->in) die("the input buffer is too small for a record");
    ssize_t n = read(s->in_fd, s->in + s->in_len, sizeof s->in - s->in_len);
    if (n < 0 && errno != EINTR) fail("read the input");
    if (n == 0) return 0;
    if (n > 0) s->in_len += (size_t)n;
  }
  return 1;
}

static _Noreturn void truncated(void) {
  fprintf(stderr, "irr_send: the replay stream ends early\n");
  exit(EXIT_TRUNCATED);
}

/* The 32-byte header of SPEC 14.1. */
static void read_file_header(sender *s) {
  if (!fill(s, IRR_FILE_HEADER_LEN)) truncated();
  const uint8_t *h = s->in + s->in_pos;
  if (memcmp(h, "IRRPLAY1", 8) != 0) die("the input is not a replay stream");
  memcpy(s->session, h + 8, 10);
  uint64_t first = 0;
  for (int i = 0; i < 8; i++) first = first << 8 | h[24 + i];
  s->first_seq = s->next_seq = s->covered = first;
  s->in_pos += IRR_FILE_HEADER_LEN;
}

static void read_record(sender *s, irr_record *r) {
  size_t need = IRR_RECORD_HEADER_LEN;
  for (;;) {
    if (!fill(s, need)) truncated();
    int used = irr_record_decode(s->in + s->in_pos, s->in_len - s->in_pos, r);
    if (used < 0) die("a record of the replay stream is malformed");
    if (used > 0) {
      s->in_pos += (size_t)used;
      return;
    }
    need = s->in_len - s->in_pos + 1; /* a short record must not wait for a full-sized one */
  }
}

/* ---- pacing and sending ---- */

static void wait_for_window(sender *s, uint32_t window) {
  uint64_t since = now_ns();
  while (s->window_count >= window) {
    uint64_t from = s->last_reply > since ? s->last_reply : since;
    if (now_ns() >= from + 200 * MS) {
      s->reply_timeout++;
      s->window_head = (s->window_head + 1) % RING;
      s->window_count--;
      since = now_ns();
    } else {
      serve(s, from + 200 * MS, 0);
    }
  }
}

static void wait_until(sender *s, uint64_t due) {
  while (now_ns() < due) serve(s, due, 0);
}

static void send_indices(sender *s, int line, const uint64_t *index, uint32_t n) {
  for (uint32_t k = 0; k < n; k++) {
    size_t at = (size_t)(index[k] % HISTORY);
    transmit(s, line, s->packet[at], s->packet_len[at]);
    s->line[line].datagrams++;
    s->line[line].bytes += s->packet_len[at];
  }
}

static void send_packet(sender *s, const irr_record *r) {
  uint64_t i = s->packets;
  size_t at = (size_t)(i % HISTORY);
  s->packet_len[at] = irr_packet_build(s->packet[at], sizeof s->packet[at], s->session, r);
  if (s->packet_len[at] == 0) die("a record of the replay stream does not fit into a packet");

  uint64_t plan[2][PLAN_CAP];
  uint32_t planned[2];
  int any_fault = 0;
  for (uint32_t line = 0; line < 2; line++) {
    irr_fault f = irr_fault_decide(&s->opt.faults, line, i);
    s->line[line].dropped += f.drop;
    s->line[line].copied += f.dup;
    s->line[line].delayed += f.delay != 0;
    any_fault |= f.drop | f.dup | f.delay;
    planned[line] = irr_fault_plan(&s->opt.faults, line, i, plan[line], PLAN_CAP);
  }

  uint64_t last_seq = r->first_seq + r->msg_count - 1;
  int warm = (r->flags & IRR_RECORD_WARM_UP) != 0;
  /* The window mode waits for the receiver, so nothing sent in it may be timed (14.7). */
  irr_sent entry = {.last_seq = last_seq,
                    .expected_hash = r->expected_hash,
                    .payload_len = (uint16_t)s->packet_len[at],
                    .hash_valid = (r->flags & IRR_RECORD_HASH_VALID) != 0,
                    .timed = !warm && !any_fault && s->opt.mode != PACE_WINDOW};
  if (s->window_count == RING) { /* only without a window: keep the newest */
    s->window_head = (s->window_head + 1) % RING;
    s->window_count--;
  }
  s->window_seq[(s->window_head + s->window_count) % RING] = last_seq;
  s->window_count++;
  s->packets++;
  s->messages += r->msg_count;
  s->warm_up += (uint64_t)warm;
  s->next_seq = last_seq + 1;

  entry.sent_at = now_ns();
  irr_tracker_sent(&s->tracker, &entry);
  for (int line = 0; line < 2; line++) send_indices(s, line, plan[line], planned[line]);
}

static void run(sender *s) {
  irr_schedule schedule;
  irr_schedule_init(&schedule, s->opt.num ? s->opt.num : 1, s->opt.den ? s->opt.den : 1,
                    s->opt.cap_ns);
  uint64_t base = 0, timed = 0; /* the clock starts with the first packet that is not warm-up */

  irr_record r;
  for (read_record(s, &r); r.msg_count != IRR_COUNT_END; read_record(s, &r)) {
    if (r.first_seq != s->next_seq || r.first_seq > UINT64_MAX - r.msg_count)
      die("the sequence numbers of the replay stream do not follow each other");
    drain_replies(s);
    if ((r.flags & IRR_RECORD_WARM_UP) != 0) {
      wait_for_window(s, WARM_UP_WINDOW);
    } else if (s->opt.mode == PACE_WINDOW) {
      wait_for_window(s, s->opt.window);
    } else {
      if (timed == 0) base = now_ns();
      uint64_t due = s->opt.mode == PACE_RECORDED
                         ? irr_schedule_due(&schedule, r.ts_ns)
                         : timed / s->opt.pps * 1000000000u + timed % s->opt.pps * 1000000000u / s->opt.pps;
      timed++;
      wait_until(s, base + due);
    }
    heartbeats(s);
    send_packet(s, &r);
  }
  if (r.first_seq != s->next_seq) die("the end record does not follow the last packet");

  for (int line = 0; line < 2; line++) {
    uint64_t rest[PLAN_CAP];
    uint32_t n = irr_fault_flush(&s->opt.faults, (uint32_t)line, s->packets, rest, PLAN_CAP);
    send_indices(s, line, rest, n);
  }
  uint8_t end[IRR_PACKET_HEADER_LEN];
  size_t len = irr_packet_build(end, sizeof end, s->session, &r);
  uint64_t sent = 0;
  for (int k = 0; k < END_PACKETS; k++) {
    if (k > 0) wait_until(s, sent + 10 * MS);
    for (int line = 0; line < 2; line++) {
      transmit(s, line, end, len);
      s->line[line].end_packets++;
    }
    sent = now_ns();
  }
  while (!s->end_seen && now_ns() < sent + 1000 * MS) serve(s, sent + 1000 * MS, 0);
  s->end_reply_missing = !s->end_seen;
  if (s->covered < s->next_seq) add_missing(s, s->covered, s->next_seq - 1);
}

/* ---- result ---- */

static void print_text(FILE *f, const char *key, const char *value) {
  fprintf(f, "\"%s\": \"", key);
  for (; *value != '\0'; value++) {
    if (*value == '"' || *value == '\\')
      fprintf(f, "\\%c", *value);
    else if ((unsigned char)*value < 32)
      fprintf(f, "\\u%04x", (unsigned)*value);
    else
      fputc(*value, f);
  }
  fputs("\",\n", f);
}

static void print_percentile(FILE *f, const sender *s, const char *name, uint32_t p10000) {
  uint32_t us = 0;
  int got = irr_hist_percentile(&s->hist, p10000, &us);
  if (got == 1)
    fprintf(f, ", \"%s\": %" PRIu32, name, us);
  else
    fprintf(f, ", \"%s\": %s", name, got == 0 ? "\"over 4095\"" : "null");
}

static void print_result(const sender *s, FILE *f) {
  const irr_fault_cfg *c = &s->opt.faults;
  const irr_tracker *t = &s->tracker;
  fputs("{\n", f);
  print_text(f, "pace", s->opt.pace_text);
  fprintf(f, "\"seed\": %" PRIu64 ", \"disjoint\": %s, \"max_delay\": %" PRIu32 ",\n", c->seed,
          c->disjoint ? "true" : "false", c->max_delay);
  fprintf(f, "\"first_seq\": %" PRIu64 ", \"packets\": %" PRIu64 ", \"messages\": %" PRIu64
             ", \"warm_up_packets\": %" PRIu64 ",\n",
          s->first_seq, s->packets, s->messages, s->warm_up);
  for (int line = 0; line < 2; line++) {
    const line_counts *l = &s->line[line];
    fprintf(f, "\"line_%c\": {\"drop_ppm\": %" PRIu32 ", \"dup_ppm\": %" PRIu32 ", \"delay_ppm\": %" PRIu32
               ", \"dropped\": %" PRIu64 ", \"copied\": %" PRIu64 ", \"delayed\": %" PRIu64
               ", \"datagrams\": %" PRIu64 ", \"bytes\": %" PRIu64 ", \"heartbeats\": %" PRIu64
               ", \"end_packets\": %" PRIu64 "},\n",
            'a' + line, c->drop_ppm[line], c->dup_ppm[line], c->delay_ppm[line], l->dropped,
            l->copied, l->delayed, l->datagrams, l->bytes, l->heartbeats, l->end_packets);
  }
  fprintf(f, "\"sent\": %" PRIu64 ", \"matched\": %" PRIu64 ", \"hash_ok\": %" PRIu64
             ", \"hash_bad\": %" PRIu64 ", \"hash_skipped\": %" PRIu64 ", \"no_reply\": %" PRIu64
             ", \"unknown_reply\": %" PRIu64 ",\n",
          t->sent, t->matched, t->hash_ok, t->hash_bad, t->hash_skipped, t->no_reply,
          t->unknown_reply);
  fprintf(f, "\"malformed_replies\": %" PRIu64 ", \"overlapping_replies\": %" PRIu64
             ", \"reply_timeout\": %" PRIu64 ", \"end_reply_missing\": %d,\n",
          s->malformed, s->overlapping, s->reply_timeout, s->end_reply_missing);
  fprintf(f, "\"gap_flag\": %s, \"reject_flag\": %s,\n", s->gap_flag ? "true" : "false",
          s->reject_flag ? "true" : "false");
  if (s->hist.n > 0) {
    fprintf(f, "\"send_to_reply_us\": {\"n\": %" PRIu64 ", \"overflow\": %" PRIu64, s->hist.n,
            s->hist.overflow);
    print_percentile(f, s, "p50", 5000);
    print_percentile(f, s, "p90", 9000);
    print_percentile(f, s, "p99", 9900);
    print_percentile(f, s, "p99.9", 9990);
    fprintf(f, ", \"max\": %" PRIu64 "},\n", s->hist.max);
  } else {
    fputs("\"send_to_reply_us\": null,\n", f);
  }
  fprintf(f, "\"missing_messages\": %" PRIu64 ",\n\"missing\": [", s->missing_messages);
  for (size_t i = 0; i < s->missing_len; i++)
    fprintf(f, "%s[%" PRIu64 ", %" PRIu64 "]", i == 0 ? "" : ", ", s->missing[i][0], s->missing[i][1]);
  fputs("]\n}\n", f);
}

int main(int argc, char **argv) {
  static sender s; /* zeroed, and too large for a stack */
  parse_options(argc, argv, &s.opt);
  s.in_fd = strcmp(s.opt.input, "-") == 0 ? STDIN_FILENO : open(s.opt.input, O_RDONLY);
  if (s.in_fd < 0) fail("open the input");
  FILE *out = s.opt.out == NULL ? stdout : fopen(s.opt.out, "w");
  if (out == NULL) fail("open the result file");
  irr_tracker_init(&s.tracker, s.ring, RING);
  open_sockets(&s);

  read_file_header(&s);
  s.last_tx[0] = s.last_tx[1] = now_ns();
  s.started = 1;
  run(&s);

  print_result(&s, out);
  if (fflush(out) != 0 || ferror(out)) fail("write the result");
  if (s.tracker.hash_bad > 0) return EXIT_WRONG_HASH;
  if (s.gap_flag) return EXIT_GAP;
  return 0;
}
