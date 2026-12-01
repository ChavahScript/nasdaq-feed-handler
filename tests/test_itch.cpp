// T1.01 to T1.22: the ITCH parser (TESTING 3, SPEC 4 and 5).
#include <gtest/gtest.h>

#include <array>
#include <string>
#include <variant>
#include <vector>

#include "irr/itch.hpp"
#include "support/bytes.hpp"
#include "support/rng.hpp"

namespace irrtest {
namespace {

using irr::itch::Event;
using irr::itch::ParseStatus;
namespace itch = irr::itch;

// ---- the vectors of SPEC 5.4, with the expected fields ----

struct Vector {
  std::string name;
  Bytes bytes;
  void (*check)(const Event&);
};

void expect_header(const itch::Header& h, std::uint16_t locate, std::uint16_t tracking, std::uint64_t ts) {
  EXPECT_EQ(h.locate, locate);
  EXPECT_EQ(h.tracking, tracking);
  EXPECT_EQ(h.timestamp_ns, ts);
}
template <std::size_t N>
std::string str(const std::array<char, N>& a) {
  return {a.begin(), a.end()};
}
template <class T>
const T* as(const Event& e) {
  const T* p = std::get_if<T>(&e);
  EXPECT_NE(p, nullptr) << "wrong alternative, index " << e.index();
  return p;
}

const std::vector<Vector>& vectors() {
  static const std::vector<Vector> all{
      {"T1.01", hex("53 00 00 00 00 09 d2 92 29 e0 00 4f"),
       [](const Event& e) {
         if (const auto* m = as<itch::SystemEvent>(e)) {
           expect_header(m->h, 0, 0, 10800000000000U);
           EXPECT_EQ(m->code, 'O');
         }
       }},
      {"T1.02",
       hex("52 00 07 00 00 09 d2 92 29 e3 e8 49 52 52 41 20 20 20 20 4e 20 00 00 00 64 4e 43 5a 20 50 4e 20 31 4e "
           "00 00 00 00 4e"),
       [](const Event& e) {
         if (const auto* m = as<itch::StockDirectory>(e)) {
           expect_header(m->h, 7, 0, 10800000001000U);
           EXPECT_EQ(str(m->stock), "IRRA    ");
           EXPECT_EQ(m->market_category, 'N');
           EXPECT_EQ(m->round_lot, 100U);
           EXPECT_EQ(m->authenticity, 'P');
         }
       }},
      {"T1.03",
       hex("41 00 07 00 00 1f 1a ce d9 f0 01 00 00 00 00 00 00 03 e9 42 00 00 01 f4 49 52 52 41 20 20 20 20 00 01 "
           "86 a0"),
       [](const Event& e) {
         if (const auto* m = as<itch::AddOrder>(e)) {
           expect_header(m->h, 7, 0, 34200000000001U);
           EXPECT_EQ(m->ref, 1001U);
           EXPECT_EQ(m->side, itch::Side::Buy);
           EXPECT_EQ(m->shares, 500U);
           EXPECT_EQ(str(m->stock), "IRRA    ");
           EXPECT_EQ(m->price, 100000U);
           EXPECT_FALSE(m->attributed);
         }
       }},
      {"T1.04",
       hex("46 00 07 00 00 1f 1a ce d9 f0 03 00 00 00 00 00 00 03 eb 53 00 00 00 c8 49 52 52 41 20 20 20 20 00 01 "
           "88 94 54 45 53 54"),
       [](const Event& e) {
         if (const auto* m = as<itch::AddOrder>(e)) {
           expect_header(m->h, 7, 0, 34200000000003U);
           EXPECT_EQ(m->ref, 1003U);
           EXPECT_EQ(m->side, itch::Side::Sell);
           EXPECT_EQ(m->shares, 200U);
           EXPECT_EQ(str(m->stock), "IRRA    ");
           EXPECT_EQ(m->price, 100500U);
           EXPECT_TRUE(m->attributed);
           EXPECT_EQ(str(m->mpid), "TEST");
         }
       }},
      {"T1.05",
       hex("45 00 07 00 02 1f 1a ce d9 f0 05 00 00 00 00 00 00 03 e9 00 00 00 c8 00 00 00 00 00 00 13 89"),
       [](const Event& e) {
         if (const auto* m = as<itch::OrderExecuted>(e)) {
           expect_header(m->h, 7, 2, 34200000000005U);
           EXPECT_EQ(m->ref, 1001U);
           EXPECT_EQ(m->shares, 200U);
           EXPECT_EQ(m->match, 5001U);
         }
       }},
      {"T1.06",
       hex("43 00 07 00 02 1f 1a ce d9 f0 06 00 00 00 00 00 00 03 eb 00 00 00 32 00 00 00 00 00 00 13 8a 59 00 01 "
           "88 30"),
       [](const Event& e) {
         if (const auto* m = as<itch::OrderExecutedWithPrice>(e)) {
           expect_header(m->h, 7, 2, 34200000000006U);
           EXPECT_EQ(m->ref, 1003U);
           EXPECT_EQ(m->shares, 50U);
           EXPECT_EQ(m->match, 5002U);
           EXPECT_TRUE(m->printable);
           EXPECT_EQ(m->price, 100400U);
         }
       }},
      {"T1.07", hex("58 00 07 00 00 1f 1a ce d9 f0 07 00 00 00 00 00 00 03 ea 00 00 00 64"),
       [](const Event& e) {
         if (const auto* m = as<itch::OrderCancel>(e)) {
           expect_header(m->h, 7, 0, 34200000000007U);
           EXPECT_EQ(m->ref, 1002U);
           EXPECT_EQ(m->shares, 100U);
         }
       }},
      {"T1.08", hex("44 00 07 00 00 1f 1a ce d9 f0 12 00 00 00 00 00 00 03 eb"),
       [](const Event& e) {
         if (const auto* m = as<itch::OrderDelete>(e)) {
           expect_header(m->h, 7, 0, 34200000000018U);
           EXPECT_EQ(m->ref, 1003U);
         }
       }},
      {"T1.09",
       hex("55 00 07 00 00 1f 1a ce d9 f0 08 00 00 00 00 00 00 03 ea 00 00 00 00 00 00 03 ed 00 00 01 90 00 01 87 "
           "04"),
       [](const Event& e) {
         if (const auto* m = as<itch::OrderReplace>(e)) {
           expect_header(m->h, 7, 0, 34200000000008U);
           EXPECT_EQ(m->old_ref, 1002U);
           EXPECT_EQ(m->new_ref, 1005U);
           EXPECT_EQ(m->shares, 400U);
           EXPECT_EQ(m->price, 100100U);
         }
       }},
      {"T1.10",
       hex("50 00 07 00 02 1f 1a ce d9 f0 09 00 00 00 00 00 00 00 00 42 00 00 00 19 49 52 52 41 20 20 20 20 00 01 "
           "87 cc 00 00 00 00 00 00 13 8b"),
       [](const Event& e) {
         if (const auto* m = as<itch::Trade>(e)) {
           expect_header(m->h, 7, 2, 34200000000009U);
           EXPECT_EQ(m->ref, 0U);
           EXPECT_EQ(m->side, 'B');
           EXPECT_EQ(m->shares, 25U);
           EXPECT_EQ(str(m->stock), "IRRA    ");
           EXPECT_EQ(m->price, 100300U);
           EXPECT_EQ(m->match, 5003U);
         }
       }},
      {"T1.11",
       hex("51 00 07 00 02 1f 1a ce d9 f0 14 00 00 00 01 2a 05 f2 00 49 52 52 41 20 20 20 20 00 01 87 cc 00 00 00 "
           "00 00 00 13 8e 43"),
       [](const Event& e) {
         if (const auto* m = as<itch::CrossTrade>(e)) {
           expect_header(m->h, 7, 2, 34200000000020U);
           EXPECT_EQ(m->shares, 5000000000U);
           EXPECT_EQ(str(m->stock), "IRRA    ");
           EXPECT_EQ(m->price, 100300U);
           EXPECT_EQ(m->match, 5006U);
           EXPECT_EQ(m->cross_type, 'C');
         }
       }},
      {"T1.12", hex("42 00 07 00 02 1f 1a ce d9 f0 15 00 00 00 00 00 00 13 8a"),
       [](const Event& e) {
         if (const auto* m = as<itch::BrokenTrade>(e)) {
           expect_header(m->h, 7, 2, 34200000000021U);
           EXPECT_EQ(m->match, 5002U);
         }
       }},
      {"T1.19 high bits",
       hex("41 ff fe 00 01 1f 1a ce d9 f0 04 80 00 00 00 00 00 00 01 53 80 00 00 01 49 52 52 42 20 20 20 20 77 35 "
           "94 00"),
       [](const Event& e) {
         if (const auto* m = as<itch::AddOrder>(e)) {
           expect_header(m->h, 65534, 1, 34200000000004U);
           EXPECT_EQ(m->ref, 9223372036854775809U);
           EXPECT_EQ(m->side, itch::Side::Sell);
           EXPECT_EQ(m->shares, 2147483649U);
           EXPECT_EQ(str(m->stock), "IRRB    ");
           EXPECT_EQ(m->price, 2000000000U);
           EXPECT_FALSE(m->attributed);
         }
       }},
      {"T1.19 all ones",
       hex("41 ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff 42 ff ff ff ff 5a 5a 5a 5a 5a 5a 5a 5a ff ff "
           "ff ff"),
       [](const Event& e) {
         if (const auto* m = as<itch::AddOrder>(e)) {
           expect_header(m->h, 65535, 65535, 281474976710655U);
           EXPECT_EQ(m->ref, 18446744073709551615U);
           EXPECT_EQ(m->side, itch::Side::Buy);
           EXPECT_EQ(m->shares, 4294967295U);
           EXPECT_EQ(str(m->stock), "ZZZZZZZZ");
           EXPECT_EQ(m->price, 4294967295U);
           EXPECT_FALSE(m->attributed);
         }
       }},
  };
  return all;
}

void run_vector(std::size_t index) {
  const Vector& v = vectors().at(index);
  SCOPED_TRACE(v.name);
  Event e;
  ASSERT_EQ(itch::parse(v.bytes, e), ParseStatus::Ok);
  v.check(e);
}

// A value that no test input produces, to see whether a failing parse touched the output (SPEC 5.2).
Event sentinel() { return itch::OrderCancel{{0x1234, 0x5678, 0x9abc}, 0xdef0, 0x4321}; }
bool is_sentinel(const Event& e) {
  const auto* m = std::get_if<itch::OrderCancel>(&e);
  return m != nullptr && m->h.locate == 0x1234 && m->h.tracking == 0x5678 && m->h.timestamp_ns == 0x9abc &&
         m->ref == 0xdef0 && m->shares == 0x4321;
}
void expect_status(View msg, ParseStatus want) {
  Event e = sentinel();
  EXPECT_EQ(itch::parse(msg, e), want);
  EXPECT_TRUE(is_sentinel(e)) << "a failing parse must leave the output unchanged";
}

// ---- T1.01 to T1.12, SPEC 5.4 ----

TEST(Itch, T1_01_SystemEvent) { run_vector(0); }
TEST(Itch, T1_02_StockDirectory) { run_vector(1); }
TEST(Itch, T1_03_AddOrder) { run_vector(2); }
TEST(Itch, T1_04_AddOrderMpid) { run_vector(3); }
TEST(Itch, T1_05_OrderExecuted) { run_vector(4); }
TEST(Itch, T1_06_OrderExecutedWithPrice) { run_vector(5); }
TEST(Itch, T1_07_OrderCancel) { run_vector(6); }
TEST(Itch, T1_08_OrderDelete) { run_vector(7); }
TEST(Itch, T1_09_OrderReplace) { run_vector(8); }
TEST(Itch, T1_10_Trade) { run_vector(9); }
TEST(Itch, T1_11_CrossTrade) { run_vector(10); }
TEST(Itch, T1_12_BrokenTrade) { run_vector(11); }

TEST(Itch, T1_13_HeaderOnlyTypes) {  // SPEC 5.4, last paragraph; 4.3 for the list
  constexpr std::array<char, 11> types{'H', 'Y', 'L', 'V', 'W', 'K', 'J', 'h', 'I', 'N', 'O'};
  for (const char type : types) {
    SCOPED_TRACE(type);
    Event e;
    ASSERT_EQ(itch::parse(header_only(type, type_length(type)), e), ParseStatus::Ok);
    if (const auto* m = as<itch::Other>(e)) {
      expect_header(m->h, 258, 772, 5523445909770U);
      EXPECT_EQ(m->type, type);
    }
  }
}

TEST(Itch, T1_14_WrongLengthEveryType) {  // SPEC 5.2 check 3
  int cases = 0;
  for (const TypeLength& t : kTypes) {
    SCOPED_TRACE(t.type);
    expect_status(header_only(t.type, t.length - 1), ParseStatus::BadLength);
    expect_status(header_only(t.type, t.length + 1), ParseStatus::BadLength);
    cases += 2;
  }
  EXPECT_EQ(cases, 46);
}

TEST(Itch, T1_14b_EveryOtherLength) {  // the same rule, all sizes from 1 to 100
  for (const TypeLength& t : kTypes) {
    for (std::size_t n = 1; n <= 100; ++n) {
      if (n == t.length) continue;
      SCOPED_TRACE(n);
      expect_status(header_only(t.type, n), ParseStatus::BadLength);
    }
  }
}

TEST(Itch, T1_15_Empty) {
  expect_status(View{}, ParseStatus::Empty);
  const std::byte one{0x41};
  expect_status(View{&one, 0}, ParseStatus::Empty);
}

TEST(Itch, T1_16_UnknownTypes) {  // SPEC 5.3: a type byte of 128 or more must not become a negative index
  int cases = 0;
  for (unsigned b = 0; b < 256; ++b) {
    const char type = static_cast<char>(static_cast<unsigned char>(b));
    if (type_length(type) != 0) continue;
    for (const std::size_t n : {std::size_t{1}, std::size_t{12}, std::size_t{36}}) {
      expect_status(HeapCopy(header_only(type, n)).view(), ParseStatus::UnknownType);
      ++cases;
    }
  }
  EXPECT_EQ(cases, 699);
}

TEST(Itch, MessageLengthTable) {  // SPEC 4.3 and 5.1
  for (unsigned b = 0; b < 256; ++b) {
    const char type = static_cast<char>(static_cast<unsigned char>(b));
    EXPECT_EQ(itch::message_length(type), type_length(type)) << "type byte " << b;
  }
}

TEST(Itch, T1_17_BadSide) {
  for (const std::size_t v : {std::size_t{2}, std::size_t{3}}) {
    for (const unsigned b : {0x00U, 0x20U, 0x62U, 0x73U, 0xffU}) {
      Bytes m = vectors().at(v).bytes;
      m.at(19) = static_cast<std::byte>(b);
      expect_status(m, ParseStatus::BadField);
    }
  }
}

TEST(Itch, T1_17b_AllSideBytes) {
  for (const std::size_t v : {std::size_t{2}, std::size_t{3}}) {
    for (unsigned b = 0; b < 256; ++b) {
      Bytes m = vectors().at(v).bytes;
      m.at(19) = static_cast<std::byte>(b);
      Event e;
      const bool good = b == 'B' || b == 'S';
      EXPECT_EQ(itch::parse(m, e), good ? ParseStatus::Ok : ParseStatus::BadField) << b;
    }
  }
}

TEST(Itch, T1_18_BadPrintable) {
  for (const unsigned b : {0x00U, 0x79U, 0x6eU, 0xffU}) {
    Bytes m = vectors().at(5).bytes;
    m.at(31) = static_cast<std::byte>(b);
    expect_status(m, ParseStatus::BadField);
  }
  Bytes no = vectors().at(5).bytes;
  no.at(31) = std::byte{'N'};
  Event e;
  ASSERT_EQ(itch::parse(no, e), ParseStatus::Ok);
  if (const auto* m = as<itch::OrderExecutedWithPrice>(e)) {
    EXPECT_FALSE(m->printable);
  }
}

TEST(Itch, NothingElseIsValidated) {  // SPEC 5.2: no time, price or symbol check, and the P side is free
  Bytes trade = vectors().at(9).bytes;
  trade.at(19) = std::byte{0xff};
  Event e;
  EXPECT_EQ(itch::parse(trade, e), ParseStatus::Ok);
  Bytes add(36, std::byte{0});
  add.at(0) = std::byte{'A'};
  add.at(19) = std::byte{'S'};
  EXPECT_EQ(itch::parse(add, e), ParseStatus::Ok);
}

TEST(Itch, T1_19_HighBits) { run_vector(12); }
TEST(Itch, T1_19_AllOnes) { run_vector(13); }

TEST(Itch, T1_20_AnyAlignment) {  // SPEC 5.3: works at any address
  for (const Vector& v : vectors()) {
    SCOPED_TRACE(v.name);
    for (std::size_t shift = 1; shift <= 7; ++shift) {
      const HeapCopy copy(v.bytes, shift);
      Event e;
      ASSERT_EQ(itch::parse(copy.view(), e), ParseStatus::Ok);
      v.check(e);
    }
  }
}

TEST(Itch, T1_21_PrefixesInExactBlocks) {
  for (const Vector& v : vectors()) {
    SCOPED_TRACE(v.name);
    for (std::size_t n = 0; n < v.bytes.size(); ++n) {
      const HeapCopy copy(View(v.bytes).first(n));
      expect_status(copy.view(), n == 0 ? ParseStatus::Empty : ParseStatus::BadLength);
    }
    const HeapCopy full(v.bytes);
    Event e;
    ASSERT_EQ(itch::parse(full.view(), e), ParseStatus::Ok);
    v.check(e);
  }
}

// ---- T1.22: encode with the test helper, parse, compare every field ----

struct RandomMessage {
  Rng rng;
  Hdr h;
  explicit RandomMessage(std::uint64_t seed) : rng(seed) {}
  void header() {
    h.locate = static_cast<std::uint16_t>(rng.next());
    h.tracking = static_cast<std::uint16_t>(rng.next());
    h.ts = rng.next() & 0xffffffffffffU;
  }
  std::uint64_t u64() { return rng.next(); }
  std::uint32_t u32() { return static_cast<std::uint32_t>(rng.next()); }
  char chr() { return static_cast<char>(static_cast<unsigned char>(rng.next() & 0xffU)); }
  template <std::size_t N>
  std::array<char, N> text() {
    std::array<char, N> a{};
    for (char& c : a) c = chr();
    return a;
  }
  void same_header(const itch::Header& got) const {
    ASSERT_EQ(got.locate, h.locate);
    ASSERT_EQ(got.tracking, h.tracking);
    ASSERT_EQ(got.timestamp_ns, h.ts);
  }
};

constexpr int kRounds = 100'000;

template <class T>
void parse_as(const Bytes& b, T& out) {
  Event e = sentinel();
  ASSERT_EQ(itch::parse(b, e), ParseStatus::Ok);
  const T* p = std::get_if<T>(&e);
  ASSERT_NE(p, nullptr);
  out = *p;
}

TEST(ItchRoundTrip, T1_22_S) {
  RandomMessage r(seed_base() + 1);
  for (int i = 0; i < kRounds && !HasFatalFailure(); ++i) {
    r.header();
    const char code = r.chr();
    itch::SystemEvent m{};
    parse_as(msg_system(r.h, code), m);
    r.same_header(m.h);
    ASSERT_EQ(m.code, code);
  }
}

TEST(ItchRoundTrip, T1_22_R) {
  RandomMessage r(seed_base() + 2);
  for (int i = 0; i < kRounds && !HasFatalFailure(); ++i) {
    r.header();
    const auto stock = r.text<8>();
    const char category = r.chr();
    const char authenticity = r.chr();
    const std::uint32_t lot = r.u32();
    Writer w = head('R', r.h);
    w.text(stock).chr(category).chr(r.chr()).uint(lot, 4).text(r.text<4>()).chr(authenticity).text(r.text<9>());
    itch::StockDirectory m{};
    parse_as(w.take(), m);
    r.same_header(m.h);
    ASSERT_EQ(m.stock, stock);
    ASSERT_EQ(m.market_category, category);
    ASSERT_EQ(m.round_lot, lot);
    ASSERT_EQ(m.authenticity, authenticity);
  }
}

void round_trip_add(bool attributed, std::uint64_t seed) {
  RandomMessage r(seed);
  for (int i = 0; i < kRounds && !testing::Test::HasFatalFailure(); ++i) {
    r.header();
    const std::uint64_t ref = r.u64();
    const char side = (r.u64() & 1U) != 0 ? 'B' : 'S';
    const std::uint32_t shares = r.u32();
    const std::uint32_t price = r.u32();
    const auto stock = r.text<8>();
    const auto mpid = r.text<4>();
    itch::AddOrder m{};
    parse_as(attributed ? msg_add_mpid(r.h, ref, side, shares, price, stock, mpid)
                        : msg_add(r.h, ref, side, shares, price, stock),
             m);
    r.same_header(m.h);
    ASSERT_EQ(m.ref, ref);
    ASSERT_EQ(static_cast<char>(m.side), side);
    ASSERT_EQ(m.shares, shares);
    ASSERT_EQ(m.price, price);
    ASSERT_EQ(m.stock, stock);
    ASSERT_EQ(m.attributed, attributed);
    if (attributed) {
      ASSERT_EQ(m.mpid, mpid);
    }
  }
}
TEST(ItchRoundTrip, T1_22_A) { round_trip_add(false, seed_base() + 3); }
TEST(ItchRoundTrip, T1_22_F) { round_trip_add(true, seed_base() + 4); }

TEST(ItchRoundTrip, T1_22_E) {
  RandomMessage r(seed_base() + 5);
  for (int i = 0; i < kRounds && !HasFatalFailure(); ++i) {
    r.header();
    const std::uint64_t ref = r.u64();
    const std::uint32_t shares = r.u32();
    const std::uint64_t match = r.u64();
    itch::OrderExecuted m{};
    parse_as(msg_exec(r.h, ref, shares, match), m);
    r.same_header(m.h);
    ASSERT_EQ(m.ref, ref);
    ASSERT_EQ(m.shares, shares);
    ASSERT_EQ(m.match, match);
  }
}

TEST(ItchRoundTrip, T1_22_C) {
  RandomMessage r(seed_base() + 6);
  for (int i = 0; i < kRounds && !HasFatalFailure(); ++i) {
    r.header();
    const std::uint64_t ref = r.u64();
    const std::uint32_t shares = r.u32();
    const std::uint32_t price = r.u32();
    const std::uint64_t match = r.u64();
    const bool printable = (r.u64() & 1U) != 0;
    itch::OrderExecutedWithPrice m{};
    parse_as(msg_exec_price(r.h, ref, shares, price, printable ? 'Y' : 'N', match), m);
    r.same_header(m.h);
    ASSERT_EQ(m.ref, ref);
    ASSERT_EQ(m.shares, shares);
    ASSERT_EQ(m.price, price);
    ASSERT_EQ(m.match, match);
    ASSERT_EQ(m.printable, printable);
  }
}

TEST(ItchRoundTrip, T1_22_X) {
  RandomMessage r(seed_base() + 7);
  for (int i = 0; i < kRounds && !HasFatalFailure(); ++i) {
    r.header();
    const std::uint64_t ref = r.u64();
    const std::uint32_t shares = r.u32();
    itch::OrderCancel m{};
    parse_as(msg_cancel(r.h, ref, shares), m);
    r.same_header(m.h);
    ASSERT_EQ(m.ref, ref);
    ASSERT_EQ(m.shares, shares);
  }
}

TEST(ItchRoundTrip, T1_22_D) {
  RandomMessage r(seed_base() + 8);
  for (int i = 0; i < kRounds && !HasFatalFailure(); ++i) {
    r.header();
    const std::uint64_t ref = r.u64();
    itch::OrderDelete m{};
    parse_as(msg_delete(r.h, ref), m);
    r.same_header(m.h);
    ASSERT_EQ(m.ref, ref);
  }
}

TEST(ItchRoundTrip, T1_22_U) {
  RandomMessage r(seed_base() + 9);
  for (int i = 0; i < kRounds && !HasFatalFailure(); ++i) {
    r.header();
    const std::uint64_t old_ref = r.u64();
    const std::uint64_t new_ref = r.u64();
    const std::uint32_t shares = r.u32();
    const std::uint32_t price = r.u32();
    itch::OrderReplace m{};
    parse_as(msg_replace(r.h, old_ref, new_ref, shares, price), m);
    r.same_header(m.h);
    ASSERT_EQ(m.old_ref, old_ref);
    ASSERT_EQ(m.new_ref, new_ref);
    ASSERT_EQ(m.shares, shares);
    ASSERT_EQ(m.price, price);
  }
}

TEST(ItchRoundTrip, T1_22_P) {
  RandomMessage r(seed_base() + 10);
  for (int i = 0; i < kRounds && !HasFatalFailure(); ++i) {
    r.header();
    const std::uint64_t ref = r.u64();
    const char side = r.chr();
    const std::uint32_t shares = r.u32();
    const auto stock = r.text<8>();
    const std::uint32_t price = r.u32();
    const std::uint64_t match = r.u64();
    Writer w = head('P', r.h);
    w.uint(ref, 8).chr(side).uint(shares, 4).text(stock).uint(price, 4).uint(match, 8);
    itch::Trade m{};
    parse_as(w.take(), m);
    r.same_header(m.h);
    ASSERT_EQ(m.ref, ref);
    ASSERT_EQ(m.side, side);
    ASSERT_EQ(m.shares, shares);
    ASSERT_EQ(m.stock, stock);
    ASSERT_EQ(m.price, price);
    ASSERT_EQ(m.match, match);
  }
}

TEST(ItchRoundTrip, T1_22_Q) {
  RandomMessage r(seed_base() + 11);
  for (int i = 0; i < kRounds && !HasFatalFailure(); ++i) {
    r.header();
    const std::uint64_t shares = r.u64();
    const auto stock = r.text<8>();
    const std::uint32_t price = r.u32();
    const std::uint64_t match = r.u64();
    const char cross = r.chr();
    Writer w = head('Q', r.h);
    w.uint(shares, 8).text(stock).uint(price, 4).uint(match, 8).chr(cross);
    itch::CrossTrade m{};
    parse_as(w.take(), m);
    r.same_header(m.h);
    ASSERT_EQ(m.shares, shares);
    ASSERT_EQ(m.stock, stock);
    ASSERT_EQ(m.price, price);
    ASSERT_EQ(m.match, match);
    ASSERT_EQ(m.cross_type, cross);
  }
}

TEST(ItchRoundTrip, T1_22_B) {
  RandomMessage r(seed_base() + 12);
  for (int i = 0; i < kRounds && !HasFatalFailure(); ++i) {
    r.header();
    const std::uint64_t match = r.u64();
    itch::BrokenTrade m{};
    parse_as(head('B', r.h).uint(match, 8).take(), m);
    r.same_header(m.h);
    ASSERT_EQ(m.match, match);
  }
}

// The property behind T1.23 (TESTING 3), on random bytes.
TEST(Itch, PropertyOnRandomBytes) {
  Rng rng(seed_base() + 13);
  for (int i = 0; i < 200'000; ++i) {
    Bytes m(static_cast<std::size_t>(rng.below(60)));
    for (std::byte& b : m) b = static_cast<std::byte>(rng.next() & 0xffU);
    // Half of the inputs start with a known type at its right length, so that they pass check 3.
    if (!m.empty() && rng.below(2) == 0) {
      const TypeLength t = kTypes.at(static_cast<std::size_t>(rng.below(kTypes.size())));
      m.resize(t.length, std::byte{0});
      m.at(0) = static_cast<std::byte>(static_cast<unsigned char>(t.type));
    }
    const HeapCopy copy(m);
    Event e = sentinel();
    const ParseStatus status = itch::parse(copy.view(), e);
    const char type = m.empty() ? '\0' : static_cast<char>(std::to_integer<unsigned char>(m[0]));
    ParseStatus want = ParseStatus::Ok;
    if (m.empty()) {
      want = ParseStatus::Empty;
    } else if (type_length(type) == 0) {
      want = ParseStatus::UnknownType;
    } else if (type_length(type) != m.size()) {
      want = ParseStatus::BadLength;
    } else if ((type == 'A' || type == 'F') && m[19] != std::byte{'B'} && m[19] != std::byte{'S'}) {
      want = ParseStatus::BadField;
    } else if (type == 'C' && m[31] != std::byte{'Y'} && m[31] != std::byte{'N'}) {
      want = ParseStatus::BadField;
    }
    ASSERT_EQ(status, want);
    if (status != ParseStatus::Ok) {
      ASSERT_TRUE(is_sentinel(e));
    }
  }
}

}  // namespace
}  // namespace irrtest
