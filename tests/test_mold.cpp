// T2.01 to T2.09: the MoldUDP64 decoder (TESTING 4.1, SPEC 9).
#include <gtest/gtest.h>

#include <cstdint>
#include <limits>
#include <string>

#include "irr/mold.hpp"
#include "support/bytes.hpp"
#include "support/rng.hpp"

namespace irrtest {
namespace {

using irr::mold::DecodeStatus;
using irr::mold::PacketKind;
using irr::mold::PacketView;
using irr::mold::decode;
using irr::mold::skip_blocks;

Bytes heartbeat() { return hex("49 52 52 54 45 53 54 30 30 31 00 00 00 00 00 00 00 17 00 00"); }
Bytes end_of_session() { return hex("49 52 52 54 45 53 54 30 30 31 00 00 00 00 00 00 00 17 ff ff"); }
Bytes data_packet() {
  return hex(
      "49 52 52 54 45 53 54 30 30 31 00 00 00 00 00 00 00 13 00 02 00 13 44 ff fe 00 01 1f 1a ce d9 f0 11 80 00 00 "
      "00 00 00 00 01 00 13 44 00 07 00 00 1f 1a ce d9 f0 12 00 00 00 00 00 00 03 eb");
}
std::string session_of(const PacketView& p) { return {p.session.begin(), p.session.end()}; }

PacketView sentinel() {
  PacketView p{};
  p.session.fill('#');
  p.seq = 0xabcdef;
  p.count = 777;
  p.kind = PacketKind::EndOfSession;
  return p;
}
void expect_status(const Bytes& datagram, DecodeStatus want) {
  const HeapCopy copy(datagram);
  PacketView p = sentinel();
  EXPECT_EQ(decode(copy.view(), p), want);
  EXPECT_TRUE(session_of(p) == "##########" && p.seq == 0xabcdef && p.count == 777 &&
              p.kind == PacketKind::EndOfSession && p.blocks.empty())
      << "a failing decode must leave the output unchanged";
}

TEST(Mold, T2_01_Heartbeat) {
  const Bytes b = heartbeat();
  PacketView p = sentinel();
  ASSERT_EQ(decode(b, p), DecodeStatus::Ok);
  EXPECT_EQ(p.kind, PacketKind::Heartbeat);
  EXPECT_EQ(session_of(p), "IRRTEST001");
  EXPECT_EQ(p.seq, 23U);
  EXPECT_EQ(p.count, 0U);
  EXPECT_TRUE(p.blocks.empty());
}

TEST(Mold, T2_02_EndOfSession) {
  const Bytes b = end_of_session();
  PacketView p = sentinel();
  ASSERT_EQ(decode(b, p), DecodeStatus::Ok);
  EXPECT_EQ(p.kind, PacketKind::EndOfSession);
  EXPECT_EQ(session_of(p), "IRRTEST001");
  EXPECT_EQ(p.seq, 23U);
  EXPECT_EQ(p.count, 0U);
  EXPECT_TRUE(p.blocks.empty());
}

TEST(Mold, T2_03_Data) {
  const Bytes b = data_packet();
  ASSERT_EQ(b.size(), 62U);
  PacketView p = sentinel();
  ASSERT_EQ(decode(b, p), DecodeStatus::Ok);
  EXPECT_EQ(p.kind, PacketKind::Data);
  EXPECT_EQ(session_of(p), "IRRTEST001");
  EXPECT_EQ(p.seq, 19U);
  EXPECT_EQ(p.count, 2U);
  ASSERT_EQ(p.blocks.size(), 42U);
  EXPECT_EQ(p.blocks.data(), b.data() + 20);
  EXPECT_EQ(read_uint(p.blocks, 0, 2), 19U);
  EXPECT_EQ(read_uint(p.blocks, 2, 3), 0x44fffeU);
}

TEST(Mold, T2_04_TooShort) {
  for (std::size_t n = 0; n < 20; ++n) {
    Bytes b = heartbeat();
    b.resize(n);
    expect_status(b, DecodeStatus::TooShort);
  }
}

TEST(Mold, T2_05_Truncated) {
  for (std::size_t n = 20; n < 62; ++n) {
    Bytes b = data_packet();
    b.resize(n);
    expect_status(b, DecodeStatus::Truncated);
  }
}

TEST(Mold, T2_06_TrailingAndWrongCount) {
  Bytes plus = data_packet();
  plus.push_back(std::byte{0});
  expect_status(plus, DecodeStatus::Trailing);
  Bytes one = data_packet();
  one.at(19) = std::byte{1};
  expect_status(one, DecodeStatus::Trailing);
  Bytes three = data_packet();
  three.at(19) = std::byte{3};
  expect_status(three, DecodeStatus::Truncated);
}

TEST(Mold, T2_07_BytesAfterHeartbeatAndEnd) {
  Bytes h = heartbeat();
  h.push_back(std::byte{0});
  expect_status(h, DecodeStatus::Trailing);
  Bytes e = end_of_session();
  e.push_back(std::byte{0});
  expect_status(e, DecodeStatus::Trailing);
}

TEST(Mold, T2_08_EmptyBlock) {
  Bytes b = downstream_header("IRRTEST001", 5, 1);
  b.resize(22, std::byte{0});
  PacketView p = sentinel();
  ASSERT_EQ(decode(b, p), DecodeStatus::Ok);
  EXPECT_EQ(p.kind, PacketKind::Data);
  EXPECT_EQ(p.count, 1U);
  EXPECT_EQ(p.blocks.size(), 2U);
}

TEST(Mold, T2_09_HighestSequence) {  // SPEC 9.3: the decoder accepts it, the arbiter ignores it
  Bytes b = downstream_header("IRRTEST001", std::numeric_limits<std::uint64_t>::max(), 1);
  append_block(b, hex("41"));
  PacketView p = sentinel();
  ASSERT_EQ(decode(b, p), DecodeStatus::Ok);
  EXPECT_EQ(p.seq, std::numeric_limits<std::uint64_t>::max());
  EXPECT_EQ(p.count, 1U);
}

TEST(Mold, SkipBlocks) {  // SPEC 9.2: skip <= count
  Bytes b = downstream_header("IRRTEST001", 1, 4);
  append_block(b, hex("41 42"));
  append_block(b, {});
  append_block(b, hex("43"));
  append_block(b, hex("44 45 46"));
  PacketView p{};
  ASSERT_EQ(decode(b, p), DecodeStatus::Ok);
  const std::array<std::size_t, 5> offsets{0, 4, 6, 9, 14};
  for (std::uint16_t skip = 0; skip <= 4; ++skip) {
    const View rest = skip_blocks(p, skip);
    EXPECT_EQ(rest.size(), p.blocks.size() - offsets.at(skip)) << skip;
    if (!rest.empty()) {
      EXPECT_EQ(rest.data(), p.blocks.data() + offsets.at(skip)) << skip;
    }
  }
}

// The property behind T2.10: Ok exactly when 20 + sum of (2 + length) is the size.
TEST(Mold, PropertyOnRandomPackets) {
  Rng rng(seed_base() + 21);
  for (int i = 0; i < 100'000; ++i) {
    const std::uint64_t pick = rng.below(20);
    const auto count = static_cast<std::uint16_t>(pick == 0 ? 65535U : rng.below(6));
    Bytes b = downstream_header("IRRTEST001", rng.next(), count);
    const std::uint64_t blocks = count == 65535 ? 0 : count;
    for (std::uint64_t k = 0; k < blocks; ++k) {
      append_block(b, Bytes(static_cast<std::size_t>(rng.below(8)), static_cast<std::byte>(rng.below(256))));
    }
    const std::size_t whole = b.size();
    const std::uint64_t change = rng.below(4);
    if (change == 0) b.resize(static_cast<std::size_t>(rng.below(whole + 1)));
    if (change == 1) b.resize(whole + static_cast<std::size_t>(rng.below(5)), std::byte{0});
    if (change == 2 && whole > 20) {
      b.at(20 + static_cast<std::size_t>(rng.below(whole - 20))) = static_cast<std::byte>(rng.below(256));
    }
    // What SPEC 9.3 says, walked with plain arithmetic.
    DecodeStatus want = DecodeStatus::Ok;
    if (b.size() < 20) {
      want = DecodeStatus::TooShort;
    } else if (count == 0 || count == 65535) {
      want = b.size() == 20 ? DecodeStatus::Ok : DecodeStatus::Trailing;
    } else {
      std::size_t at = 20;
      for (std::uint16_t k = 0; k < count && want == DecodeStatus::Ok; ++k) {
        if (b.size() - at < 2) {
          want = DecodeStatus::Truncated;
          break;
        }
        const auto len = static_cast<std::size_t>(read_uint(b, at, 2));
        if (b.size() - at - 2 < len) {
          want = DecodeStatus::Truncated;
          break;
        }
        at += 2 + len;
      }
      if (want == DecodeStatus::Ok && at != b.size()) want = DecodeStatus::Trailing;
    }
    const HeapCopy copy(b);
    PacketView p = sentinel();
    ASSERT_EQ(decode(copy.view(), p), want);
    if (want == DecodeStatus::Ok) {
      ASSERT_EQ(p.blocks.size(), b.size() - 20);
      ASSERT_EQ(skip_blocks(p, p.count).size(), 0U);
    }
  }
}

}  // namespace
}  // namespace irrtest
