// T2.11 to T2.27c and T2.29 to T2.31: the A/B arbiter (TESTING 4.2 and 4.3, SPEC 10).
#include <gtest/gtest.h>

#include <cstdint>
#include <set>
#include <string>
#include <vector>

#include "support/arbiter_model.hpp"
#include "support/rng.hpp"

namespace irrtest {
namespace {

using irr::ArbiterConfig;
using irr::ArbiterCounters;
using irr::mold::PacketKind;

constexpr std::uint64_t kMs = 1'000'000;
constexpr unsigned kA = 0;
constexpr unsigned kB = 1;

// ---- scenarios in the notation of TESTING 4.2 ----

class Scenario {
 public:
  explicit Scenario(const ArbiterConfig& c = {}) : arbiter_(c, sink_), model_(c) {}

  Scenario& A(std::uint64_t s, std::uint16_t n, std::uint64_t ms = 0, char session = 'S') {
    return put(kA, ms, {PacketKind::Data, s, n, session});
  }
  Scenario& B(std::uint64_t s, std::uint16_t n, std::uint64_t ms = 0, char session = 'S') {
    return put(kB, ms, {PacketKind::Data, s, n, session});
  }
  Scenario& hb(unsigned line, std::uint64_t s, std::uint64_t ms = 0) {
    return put(line, ms, {PacketKind::Heartbeat, s, 0, 'S'});
  }
  Scenario& end(unsigned line, std::uint64_t s, std::uint64_t ms = 0) {
    return put(line, ms, {PacketKind::EndOfSession, s, 0, 'S'});
  }
  Scenario& tick(std::uint64_t ms) {
    arbiter_.on_tick(ms * kMs);
    model_.tick(ms * kMs);
    return *this;
  }

  // Counters that are not set in `want` must be 0; runs, messages, gaps and missing follow from the events.
  void expect(const std::string& events, ArbiterCounters want, std::uint64_t next) {
    bool ended = false;
    for (const Ev& e : sink_.events) {
      if (e.what == 'r') {
        ++want.runs;
        want.messages += e.last - e.first + 1;
      } else if (e.what == 'g') {
        ++want.gaps;
        want.missing += e.last - e.first + 1;
      } else {
        ended = true;
      }
    }
    EXPECT_EQ(show(sink_.events), events);
    EXPECT_EQ(show(arbiter_.counters()), show(want));
    EXPECT_EQ(arbiter_.next_seq(), next);
    EXPECT_EQ(arbiter_.ended(), ended);
    EXPECT_TRUE(sink_.bytes_ok) << "a delivered byte differs from what was sent";
    // The model of R0 to R11 must agree with the table too, or the differential tests below mean nothing.
    EXPECT_EQ(show(model_.events), events) << "model";
    EXPECT_EQ(show(model_.n), show(want)) << "model";
  }

 private:
  Scenario& put(unsigned line, std::uint64_t ms, const Packet& p) {
    give(arbiter_, line, ms * kMs, p);
    model_.packet(line, ms * kMs, p);
    return *this;
  }
  RecordingSink sink_;
  irr::Arbiter arbiter_;
  ArbiterModel model_;
};

ArbiterConfig start_at(std::uint64_t s) {
  ArbiterConfig c;
  c.start_seq = s;
  return c;
}

TEST(Arbiter, T2_11_S1_Lossless) {
  Scenario s;
  s.A(1, 3).B(1, 3).A(4, 2, 1).B(4, 2, 1);
  s.expect("run 1-3; run 4-5", {.dup = 2}, 6);
}
TEST(Arbiter, T2_12_S2_OtherLineFirst) {
  Scenario s;
  s.A(1, 3).B(1, 3).B(4, 2).A(6, 1).B(6, 1);
  s.expect("run 1-3; run 4-5; run 6-6", {.dup = 2}, 7);
}
TEST(Arbiter, T2_13_S3_OtherLineLater) {
  Scenario s;
  s.A(1, 3, 0).A(6, 1, 1).B(1, 3, 2).B(4, 2, 3).B(6, 1, 4);
  s.expect("run 1-3; run 4-5; run 6-6", {.dup = 2}, 7);
}
TEST(Arbiter, T2_14_S4_LateButInTime) {  // SPEC 10.4, case 1
  Scenario s(start_at(1001));
  s.B(1005, 16, 0).A(1011, 5, 1).A(1001, 4, 2);
  s.expect("run 1001-1004; run 1005-1020", {.pending_superseded = 1}, 1021);
}
TEST(Arbiter, T2_15_S5_TimeoutFirst) {  // SPEC 10.4, case 2
  Scenario s(start_at(1001));
  s.B(1005, 16, 0).A(1011, 5, 1).tick(49).tick(50).A(1001, 4, 60);
  s.expect("gap 1001-1004; run 1005-1020", {.late = 1, .pending_superseded = 1}, 1021);
}
TEST(Arbiter, T2_16_S6_PartialOverlap) {
  Scenario s;
  s.A(1, 3).B(2, 4);
  s.expect("run 1-3; run 4-5", {.partial = 1}, 6);
}
TEST(Arbiter, T2_17_S7_ReorderOnOneLine) {
  Scenario s;
  s.A(1, 2).A(5, 2).A(3, 2).B(1, 6);
  s.expect("run 1-2; run 3-4; run 5-6", {.dup = 1}, 7);
}
TEST(Arbiter, T2_18_S8_HeartbeatShowsTailLoss) {
  Scenario s;
  s.A(1, 2, 0).hb(kA, 10, 1).tick(30).tick(51);
  s.expect("run 1-2; gap 3-9", {.heartbeats = 1}, 10);
}
TEST(Arbiter, T2_19_S9_EndOfSession) {
  Scenario s;
  s.A(1, 2).end(kA, 3).B(1, 2).end(kB, 3);
  s.expect("run 1-2; end 3", {.after_end = 2}, 3);
}
TEST(Arbiter, T2_20_S10_EndWithTailGap) {
  Scenario s;
  s.A(1, 2, 0).end(kA, 5, 1).B(3, 1, 2).tick(52).tick(101);
  s.expect("run 1-2; run 3-3; gap 4-4; end 5", {}, 5);
}
TEST(Arbiter, T2_21_S11_PendingOverflow) {
  ArbiterConfig c;
  c.max_pending = 3;
  Scenario s(c);
  s.A(1, 1).A(3, 1).A(4, 1).A(5, 1).A(6, 1);
  s.expect("run 1-1; gap 2-2; run 3-3; run 4-4; run 5-5; run 6-6", {.overflow = 1}, 7);
}
TEST(Arbiter, T2_22_S12_WrongSession) {
  Scenario s;
  s.A(1, 2).B(1, 2, 0, 'T').B(3, 2, 0, 'T').A(3, 2);
  s.expect("run 1-2; run 3-4", {.wrong_session = 2}, 5);
}
TEST(Arbiter, T2_23_S13_LateJoin) {
  Scenario s;
  s.A(5, 2, 0).tick(49).B(1, 4, 49);
  s.expect("run 1-4; run 5-6", {}, 7);
}
TEST(Arbiter, T2_24_S14_TwoGapsTimerRestarts) {
  Scenario s;
  s.A(1, 1, 0).A(3, 1, 1).A(5, 1, 2).B(2, 1, 40).tick(60).tick(90);
  s.expect("run 1-1; run 2-2; run 3-3; gap 4-4; run 5-5", {}, 6);
}
TEST(Arbiter, T2_25_S15_DataAfterEnd) {
  Scenario s;
  s.A(1, 2).end(kA, 3).B(3, 1);
  s.expect("run 1-2; end 3", {.after_end = 1}, 3);
}
TEST(Arbiter, T2_26_S16_ImpossibleEnd) {
  Scenario s;
  s.A(1, 5).end(kA, 3).end(kA, 6);
  s.expect("run 1-5; end 6", {.eos_conflict = 1}, 6);
}
TEST(Arbiter, T2_27_S17_LongerPacketWins) {
  Scenario s;
  s.A(3, 2).B(3, 4).A(1, 2);
  s.expect("run 1-2; run 3-6", {}, 7);
}
TEST(Arbiter, T2_27b_S18_EndBelowPending) {
  Scenario s;
  s.A(1, 2, 0).A(10, 2, 0).end(kA, 5, 0).tick(50).end(kA, 12, 60);
  s.expect("run 1-2; gap 3-9; run 10-11; end 12", {.eos_conflict = 1}, 12);
}
TEST(Arbiter, T2_27c_S19_DataBeyondEnd) {
  Scenario s;
  s.A(1, 2, 0).end(kA, 5, 0).A(7, 2, 1).tick(50);
  s.expect("run 1-2; gap 3-4; end 5", {.eos_conflict = 1}, 5);
}

// ---- edges of the rules ----

TEST(Arbiter, R2_SequenceOverflow) {  // SPEC 9.3 and R2: counted, ignored, and no evidence of a gap
  Scenario s;
  s.A(UINT64_MAX, 1).A(UINT64_MAX - 1, 2).A(1, 1).tick(100);
  s.expect("run 1-1", {.bad_seq = 2}, 2);
}
TEST(Arbiter, R7_EqualStartShorterIsDuplicate) {
  Scenario s;
  s.A(3, 4).B(3, 2).B(3, 4).A(1, 2);
  s.expect("run 1-2; run 3-6", {.dup = 2}, 7);
}
TEST(Arbiter, R10_ExactTimeout) {
  Scenario s;
  s.A(2, 1, 10).tick(59).tick(60);
  s.expect("gap 1-1; run 2-2", {}, 3);
}
TEST(Arbiter, R10_TimeoutZero) {  // now - since >= 0 holds at once
  ArbiterConfig c;
  c.gap_timeout_ns = 0;
  Scenario s(c);
  s.A(2, 1, 10).tick(10);
  s.expect("gap 1-1; run 2-2", {}, 3);
}
TEST(Arbiter, R5_LateOnlyWhenItOverlapsAGap) {
  Scenario s;
  s.A(1, 1, 0).A(3, 1, 0).tick(50).B(1, 1, 51).B(2, 1, 52).B(1, 2, 53);
  s.expect("run 1-1; gap 2-2; run 3-3", {.dup = 1, .late = 2}, 4);
}
TEST(Arbiter, EndAtStartEndsAnEmptySession) {
  Scenario s;
  s.end(kB, 1);
  s.expect("end 1", {}, 1);
}
TEST(Arbiter, EndBelowTheStartIsAConflict) {  // SPEC 10.5: an accepted end must lead to on_end
  Scenario s(start_at(100));
  s.end(kA, 40).A(100, 1).end(kB, 101);
  s.expect("run 100-100; end 101", {.eos_conflict = 1}, 101);
}
TEST(Arbiter, MaxPendingDefault) {  // SPEC 1: 256 held; the 257th declares
  Scenario s;
  for (std::uint64_t k = 0; k < 256; ++k) s.A(3 + 2 * k, 1);
  s.expect("", {}, 1);
  s.A(3 + 2 * 256, 1);
  s.expect("gap 1-2; run 3-3", {.overflow = 1}, 4);
}

// ---- T2.29 to T2.31: random schedules ----

struct Arrival {
  unsigned line;
  Packet packet;
};

std::vector<Packet> cut(Rng& rng, std::uint64_t messages) {
  std::vector<Packet> out;
  for (std::uint64_t s = 1; s <= messages;) {
    const std::uint64_t n = std::min<std::uint64_t>(rng.between(1, 5), messages - s + 1);
    out.push_back({PacketKind::Data, s, static_cast<std::uint16_t>(n), 'S'});
    s += n;
  }
  return out;
}

// What one line does to its packets: loss, copies, delays of up to max_delay packets.
std::vector<Packet> line_up(Rng& rng, const std::vector<Packet>& packets, std::uint64_t loss_ppm,
                            std::uint64_t copy_ppm, std::uint64_t delay_ppm, std::uint64_t max_delay,
                            const std::set<std::uint64_t>* forbidden, std::set<std::uint64_t>* lost) {
  struct Held {
    std::size_t release;
    Packet p;
    bool twice;
  };
  std::vector<Held> held;
  std::vector<Packet> out;
  const auto send = [&out](const Packet& p, bool twice) {
    out.push_back(p);
    if (twice) out.push_back(p);
  };
  for (std::size_t i = 0; i < packets.size(); ++i) {
    const bool drop = rng.chance(loss_ppm);
    const bool twice = rng.chance(copy_ppm);
    const bool late = max_delay > 0 && rng.chance(delay_ppm);
    const std::uint64_t distance = max_delay > 0 ? rng.between(1, max_delay) : 0;
    const bool dropped = drop && (forbidden == nullptr || !forbidden->contains(i));
    if (dropped) {
      if (lost != nullptr) lost->insert(i);
    } else if (late) {
      held.push_back({i + static_cast<std::size_t>(distance), packets[i], twice});
    } else {
      send(packets[i], twice);
    }
    for (std::size_t k = 0; k < held.size();) {
      if (held[k].release <= i) {
        send(held[k].p, held[k].twice);
        held.erase(held.begin() + static_cast<std::ptrdiff_t>(k));
      } else {
        ++k;
      }
    }
  }
  for (const Held& h : held) send(h.p, h.twice);
  return out;
}

std::vector<Arrival> interleave(Rng& rng, const std::vector<Packet>& a, const std::vector<Packet>& b) {
  std::vector<Arrival> out;
  std::size_t i = 0;
  std::size_t j = 0;
  while (i < a.size() || j < b.size()) {
    const bool from_a = j == b.size() || (i < a.size() && rng.below(2) == 0);
    out.push_back(from_a ? Arrival{kA, a[i++]} : Arrival{kB, b[j++]});
  }
  return out;
}

// Runs and gaps in order cover start to next - 1 exactly once (SPEC 10.5, first invariant).
void expect_coverage(const std::vector<Ev>& events, std::uint64_t start, std::uint64_t next) {
  std::uint64_t at = start;
  int ends = 0;
  for (const Ev& e : events) {
    if (e.what == 'e') {
      ++ends;
      ASSERT_EQ(e.first, at);
      continue;
    }
    ASSERT_EQ(ends, 0) << "an event after the end";
    ASSERT_EQ(e.first, at);
    ASSERT_GE(e.last, e.first);
    at = e.last + 1;
  }
  ASSERT_LE(ends, 1);
  ASSERT_EQ(at, next);
}

std::set<std::uint64_t> missing_of(const std::vector<Ev>& events) {
  std::set<std::uint64_t> out;
  for (const Ev& e : events) {
    if (e.what != 'g') continue;
    for (std::uint64_t s = e.first; s <= e.last; ++s) out.insert(s);
  }
  return out;
}

TEST(ArbiterRandom, T2_29_Schedules) {
  for (std::uint64_t seed = 1; seed <= 10'000; ++seed) {
    SCOPED_TRACE("seed " + std::to_string(seed_base() + seed));
    Rng rng(seed_base() + seed);
    const std::uint64_t messages = rng.between(1, 500);
    const std::uint64_t loss = std::array<std::uint64_t, 3>{0, 10'000, 100'000}.at(
        static_cast<std::size_t>(rng.below(3)));
    ArbiterConfig cfg;
    cfg.start_seq = 1;
    if (rng.below(3) == 0) cfg.max_pending = static_cast<std::size_t>(rng.between(1, 20));
    // A third of the runs never reach the timeout before the end, so nothing may be declared early there.
    const bool patient = rng.below(3) == 0;
    const std::vector<Packet> a = line_up(rng, cut(rng, messages), loss, 20'000, 50'000, 8, nullptr, nullptr);
    const std::vector<Packet> b = line_up(rng, cut(rng, messages), loss, 20'000, 50'000, 8, nullptr, nullptr);
    std::set<std::uint64_t> sent;
    for (const std::vector<Packet>* v : {&a, &b}) {
      for (const Packet& p : *v) {
        for (std::uint64_t k = 0; k < p.count; ++k) sent.insert(p.seq + k);
      }
    }

    RecordingSink sink;
    irr::Arbiter arbiter(cfg, sink);
    ArbiterModel model(cfg);
    std::uint64_t now = 0;
    for (const Arrival& x : interleave(rng, a, b)) {
      now += patient ? 1'000 : rng.below(8) * kMs;
      give(arbiter, x.line, now, x.packet);
      model.packet(x.line, now, x.packet);
      if (rng.below(4) == 0) {
        now += patient ? 0 : rng.below(30) * kMs;
        arbiter.on_tick(now);
        model.tick(now);
      }
      ASSERT_EQ(arbiter.next_seq(), model.next());
    }
    const std::uint64_t overflow_before_end = arbiter.counters().overflow;
    const Packet end{PacketKind::EndOfSession, messages + 1, 0, 'S'};
    for (const unsigned line : {kA, kB}) {
      give(arbiter, line, now, end);
      model.packet(line, now, end);
    }
    // Fourth invariant: ticks alone lead to the end, at most one timeout for each open gap.
    for (std::uint64_t k = 0; k <= messages && !arbiter.ended(); ++k) {
      now += cfg.gap_timeout_ns;
      arbiter.on_tick(now);
      model.tick(now);
    }
    ASSERT_TRUE(arbiter.ended());
    ASSERT_EQ(arbiter.next_seq(), messages + 1);
    expect_coverage(sink.events, 1, messages + 1);
    ASSERT_FALSE(HasFatalFailure());
    ASSERT_TRUE(sink.bytes_ok);
    const std::set<std::uint64_t> missing = missing_of(sink.events);
    for (std::uint64_t s = 1; s <= messages; ++s) {
      if (!sent.contains(s)) {  // a message nobody sent cannot arrive
        ASSERT_TRUE(missing.contains(s)) << s;
      }
    }
    if (patient && overflow_before_end == 0) {
      // Third invariant, sharpened: with no timeout and no overflow, what is missing is what never arrived.
      ASSERT_EQ(missing.size(), messages - sent.size());
    }
    // Differential: the model of SPEC 10.3 saw the same inputs.
    ASSERT_EQ(show(sink.events), show(model.events));
    ASSERT_EQ(show(arbiter.counters()), show(model.n));
  }
}

// The same packets on both lines, one packet a microsecond, copies and delays up to 4 (T2.30, T2.31).
void seeded_modes(bool disjoint) {
  for (std::uint64_t seed = 1; seed <= 1'000; ++seed) {
    SCOPED_TRACE("seed " + std::to_string(seed_base() + seed));
    Rng rng(seed_base() + (disjoint ? 1'000'000 : 2'000'000) + seed);
    const std::uint64_t messages = rng.between(200, 1'500);
    const std::vector<Packet> packets = cut(rng, messages);
    std::set<std::uint64_t> lost_a;
    std::set<std::uint64_t> lost_b;
    const auto a = line_up(rng, packets, 20'000, 10'000, 10'000, 4, nullptr, &lost_a);
    const auto b = line_up(rng, packets, 20'000, 10'000, 10'000, 4, disjoint ? &lost_a : nullptr, &lost_b);
    RecordingSink sink;
    irr::Arbiter arbiter({}, sink);
    ArbiterModel model({});
    std::uint64_t now = 0;
    std::size_t i = 0;
    std::size_t j = 0;
    while (i < a.size() || j < b.size()) {  // in step: one packet of each line a microsecond
      now += 1'000;
      if (i < a.size()) {
        give(arbiter, kA, now, a[i]);
        model.packet(kA, now, a[i++]);
      }
      if (j < b.size()) {
        give(arbiter, kB, now, b[j]);
        model.packet(kB, now, b[j++]);
      }
      arbiter.on_tick(now);
      model.tick(now);
    }
    for (const unsigned line : {kA, kB}) {
      give(arbiter, line, now, {PacketKind::EndOfSession, messages + 1, 0, 'S'});
      model.packet(line, now, {PacketKind::EndOfSession, messages + 1, 0, 'S'});
    }
    for (std::uint64_t k = 0; k <= packets.size() && !arbiter.ended(); ++k) {
      now += 50 * kMs;
      arbiter.on_tick(now);
      model.tick(now);
    }
    ASSERT_TRUE(arbiter.ended());
    std::set<std::uint64_t> predicted;
    for (const std::uint64_t p : lost_a) {
      if (!lost_b.contains(p)) continue;
      const Packet& q = packets[static_cast<std::size_t>(p)];
      for (std::uint64_t k = 0; k < q.count; ++k) predicted.insert(q.seq + k);
    }
    ASSERT_EQ(missing_of(sink.events), predicted);
    if (disjoint) {
      ASSERT_TRUE(predicted.empty());
      ASSERT_EQ(arbiter.counters().overflow, 0U);
      ASSERT_EQ(arbiter.counters().gaps, 0U);
      ASSERT_EQ(arbiter.counters().messages, messages);
    }
    expect_coverage(sink.events, 1, messages + 1);
    ASSERT_FALSE(testing::Test::HasFatalFailure());
    ASSERT_TRUE(sink.bytes_ok);
    ASSERT_EQ(show(sink.events), show(model.events));
    ASSERT_EQ(show(arbiter.counters()), show(model.n));
  }
}
TEST(ArbiterRandom, T2_30_Disjoint) { seeded_modes(true); }
TEST(ArbiterRandom, T2_31_Independent) { seeded_modes(false); }

// Hostile packets: any kind, any sequence near `next` or near 2^64, wrong sessions, false ends. Events, counters
// and position must equal the model after every step, and the first invariant of SPEC 10.5 must hold.
TEST(ArbiterRandom, HostileAgainstModel) {
  for (std::uint64_t seed = 1; seed <= 5'000; ++seed) {
    SCOPED_TRACE("seed " + std::to_string(seed_base() + seed));
    Rng rng(seed_base() + 3'000'000 + seed);
    ArbiterConfig cfg;
    cfg.start_seq = rng.below(4) == 0 ? UINT64_MAX - 60 : rng.between(1, 1'000);
    cfg.max_pending = static_cast<std::size_t>(rng.between(1, 6));
    RecordingSink sink;
    irr::Arbiter arbiter(cfg, sink);
    ArbiterModel model(cfg);
    std::uint64_t now = 0;
    for (int step = 0; step < 120; ++step) {
      now += rng.below(20) * kMs;
      if (rng.below(4) == 0) {
        arbiter.on_tick(now);
        model.tick(now);
      } else {
        Packet p;
        const std::uint64_t kind = rng.below(20);
        p.kind = kind == 0 ? PacketKind::EndOfSession : kind < 3 ? PacketKind::Heartbeat : PacketKind::Data;
        p.seq = model.next() - std::min<std::uint64_t>(model.next(), 6) + rng.below(20);
        if (rng.below(60) == 0) p.seq = UINT64_MAX - rng.below(4);
        p.count = p.kind == PacketKind::Data ? static_cast<std::uint16_t>(rng.between(1, 6)) : std::uint16_t{0};
        p.session = rng.below(30) == 0 ? 'T' : 'S';
        const auto line = static_cast<unsigned>(rng.below(2));
        give(arbiter, line, now, p);
        model.packet(line, now, p);
      }
      ASSERT_EQ(show(sink.events), show(model.events)) << "step " << step;
      ASSERT_EQ(show(arbiter.counters()), show(model.n)) << "step " << step;
      ASSERT_EQ(arbiter.next_seq(), model.next()) << "step " << step;
      ASSERT_EQ(arbiter.ended(), model.ended()) << "step " << step;
    }
    expect_coverage(sink.events, cfg.start_seq, arbiter.next_seq());
    ASSERT_FALSE(HasFatalFailure());
    ASSERT_TRUE(sink.bytes_ok);
  }
}

// TESTING 8: "after a gap, forget to set next" must make S5 fail. Checked here on the model, so that the
// scenario is known to notice it; scripts/planted.sh does the same with the real arbiter.
TEST(ArbiterPlanted, ForgettingNextAfterAGapBreaksS5) {
  ArbiterModel bad(start_at(1001), true);
  bad.packet(kB, 0, {PacketKind::Data, 1005, 16, 'S'});
  bad.packet(kA, 1 * kMs, {PacketKind::Data, 1011, 5, 'S'});
  bad.tick(49 * kMs);
  bad.tick(50 * kMs);
  bad.packet(kA, 60 * kMs, {PacketKind::Data, 1001, 4, 'S'});
  EXPECT_NE(show(bad.events), "gap 1001-1004; run 1005-1020");
}

}  // namespace
}  // namespace irrtest
