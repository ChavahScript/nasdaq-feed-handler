// T2.37 to T2.39, T3.32 to T3.35 and T4.03: the replay core in C (TESTING 4.3, 6 and 11, SPEC 13 and 14).
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

extern "C" {
#include "irr_replay.h"
}

#include "support/bytes.hpp"
#include "support/ref_faults.hpp"
#include "support/ref_hash.hpp"
#include "support/rng.hpp"

namespace irrtest {
namespace {

using Index = std::vector<std::uint64_t>;

// The C interface takes uint8_t; a heap block of exact size shows reads past the end under ASan.
class Raw {
 public:
  explicit Raw(View b) : size_(b.size()), p_(new std::uint8_t[b.size()]) {
    for (std::size_t i = 0; i < b.size(); ++i) p_[i] = std::to_integer<std::uint8_t>(b[i]);
  }
  [[nodiscard]] const std::uint8_t* data() const { return p_.get(); }
  [[nodiscard]] std::size_t size() const { return size_; }

 private:
  std::size_t size_;
  std::unique_ptr<std::uint8_t[]> p_;
};

Bytes as_bytes(const std::uint8_t* p, std::size_t n) {
  Bytes out(n);
  for (std::size_t i = 0; i < n; ++i) out[i] = std::byte{p[i]};
  return out;
}

const std::string kRecordHex =
    "00 00 1f 1a ce d9 f0 11 00 00 00 00 00 00 00 13 c8 97 f4 b6 6e 70 00 e3 00 02 00 2a 00 02 00 00 00 13 44 ff fe "
    "00 01 1f 1a ce d9 f0 11 80 00 00 00 00 00 00 01 00 13 44 00 07 00 00 1f 1a ce d9 f0 12 00 00 00 00 00 00 03 eb";
const std::string kEndHex =
    "00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 17 00 00 00 00 00 00 00 00 ff ff 00 00 00 00 00 00";
const std::string kPacketHex =
    "49 52 52 54 45 53 54 30 30 31 00 00 00 00 00 00 00 13 00 02 00 13 44 ff fe 00 01 1f 1a ce d9 f0 11 80 00 00 00 "
    "00 00 00 01 00 13 44 00 07 00 00 1f 1a ce d9 f0 12 00 00 00 00 00 00 03 eb";

std::array<std::uint8_t, 10> session() { return {'I', 'R', 'R', 'T', 'E', 'S', 'T', '0', '0', '1'}; }

// ---- T2.37: faults ----

irr_fault_cfg cfg(std::uint32_t drop, std::uint32_t dup, std::uint32_t delay, std::uint32_t max_delay,
                  bool disjoint = false, std::uint64_t seed = 42) {
  irr_fault_cfg c{};
  c.seed = seed;
  for (std::size_t line = 0; line < 2; ++line) {
    c.drop_ppm[line] = drop;
    c.dup_ppm[line] = dup;
    c.delay_ppm[line] = delay;
  }
  c.max_delay = max_delay;
  c.disjoint = disjoint ? 1U : 0U;
  return c;
}
RefFaultCfg ref_of(const irr_fault_cfg& c) {
  RefFaultCfg r;
  r.seed = c.seed;
  for (std::size_t line = 0; line < 2; ++line) {
    r.drop[line] = c.drop_ppm[line];
    r.dup[line] = c.dup_ppm[line];
    r.delay[line] = c.delay_ppm[line];
  }
  r.max_delay = c.max_delay;
  r.disjoint = c.disjoint != 0;
  return r;
}
Index plan(const irr_fault_cfg& c, std::uint32_t line, std::uint64_t i) {
  Index out(2U * (std::size_t{c.max_delay} + 1U));  // the room SPEC 14.2 asks for, exactly
  out.resize(irr_fault_plan(&c, line, i, out.data(), static_cast<std::uint32_t>(out.size())));
  return out;
}
Index flush(const irr_fault_cfg& c, std::uint32_t line, std::uint64_t n) {
  Index out(2U * (std::size_t{c.max_delay} + 1U));
  out.resize(irr_fault_flush(&c, line, n, out.data(), static_cast<std::uint32_t>(out.size())));
  return out;
}
Index drops(const irr_fault_cfg& c, std::uint32_t line, std::uint64_t n) {
  Index out;
  for (std::uint64_t i = 0; i < n; ++i) {
    if (irr_fault_decide(&c, line, i).drop != 0) out.push_back(i);
  }
  return out;
}
Index both(const Index& a, const Index& b) {
  Index out;
  std::set_intersection(a.begin(), a.end(), b.begin(), b.end(), std::back_inserter(out));
  return out;
}

TEST(ReplayFaults, T2_37_Mix64) {
  EXPECT_EQ(hex16(irr_mix64(0)), "e220a8397b1dcdaf");
  EXPECT_EQ(hex16(irr_mix64(1)), "910a2dec89025cc1");
  EXPECT_EQ(hex16(irr_mix64(0x8000000000000000U)), "481ec0a212a9f3db");
  EXPECT_EQ(hex16(irr_mix64(0xffffffffffffffffU)), "e4d971771b652c20");
}

TEST(ReplayFaults, T2_37_DropCopyDelayLists) {  // SPEC 14.4, packets 0 to 199, each setting alone
  const irr_fault_cfg drop = cfg(50'000, 0, 0, 0);
  EXPECT_EQ(drops(drop, 0, 200), (Index{8, 31, 52, 54, 68, 81, 127, 131, 157, 171, 189}));
  EXPECT_EQ(drops(drop, 1, 200), (Index{31, 34, 55, 130, 144, 155, 165, 171, 195}));
  const irr_fault_cfg copy = cfg(0, 20'000, 0, 0);
  std::array<Index, 2> copies;
  const irr_fault_cfg delay = cfg(0, 0, 20'000, 4);
  std::array<Index, 2> delays;
  for (std::uint32_t line = 0; line < 2; ++line) {
    for (std::uint64_t i = 0; i < 200; ++i) {
      if (irr_fault_decide(&copy, line, i).dup != 0) copies.at(line).push_back(i);
      const std::uint8_t d = irr_fault_decide(&delay, line, i).delay;
      if (d != 0) delays.at(line).insert(delays.at(line).end(), {i, d});
    }
  }
  EXPECT_EQ(copies[0], (Index{52, 61, 85, 166}));
  EXPECT_EQ(copies[1], (Index{12, 50, 61, 75, 96}));
  EXPECT_EQ(delays[0], (Index{45, 2, 117, 3, 136, 2, 185, 4, 192, 1}));
  EXPECT_EQ(delays[1], (Index{19, 1, 28, 1, 93, 1, 122, 2, 171, 2, 181, 3, 195, 3}));
}

TEST(ReplayFaults, T2_37_MaxDelayZero) {
  const irr_fault_cfg c = cfg(0, 0, 999'999, 0);
  for (std::uint32_t line = 0; line < 2; ++line) {
    for (std::uint64_t i = 0; i < 1'000; ++i) {
      ASSERT_EQ(irr_fault_decide(&c, line, i).delay, 0U);
      ASSERT_EQ(plan(c, line, i), Index{i});
    }
    EXPECT_TRUE(flush(c, line, 1'000).empty());
  }
}

TEST(ReplayFaults, T2_37_PlanTable) {  // SPEC 14.4
  const irr_fault_cfg c = cfg(50'000, 20'000, 20'000, 4);
  EXPECT_EQ(plan(c, 0, 45), Index{});
  EXPECT_EQ(plan(c, 0, 47), (Index{47, 45}));
  EXPECT_EQ(plan(c, 0, 52), Index{});
  EXPECT_EQ(plan(c, 0, 61), (Index{61, 61}));
  EXPECT_EQ(plan(c, 0, 189), Index{185});
  EXPECT_EQ(plan(c, 0, 193), (Index{193, 192}));
  EXPECT_EQ(plan(c, 0, 6067), (Index{6067, 6064, 6064}));
  EXPECT_EQ(plan(c, 1, 124), (Index{124, 122}));
  EXPECT_EQ(plan(c, 1, 173), Index{173});
  EXPECT_EQ(plan(cfg(50'000, 20'000, 20'000, 4, true), 1, 173), (Index{173, 171}));
  EXPECT_EQ(flush(c, 0, 186), Index{185});
}

TEST(ReplayFaults, T2_37_SendCountsAndDigests) {  // SPEC 14.4
  const irr_fault_cfg c = cfg(50'000, 20'000, 20'000, 4);
  const std::array<std::size_t, 2> counts{9'676, 9'718};
  const std::array<std::string, 2> digests{"c38d5bb0d9ab0322", "b7fd6951cc5b153d"};
  for (std::uint32_t line = 0; line < 2; ++line) {
    Index sends;
    for (std::uint64_t i = 0; i < 10'000; ++i) {
      for (const std::uint64_t s : plan(c, line, i)) sends.push_back(s);
    }
    for (const std::uint64_t s : flush(c, line, 10'000)) sends.push_back(s);
    std::uint64_t h = kFnvStart;
    for (const std::uint64_t s : sends) h = fnv1a(Writer().uint(s, 8).take(), h);
    EXPECT_EQ(sends.size(), counts.at(line));
    EXPECT_EQ(hex16(h), digests.at(line));
  }
}

TEST(ReplayFaults, T2_37_DroppedOnBothLines) {  // SPEC 14.4, packets 0 to 9,999
  const irr_fault_cfg c = cfg(50'000, 0, 0, 0);
  const Index a = drops(c, 0, 10'000);
  const Index b = drops(c, 1, 10'000);
  EXPECT_EQ(a.size(), 496U);
  EXPECT_EQ(b.size(), 493U);
  const Index want{31,   171,  285,  716,  1787, 1799, 2531, 3415, 3920,
                   4599, 5421, 5876, 7021, 7235, 7891, 9634, 9872};
  EXPECT_EQ(both(a, b), want);
  const irr_fault_cfg d = cfg(50'000, 0, 0, 0, true);
  EXPECT_EQ(drops(d, 0, 10'000), a);
  const Index bd = drops(d, 1, 10'000);
  EXPECT_EQ(bd.size(), 493U - 17U);
  EXPECT_TRUE(both(a, bd).empty());
}

TEST(ReplayFaults, NeighboursLostTogether) {  // SPEC 14.4, last paragraph
  for (const auto& [seed, first] : {std::pair<std::uint64_t, std::uint64_t>{42, 98'223}, {43, 37'350}}) {
    const irr_fault_cfg c = cfg(50'000, 0, 0, 0, false, seed);
    for (std::uint64_t i = first; i < first + 2; ++i) {
      EXPECT_NE(irr_fault_decide(&c, 0, i).drop, 0U);
      EXPECT_NE(irr_fault_decide(&c, 1, i).drop, 0U);
    }
  }
}

TEST(ReplayFaults, PredictionOfTesting10) {  // TESTING 10, last paragraph: seed 42, 10,000 ppm
  const irr_fault_cfg c = cfg(10'000, 0, 0, 0);
  const Index a = drops(c, 0, 100'000);
  const Index b = drops(c, 1, 100'000);
  EXPECT_EQ(a.size(), 1'036U);
  EXPECT_EQ(b.size(), 988U);
  EXPECT_EQ(both(a, b), (Index{21884, 26904, 40307, 54072, 59716, 77439, 84320, 97873, 98409}));
}

TEST(ReplayFaults, T4_03_HostDigest) {  // TESTING 11
  const irr_fault_cfg c = cfg(50'000, 0, 0, 0);
  std::uint64_t h = kFnvStart;
  std::array<Index, 2> lost;
  for (std::uint32_t line = 0; line < 2; ++line) {
    for (std::uint64_t i = 0; i < 100'000; ++i) {
      const bool drop = irr_fault_decide(&c, line, i).drop != 0;
      if (drop) lost.at(line).push_back(i);
      const std::array<std::byte, 1> one{drop ? std::byte{1} : std::byte{0}};
      h = fnv1a(one, h);
    }
  }
  EXPECT_EQ(hex16(h), "979587e9c23d928c");
  EXPECT_EQ(lost[0].size(), 5'038U);
  EXPECT_EQ(lost[1].size(), 4'867U);
  EXPECT_EQ(both(lost[0], lost[1]).size(), 234U);
}

TEST(ReplayFaults, PlanAgainstAListOfHeldPackets) {  // SPEC 14.4, many settings, by a different method
  Rng rng(seed_base() + 51);
  for (int round = 0; round < 60; ++round) {
    irr_fault_cfg c{};
    c.seed = rng.next();
    for (std::size_t line = 0; line < 2; ++line) {
      c.drop_ppm[line] = static_cast<std::uint32_t>(rng.below(300'000));
      c.dup_ppm[line] = static_cast<std::uint32_t>(rng.below(300'000));
      c.delay_ppm[line] = static_cast<std::uint32_t>(rng.below(1'000'000));
    }
    constexpr std::array<std::uint32_t, 8> delays{0, 1, 2, 4, 8, 31, 128, 255};
    c.max_delay = delays.at(static_cast<std::size_t>(rng.below(delays.size())));
    c.disjoint = static_cast<std::uint32_t>(rng.below(2));
    const RefFaultCfg r = ref_of(c);
    const std::uint64_t n = rng.between(1, 600);
    for (std::uint32_t line = 0; line < 2; ++line) {
      const auto want = ref_fault_sends(r, line, n);
      for (std::uint64_t i = 0; i < n; ++i) {
        const RefFault f = ref_fault(r, line, i);
        const irr_fault g = irr_fault_decide(&c, line, i);
        ASSERT_EQ(g.drop != 0, f.drop);
        ASSERT_EQ(g.dup != 0, f.dup);
        ASSERT_EQ(g.delay, f.delay);
        ASSERT_EQ(plan(c, line, i), want.at(static_cast<std::size_t>(i))) << "packet " << i << " line " << line;
      }
      ASSERT_EQ(flush(c, line, n), want.back()) << "flush at " << n << " line " << line;
    }
  }
}

TEST(ReplayFaults, ThresholdIsExact) {  // SPEC 14.4: below the threshold, floor of ppm x 2^32 / 1,000,000
  // Packets whose draw r >> 32 equals threshold(ppm) exactly: not dropped at ppm, dropped at ppm + 1.
  // Found with tools/predict_faults.py, seed 42, line A.
  struct Row {
    std::uint64_t i;
    std::uint32_t ppm;
  };
  for (const Row row : {Row{894, 660'459}, Row{970, 946'841}, Row{1'351, 335'184}}) {
    const irr_fault_cfg at = cfg(row.ppm, 0, 0, 0);
    const irr_fault_cfg above = cfg(row.ppm + 1, 0, 0, 0);
    EXPECT_EQ(irr_fault_decide(&at, 0, row.i).drop, 0U) << row.i;
    EXPECT_EQ(irr_fault_decide(&above, 0, row.i).drop, 1U) << row.i;
  }
  // Draw ffffe7c7: below threshold(999,999) = ffffef39, above floor(999,999 x 2^32 / 1,000,001).
  const irr_fault_cfg most = cfg(999'999, 0, 0, 0);
  EXPECT_EQ(irr_fault_decide(&most, 0, 2'110'264).drop, 1U);
}

TEST(ReplayFaults, NothingIsWrittenBeyondTheRoomGiven) {  // SPEC 14.2: both return how many were written
  const irr_fault_cfg c = cfg(0, 999'999, 999'999, 1);  // every packet copied and delayed by one
  for (std::uint32_t cap = 0; cap <= 2; ++cap) {
    Index out(cap);  // exactly this size: a write beyond it is seen by ASan
    Index guarded(cap + 1U, 77);
    EXPECT_EQ(irr_fault_plan(&c, 0, 5, out.data(), cap), cap);
    EXPECT_EQ(out, Index(cap, 4));
    EXPECT_EQ(irr_fault_flush(&c, 0, 5, guarded.data(), cap), cap);
    EXPECT_EQ(guarded.back(), 77U);
  }
}

// ---- T2.38: records ----

TEST(ReplayRecord, T2_38_Vector) {
  const Raw raw(hex(kRecordHex));
  ASSERT_EQ(raw.size(), 74U);
  irr_record r{};
  ASSERT_EQ(irr_record_decode(raw.data(), raw.size(), &r), 74);
  EXPECT_EQ(r.ts_ns, 34'200'000'000'017U);
  EXPECT_EQ(r.first_seq, 19U);
  EXPECT_EQ(hex16(r.expected_hash), "c897f4b66e7000e3");
  EXPECT_EQ(r.msg_count, 2U);
  EXPECT_EQ(r.body_len, 42U);
  EXPECT_EQ(r.flags, 2U);
  EXPECT_EQ(r.body, raw.data() + 32);
}

TEST(ReplayRecord, T2_38_Prefixes) {
  const Bytes whole = hex(kRecordHex);
  for (std::size_t n = 0; n < whole.size(); ++n) {
    const Raw raw(View(whole).first(n));
    irr_record r{};
    EXPECT_EQ(irr_record_decode(raw.data(), raw.size(), &r), 0) << n;
  }
}

TEST(ReplayRecord, T2_38_FollowedByMore) {
  Bytes two = hex(kRecordHex);
  const Bytes end = hex(kEndHex);
  two.insert(two.end(), end.begin(), end.end());
  const Raw raw(two);
  irr_record r{};
  ASSERT_EQ(irr_record_decode(raw.data(), raw.size(), &r), 74);
  ASSERT_EQ(irr_record_decode(raw.data() + 74, raw.size() - 74, &r), 32);
  EXPECT_EQ(r.first_seq, 23U);
  EXPECT_EQ(r.msg_count, 65535U);
  EXPECT_EQ(r.body_len, 0U);
}

Bytes record_head(std::uint16_t count, std::uint16_t body_len) {
  return Writer().uint(1, 8).uint(1, 8).uint(0, 8).uint(count, 2).uint(body_len, 2).uint(0, 2).uint(0, 2).take();
}
TEST(ReplayRecord, T2_38_Malformed) {  // SPEC 14.2: as soon as the 32 header bytes are there
  struct Case {
    std::uint16_t count, body_len;
  };
  for (const Case c : {Case{1, 1'381}, Case{1, 65'535}, Case{0, 0}, Case{0, 10}, Case{65'535, 1}, Case{65'535, 42}}) {
    Bytes b = record_head(c.count, c.body_len);
    for (std::size_t n = 0; n < 32; ++n) {
      const Raw part(View(b).first(n));
      irr_record r{};
      EXPECT_EQ(irr_record_decode(part.data(), part.size(), &r), 0);
    }
    const Raw head_only(b);
    irr_record r{};
    EXPECT_LT(irr_record_decode(head_only.data(), head_only.size(), &r), 0) << c.count << "/" << c.body_len;
    b.resize(b.size() + c.body_len, std::byte{0});
    const Raw full(b);
    EXPECT_LT(irr_record_decode(full.data(), full.size(), &r), 0) << c.count << "/" << c.body_len;
  }
}
TEST(ReplayRecord, LargestBodyAndIgnoredBits) {  // SPEC 14.2: zero field and unknown flag bits are ignored
  Bytes b = record_head(1, 1'380);
  b.at(28) = std::byte{0xff};
  b.at(29) = std::byte{0xfe};
  b.at(30) = std::byte{0xab};
  b.at(31) = std::byte{0xcd};
  b.resize(32 + 1'380, std::byte{0});
  const Raw raw(b);
  irr_record r{};
  EXPECT_EQ(irr_record_decode(raw.data(), raw.size(), &r), 1'412);
  EXPECT_EQ(r.body_len, 1'380U);
  EXPECT_EQ(r.flags & 3U, 2U);
}

// ---- T2.39: packets ----

TEST(ReplayRecord, BodyPointer) {  // SPEC 14.2: the record points into the buffer
  Bytes one = hex(kRecordHex);
  one[26] = std::byte{0};
  one[27] = std::byte{1};
  one[32] = std::byte{0xa5};  // a body of one byte holds no block, but the decoder does not walk the blocks
  const Raw raw(Bytes(one.begin(), one.begin() + 33));
  irr_record r{};
  ASSERT_EQ(irr_record_decode(raw.data(), raw.size(), &r), 33);
  EXPECT_EQ(r.body, raw.data() + 32);
  const auto s = session();
  std::vector<std::uint8_t> out(21);
  ASSERT_EQ(irr_packet_build(out.data(), out.size(), s.data(), &r), 21U);
  EXPECT_EQ(out.back(), 0xa5U);
}

TEST(ReplayPacket, AllEightBytesOfTheSequenceNumber) {  // SPEC 9.1: the vectors of T2.39 are all below 256
  const auto s = session();
  irr_record r{};
  r.first_seq = 0x0102030405060708U;
  r.msg_count = 0x090a;
  std::vector<std::uint8_t> out(20);
  ASSERT_EQ(irr_packet_build(out.data(), out.size(), s.data(), &r), 20U);
  EXPECT_EQ(as_bytes(out.data(), out.size()), hex("49 52 52 54 45 53 54 30 30 31 01 02 03 04 05 06 07 08 09 0a"));
  ASSERT_EQ(irr_heartbeat_build(out.data(), out.size(), s.data(), 0xf1f2f3f4f5f6f7f8U), 20U);
  EXPECT_EQ(as_bytes(out.data(), out.size()), hex("49 52 52 54 45 53 54 30 30 31 f1 f2 f3 f4 f5 f6 f7 f8 00 00"));
}

TEST(ReplayPacket, T2_39_Data) {
  const Raw raw(hex(kRecordHex));
  irr_record r{};
  ASSERT_EQ(irr_record_decode(raw.data(), raw.size(), &r), 74);
  const auto s = session();
  std::vector<std::uint8_t> out(62);
  ASSERT_EQ(irr_packet_build(out.data(), out.size(), s.data(), &r), 62U);
  EXPECT_EQ(as_bytes(out.data(), out.size()), hex(kPacketHex));
  for (std::size_t cap = 0; cap < 62; ++cap) {
    std::vector<std::uint8_t> small(cap);
    EXPECT_EQ(irr_packet_build(small.data(), cap, s.data(), &r), 0U) << cap;
  }
}
TEST(ReplayPacket, T2_39_Heartbeat) {
  const auto s = session();
  std::vector<std::uint8_t> out(20);
  ASSERT_EQ(irr_heartbeat_build(out.data(), out.size(), s.data(), 23), 20U);
  EXPECT_EQ(as_bytes(out.data(), out.size()),
            hex("49 52 52 54 45 53 54 30 30 31 00 00 00 00 00 00 00 17 00 00"));
  EXPECT_EQ(irr_heartbeat_build(out.data(), 19, s.data(), 23), 0U);
}
TEST(ReplayPacket, T2_39_End) {
  const Raw raw(hex(kEndHex));
  irr_record r{};
  ASSERT_EQ(irr_record_decode(raw.data(), raw.size(), &r), 32);
  const auto s = session();
  std::vector<std::uint8_t> out(20);
  ASSERT_EQ(irr_packet_build(out.data(), out.size(), s.data(), &r), 20U);
  EXPECT_EQ(as_bytes(out.data(), out.size()),
            hex("49 52 52 54 45 53 54 30 30 31 00 00 00 00 00 00 00 17 ff ff"));
  EXPECT_EQ(irr_packet_build(out.data(), 19, s.data(), &r), 0U);
}
TEST(ReplayPacket, RefusesWhatIsNotAPacket) {  // SPEC 14.3
  const auto s = session();
  std::vector<std::uint8_t> body(2'000);
  std::vector<std::uint8_t> out(4'000);
  irr_record r{};
  r.first_seq = 1;
  r.body = body.data();
  r.msg_count = 0;
  r.body_len = 10;
  EXPECT_EQ(irr_packet_build(out.data(), out.size(), s.data(), &r), 0U);
  r.msg_count = 1;
  r.body_len = 1'381;
  EXPECT_EQ(irr_packet_build(out.data(), out.size(), s.data(), &r), 0U);
  r.body_len = 1'380;
  EXPECT_EQ(irr_packet_build(out.data(), out.size(), s.data(), &r), 1'400U);
  r.msg_count = 65'534;
  EXPECT_EQ(irr_packet_build(out.data(), out.size(), s.data(), &r), 1'400U);
  r.msg_count = 65'535;
  EXPECT_EQ(irr_packet_build(out.data(), out.size(), s.data(), &r), 0U);
}

// ---- T3.32: schedule ----

TEST(ReplaySchedule, T3_32_Vectors) {  // SPEC 14.5
  struct Row {
    std::uint32_t num, den;
    std::uint64_t cap;
    std::array<std::uint64_t, 6> due;
  };
  const std::array<Row, 5> rows{{{1, 1, 0, {0, 0, 750, 250750, 250750, 5250750}},
                                 {2, 1, 0, {0, 0, 375, 125375, 125375, 2625375}},
                                 {10, 1, 0, {0, 0, 75, 25075, 25075, 525075}},
                                 {1, 2, 0, {0, 0, 1500, 501500, 501500, 10501500}},
                                 {1, 1, 1'000'000, {0, 0, 750, 250750, 250750, 1250750}}}};
  for (const std::uint64_t t : {std::uint64_t{0}, std::uint64_t{34'200'000'000'000U}}) {
    const std::array<std::uint64_t, 6> ts{t, t, t + 750, t + 250'750, t + 250'700, t + 5'250'750};
    for (const Row& row : rows) {
      irr_schedule s{};
      irr_schedule_init(&s, row.num, row.den, row.cap);
      for (std::size_t i = 0; i < ts.size(); ++i) EXPECT_EQ(irr_schedule_due(&s, ts[i]), row.due[i]) << i;
      EXPECT_EQ(s.backwards, 1U);
    }
  }
}
TEST(ReplaySchedule, CapOfOneNanosecond) {  // SPEC 14.5: 0 means no cap, 1 is the smallest cap
  irr_schedule s{};
  irr_schedule_init(&s, 1, 1, 1);
  EXPECT_EQ(irr_schedule_due(&s, 100), 0U);
  EXPECT_EQ(irr_schedule_due(&s, 900), 1U);
  EXPECT_EQ(irr_schedule_due(&s, 901), 2U);
  EXPECT_EQ(irr_schedule_due(&s, 901), 2U);
}

TEST(ReplaySchedule, NeverGoesBack) {
  Rng rng(seed_base() + 52);
  for (int round = 0; round < 200; ++round) {
    irr_schedule s{};
    const auto num = static_cast<std::uint32_t>(rng.between(1, 20));
    const auto den = static_cast<std::uint32_t>(rng.between(1, 20));
    const std::uint64_t cap = rng.below(2) == 0 ? 0 : rng.between(1, 1'000'000);
    irr_schedule_init(&s, num, den, cap);
    std::uint64_t acc = 0;
    std::uint64_t prev = 0;
    std::uint64_t ts = rng.below(1'000'000'000);
    std::uint32_t backwards = 0;
    for (int i = 0; i < 200; ++i) {
      if (i > 0) {
        ts = rng.below(10) == 0 ? ts - std::min<std::uint64_t>(ts, rng.below(1000)) : ts + rng.below(3'000'000);
        std::uint64_t gap = ts > prev ? ts - prev : 0;
        if (ts < prev) ++backwards;
        if (cap > 0) gap = std::min(gap, cap);
        acc += gap;
        prev = std::max(prev, ts);
      } else {
        prev = ts;
      }
      ASSERT_EQ(irr_schedule_due(&s, ts), acc * den / num);
      ASSERT_EQ(s.backwards, backwards);
    }
  }
}

// ---- T3.33: replies ----

const std::string kReplyHex =
    "49 52 52 31 01 00 00 02 00 00 00 00 00 00 00 14 c8 97 f4 b6 6e 70 00 e3 00 00 00 00 00 00 00 01 00 00 00 00 00 "
    "00 30 39";

TEST(ReplayReply, T3_33_Vector) {  // SPEC 13
  const Raw raw(hex(kReplyHex));
  ASSERT_EQ(raw.size(), 40U);
  irr_reply r{};
  ASSERT_EQ(irr_reply_decode(raw.data(), raw.size(), &r), 0);
  EXPECT_EQ(r.flags, 0U);
  EXPECT_EQ(r.count, 2U);
  EXPECT_EQ(r.last_seq, 20U);
  EXPECT_EQ(hex16(r.hash), "c897f4b66e7000e3");
  EXPECT_EQ(r.live, 1U);
  EXPECT_EQ(r.inside_ns, 12'345U);
}
TEST(ReplayReply, T3_33_Malformed) {
  irr_reply r{};
  for (std::size_t i = 0; i < 4; ++i) {
    Bytes magic = hex(kReplyHex);
    magic.at(i) ^= std::byte{1};
    const Raw raw(magic);
    EXPECT_LT(irr_reply_decode(raw.data(), raw.size(), &r), 0);
  }
  for (const unsigned version : {0U, 2U, 255U}) {
    Bytes v = hex(kReplyHex);
    v.at(4) = static_cast<std::byte>(version);
    const Raw raw(v);
    EXPECT_LT(irr_reply_decode(raw.data(), raw.size(), &r), 0);
  }
  for (std::size_t n = 0; n <= 60; ++n) {
    if (n == 40) continue;
    Bytes b = hex(kReplyHex);
    b.resize(n, std::byte{0});
    const Raw raw(b);
    EXPECT_LT(irr_reply_decode(raw.data(), raw.size(), &r), 0) << n;
  }
}
TEST(ReplayReply, UnknownFlagBitsAreIgnored) {  // SPEC 13
  Bytes b = hex(kReplyHex);
  b.at(5) = std::byte{0xf1};
  const Raw raw(b);
  irr_reply r{};
  ASSERT_EQ(irr_reply_decode(raw.data(), raw.size(), &r), 0);
  EXPECT_EQ(r.flags & 0x0fU, 1U);
}

// ---- T3.34: tracker ----

class Tracker {
 public:
  explicit Tracker(std::uint32_t cap) : ring_(cap) { irr_tracker_init(&t, ring_.data(), cap); }
  void sent(std::uint64_t seq, std::uint64_t hash, std::uint64_t when, bool valid = true) {
    irr_sent s{};
    s.last_seq = seq;
    s.expected_hash = hash;
    s.sent_at = when;
    s.payload_len = 100;
    s.hash_valid = valid ? 1 : 0;
    s.timed = 1;
    irr_tracker_sent(&t, &s);
  }
  int reply(std::uint64_t seq, std::uint64_t hash, std::uint8_t flags = 0) {
    irr_reply r{};
    r.flags = flags;
    r.count = 1;
    r.last_seq = seq;
    r.hash = hash;
    out = irr_sent{};
    const int code = irr_tracker_reply(&t, &r, &out);
    EXPECT_EQ(t.matched, t.hash_ok + t.hash_bad + t.hash_skipped);  // SPEC 14.6
    return code;
  }
  void expect(std::uint64_t sent_n, std::uint64_t matched, std::uint64_t ok, std::uint64_t bad,
              std::uint64_t skipped, std::uint64_t none, std::uint64_t unknown) const {
    EXPECT_EQ(t.sent, sent_n);
    EXPECT_EQ(t.matched, matched);
    EXPECT_EQ(t.hash_ok, ok);
    EXPECT_EQ(t.hash_bad, bad);
    EXPECT_EQ(t.hash_skipped, skipped);
    EXPECT_EQ(t.no_reply, none);
    EXPECT_EQ(t.unknown_reply, unknown);
  }
  irr_tracker t{};
  irr_sent out{};

 private:
  std::vector<irr_sent> ring_;
};

TEST(ReplayTracker, T3_34_Script) {  // TESTING 6, tracker script, capacity 4
  Tracker k(4);
  k.sent(10, 0xaa, 100);
  k.sent(12, 0xbb, 200);
  k.sent(15, 0xcc, 300);
  k.expect(3, 0, 0, 0, 0, 0, 0);
  ASSERT_EQ(k.reply(10, 0xaa), 1);
  EXPECT_EQ(160 - k.out.sent_at, 60U);
  EXPECT_EQ(k.out.last_seq, 10U);
  EXPECT_EQ(k.out.payload_len, 100U);
  k.expect(3, 1, 1, 0, 0, 0, 0);
  ASSERT_EQ(k.reply(15, 0xcd), 1);
  EXPECT_EQ(390 - k.out.sent_at, 90U);
  k.expect(3, 2, 1, 1, 0, 1, 0);
  EXPECT_EQ(k.reply(12, 0xbb), 0);
  k.expect(3, 2, 1, 1, 0, 1, 1);
  for (std::uint64_t s = 20; s <= 24; ++s) k.sent(s, 0x1, 500 + s, s != 24);
  k.expect(8, 2, 1, 1, 0, 2, 1);
  ASSERT_EQ(k.reply(24, 0x99), 1);
  k.expect(8, 3, 1, 1, 1, 5, 1);
  k.sent(30, 0xdd, 900);
  ASSERT_EQ(k.reply(30, 0xee, 1), 1);
  k.expect(9, 4, 1, 1, 2, 5, 1);
}
TEST(ReplayTracker, SecondReplyIsUnknown) {  // SPEC 14.6
  Tracker k(4);
  k.sent(5, 0xaa, 1);
  EXPECT_EQ(k.reply(5, 0xaa), 1);
  EXPECT_EQ(k.reply(5, 0xaa), 0);
  EXPECT_EQ(k.reply(6, 0xaa), 0);
  k.expect(1, 1, 1, 0, 0, 0, 2);
}
TEST(ReplayTracker, UnknownReplyPassesNothingOver) {  // an unmatched reply must not age entries
  Tracker k(4);
  k.sent(5, 0xaa, 1);
  k.sent(9, 0xbb, 2);
  EXPECT_EQ(k.reply(7, 0), 0);
  k.expect(2, 0, 0, 0, 0, 0, 1);
  EXPECT_EQ(k.reply(5, 0xaa), 1);
  EXPECT_EQ(k.reply(9, 0xbb), 1);
  k.expect(2, 2, 2, 0, 0, 0, 1);
}
TEST(ReplayTracker, AgainstAList) {  // random scripts, many capacities
  Rng rng(seed_base() + 53);
  for (const std::uint32_t cap : {1U, 2U, 4U, 7U, 128U, 1024U}) {
    Tracker k(cap);
    struct Entry {
      std::uint64_t seq, hash, when;
      bool valid;
    };
    std::vector<Entry> model;
    std::uint64_t next = 0, matched = 0, ok = 0, bad = 0, skipped = 0, none = 0, unknown = 0, sent = 0;
    for (int i = 0; i < 20'000; ++i) {
      if (rng.below(5) < 3) {
        next += rng.between(1, 4);
        if (model.size() == cap) {
          model.erase(model.begin());
          ++none;
        }
        const Entry e{next, rng.below(3), rng.next(), rng.below(8) != 0};
        model.push_back(e);
        k.sent(e.seq, e.hash, e.when, e.valid);
        ++sent;
      } else {
        const std::uint64_t seq = next - std::min<std::uint64_t>(next, rng.below(12));
        const std::uint64_t hash = rng.below(3);
        const auto flags = static_cast<std::uint8_t>(rng.below(8) == 0 ? 1 : 0);
        const auto it = std::find_if(model.begin(), model.end(), [seq](const Entry& e) { return e.seq == seq; });
        const int code = k.reply(seq, hash, flags);
        if (it == model.end()) {
          ++unknown;
          ASSERT_EQ(code, 0);
        } else {
          ASSERT_EQ(code, 1);
          ASSERT_EQ(k.out.sent_at, it->when);
          ++matched;
          if (!it->valid || flags != 0) {
            ++skipped;
          } else if (it->hash == hash) {
            ++ok;
          } else {
            ++bad;
          }
          none += static_cast<std::uint64_t>(it - model.begin());
          model.erase(model.begin(), it + 1);
        }
      }
      k.expect(sent, matched, ok, bad, skipped, none, unknown);
      ASSERT_FALSE(HasFailure()) << "step " << i << " capacity " << cap;
    }
  }
}

// ---- T3.35: histogram ----

std::unique_ptr<irr_hist> hist(const std::vector<std::uint64_t>& values) {
  auto h = std::make_unique<irr_hist>();
  std::memset(h.get(), 0, sizeof(irr_hist));
  for (const std::uint64_t v : values) irr_hist_add(h.get(), v);
  return h;
}
std::uint32_t percentile(const irr_hist& h, std::uint32_t p10000) {
  std::uint32_t us = 0xdeadbeef;
  EXPECT_EQ(irr_hist_percentile(&h, p10000, &us), 1);
  return us;
}

TEST(ReplayHistogram, T3_35_Vectors) {  // SPEC 14.6
  const auto a = hist({1, 2, 2, 3, 10});
  EXPECT_EQ(percentile(*a, 5'000), 2U);
  EXPECT_EQ(percentile(*a, 9'000), 10U);
  EXPECT_EQ(percentile(*a, 9'900), 10U);
  std::vector<std::uint64_t> thousand;
  for (std::uint64_t i = 1; i <= 1'000; ++i) thousand.push_back(i);
  const auto b = hist(thousand);
  EXPECT_EQ(percentile(*b, 5'000), 500U);
  EXPECT_EQ(percentile(*b, 9'000), 900U);
  EXPECT_EQ(percentile(*b, 9'900), 990U);
  EXPECT_EQ(percentile(*b, 9'990), 999U);
  EXPECT_EQ(percentile(*b, 10'000), 1'000U);
}
TEST(ReplayHistogram, PercentileZeroIsTheSmallestValue) {  // SPEC 14.6: the rank is at least 1
  irr_hist h{};
  irr_hist_add(&h, 7);
  irr_hist_add(&h, 9);
  std::uint32_t us = 0;
  EXPECT_EQ(irr_hist_percentile(&h, 0, &us), 1);
  EXPECT_EQ(us, 7U);
}
TEST(ReplayHistogram, T3_35_Overflow) {
  const auto h = hist({5'000});
  EXPECT_EQ(h->overflow, 1U);
  EXPECT_EQ(h->max, 5'000U);
  EXPECT_EQ(h->n, 1U);
  std::uint32_t us = 0;
  EXPECT_EQ(irr_hist_percentile(h.get(), 10'000, &us), 0);
  const auto edge = hist({0, 4'095, 4'096});
  EXPECT_EQ(edge->overflow, 1U);
  EXPECT_EQ(percentile(*edge, 5'000), 4'095U);
  EXPECT_EQ(irr_hist_percentile(edge.get(), 10'000, &us), 0);
  const auto empty = hist({});
  EXPECT_LT(irr_hist_percentile(empty.get(), 5'000, &us), 0);
}
TEST(ReplayHistogram, NearestRankAgainstASortedList) {
  Rng rng(seed_base() + 54);
  for (int round = 0; round < 100; ++round) {
    std::vector<std::uint64_t> v(static_cast<std::size_t>(rng.between(1, 400)));
    for (std::uint64_t& x : v) x = rng.below(round % 2 == 0 ? 4'096 : 6'000);
    const auto h = hist(v);
    std::sort(v.begin(), v.end());
    EXPECT_EQ(h->max, v.back());
    for (const std::uint32_t p : {1U, 100U, 5'000U, 9'000U, 9'900U, 9'990U, 9'999U, 10'000U}) {
      const std::uint64_t k = (v.size() * std::uint64_t{p} + 9'999) / 10'000;
      const std::uint64_t want = v.at(static_cast<std::size_t>(k - 1));
      std::uint32_t us = 0;
      const int code = irr_hist_percentile(h.get(), p, &us);
      ASSERT_EQ(code, want > 4'095 ? 0 : 1);
      if (code == 1) {
        ASSERT_EQ(us, want);
      }
    }
  }
}

}  // namespace
}  // namespace irrtest
