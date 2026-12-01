// T3.01, T3.03, T3.05 to T3.07, T3.09 to T3.15: hashes and book (TESTING 5 and 6, SPEC 6 and 7).
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "irr/book.hpp"
#include "support/book_model.hpp"
#include "support/bytes.hpp"
#include "support/g1_table.hpp"
#include "support/rng.hpp"

namespace irrtest {
namespace {

using irr::Book;
using irr::Reject;
using irr::itch::Side;

const Hdr kH{};  // locate 7, 09:30:00
Hdr at(std::uint16_t locate) { return {locate, 0, 34'200'000'000'000U}; }
std::vector<std::uint64_t> refs(std::initializer_list<std::uint64_t> l) { return l; }

void expect_level(const std::optional<irr::LevelView>& got, const G1Level& want) {
  ASSERT_EQ(got.has_value(), want.orders != 0);
  if (!got) return;
  EXPECT_EQ(got->price, want.price);
  EXPECT_EQ(got->shares, want.shares);
  EXPECT_EQ(got->orders, want.orders);
}

// ---- T3.01, T3.03 ----

TEST(Hash, T3_01_Mix64) {
  EXPECT_EQ(hex16(irr::mix64(0)), "e220a8397b1dcdaf");
  EXPECT_EQ(hex16(irr::mix64(1)), "910a2dec89025cc1");
  EXPECT_EQ(hex16(irr::mix64(0x8000000000000000U)), "481ec0a212a9f3db");
  EXPECT_EQ(hex16(irr::mix64(0xffffffffffffffffU)), "e4d971771b652c20");
}
TEST(Hash, T3_03_OrderContribution) {  // the six rows of SPEC 6.2
  EXPECT_EQ(hex16(irr::order_contribution(1001, 100000, 500, 7, Side::Buy)), "25198a2c82ce2046");
  EXPECT_EQ(hex16(irr::order_contribution(1001, 100000, 300, 7, Side::Buy)), "8db7a7f513c4d12f");
  EXPECT_EQ(hex16(irr::order_contribution(1001, 100000, 500, 7, Side::Sell)), "2a3055e77a395bc3");
  EXPECT_EQ(hex16(irr::order_contribution(0, 0, 0, 0, Side::Buy)), "f90a6ba5e67f0787");
  EXPECT_EQ(hex16(irr::order_contribution(0x8000000000000001U, 2000000000U, 2147483649U, 65534, Side::Sell)),
            "4f127c5c4a5f341e");
  EXPECT_EQ(hex16(irr::order_contribution(UINT64_MAX, UINT32_MAX, UINT32_MAX, UINT16_MAX, Side::Buy)),
            "64e803a8b032db75");
}
TEST(Hash, AgainstSecondFormula) {  // SPEC 6.1, 6.2 and 6.5, random arguments
  Rng rng(seed_base() + 31);
  for (int i = 0; i < 100'000; ++i) {
    const std::uint64_t ref = rng.next();
    const auto price = static_cast<std::uint32_t>(rng.next());
    const auto shares = static_cast<std::uint32_t>(rng.next());
    const auto locate = static_cast<std::uint16_t>(rng.next());
    const bool buy = rng.below(2) == 0;
    const std::uint64_t total = rng.next();
    const std::uint64_t count = rng.next();
    ASSERT_EQ(irr::mix64(ref), ref_mix64(ref));
    ASSERT_EQ(irr::order_contribution(ref, price, shares, locate, buy ? Side::Buy : Side::Sell),
              ref_order(ref, price, shares, locate, buy ? 'B' : 'S'));
    ASSERT_EQ(irr::level_contribution(locate, buy ? Side::Buy : Side::Sell, price, total, count),
              ref_level(locate, buy ? 'B' : 'S', price, total, count));
  }
}

// ---- T3.05 ----

TEST(Book, T3_05_OrderOfInsertionDoesNotMatter) {  // SPEC 6.3
  std::vector<Bytes> adds;
  for (std::uint64_t i = 0; i < 50; ++i) {
    adds.push_back(msg_add(at(static_cast<std::uint16_t>(1 + i % 3)), 1000 + i, i % 2 == 0 ? 'B' : 'S',
                           static_cast<std::uint32_t>(100 + i), static_cast<std::uint32_t>(100000 + 100 * (i % 7))));
  }
  Rng rng(seed_base() + 32);
  std::uint64_t first = 0;
  for (int round = 0; round < 100; ++round) {
    for (std::size_t i = adds.size() - 1; i > 0; --i) {
      std::swap(adds[i], adds[static_cast<std::size_t>(rng.below(i + 1))]);
    }
    Book book;
    for (const Bytes& m : adds) ASSERT_EQ(book.apply(m), Reject::None);
    if (round == 0) first = book.state_hash();
    ASSERT_EQ(book.state_hash(), first);
    ASSERT_NE(first, 0U);
    ASSERT_TRUE(book.check_invariants());
  }
}

// ---- T3.06 and T3.07: the golden script ----

TEST(Book, T3_06_T3_07_GoldenScript) {
  const std::vector<Bytes> g1 = load_g1();
  Book book;
  EXPECT_EQ(book.messages(), 0U);
  EXPECT_EQ(book.state_hash(), 0U);
  EXPECT_EQ(book.chain(), 0U);
  EXPECT_EQ(book.level_hash(), 0U);
  for (std::size_t i = 0; i < g1.size(); ++i) {
    SCOPED_TRACE("message " + std::to_string(i + 1));
    const G1Row& row = kG1.at(i);
    const HeapCopy copy(g1[i]);
    EXPECT_EQ(book.apply(copy.view()), row.result);
    EXPECT_EQ(book.messages(), i + 1);
    EXPECT_EQ(book.live_orders(), row.live);
    EXPECT_EQ(hex16(book.state_hash()), hex16(row.h));
    EXPECT_EQ(hex16(book.state_hash_from_scratch()), hex16(row.h));
    EXPECT_EQ(hex16(book.chain()), hex16(row.k));
    EXPECT_EQ(hex16(book.level_hash()), hex16(row.v));
    expect_level(book.best(7, Side::Buy), row.bid);
    expect_level(book.best(7, Side::Sell), row.ask);
    EXPECT_TRUE(book.check_invariants());
  }
  EXPECT_FALSE(book.best(65534, Side::Sell).has_value());  // order 6 was deleted by message 19
  // SPEC 7.7: the lines for G1
  const irr::BookCounters& c = book.counters();
  const std::array<std::pair<char, std::uint64_t>, 10> types{
      {{'A', 5}, {'C', 1}, {'D', 4}, {'E', 3}, {'F', 1}, {'P', 1}, {'R', 1}, {'S', 2}, {'U', 2}, {'X', 2}}};
  std::uint64_t total = 0;
  for (const std::uint64_t n : c.types) total += n;
  EXPECT_EQ(total, 22U);
  for (const auto& [type, n] : types) EXPECT_EQ(c.types.at(static_cast<unsigned char>(type)), n) << type;
  EXPECT_EQ(c.rejects, (std::array<std::uint64_t, 9>{0, 0, 0, 0, 1, 1, 1, 2, 1}));
  EXPECT_EQ(c.unknown_types, 0U);
  EXPECT_EQ(c.exec_total, 2U);
  EXPECT_EQ(c.exec_best_price, 1U);
  EXPECT_EQ(c.exec_front, 1U);
  EXPECT_EQ(c.crossed, 0U);
}

TEST(Book, G1MessageSixAlone) {  // the best of the other locate, TESTING 5.2, and T3.19 in C++
  const std::vector<Bytes> g1 = load_g1();
  Book book;
  EXPECT_EQ(book.apply(g1[5]), Reject::None);
  EXPECT_EQ(hex16(book.state_hash()), "4f127c5c4a5f341e");
  expect_level(book.best(65534, Side::Sell), {2000000000U, 2147483649U, 1});
  EXPECT_FALSE(book.best(65534, Side::Buy).has_value());
  EXPECT_EQ(book.apply(g1[18]), Reject::None);
  EXPECT_EQ(book.state_hash(), 0U);
}

// ---- T3.09: one minimal script for each reject reason ----

struct RejectCase {
  std::string name;
  std::vector<Bytes> before;
  Bytes message;
  Reject want;
};

void run_reject(const RejectCase& c) {
  SCOPED_TRACE(c.name);
  Book book;
  for (const Bytes& m : c.before) ASSERT_EQ(book.apply(m), Reject::None);
  const std::uint64_t h = book.state_hash();
  const std::uint64_t k = book.chain();
  const std::uint64_t v = book.level_hash();
  const std::size_t live = book.live_orders();
  EXPECT_EQ(book.apply(c.message), c.want);
  std::array<std::uint64_t, 9> counts{};
  if (c.want != Reject::None) counts.at(static_cast<std::size_t>(c.want)) = 1;
  EXPECT_EQ(book.counters().rejects, counts);
  // SPEC 7.3: a rejected message leaves the book, H and V as they were; K still advances.
  EXPECT_EQ(book.state_hash(), h);
  EXPECT_EQ(book.level_hash(), v);
  EXPECT_EQ(book.live_orders(), live);
  EXPECT_EQ(book.chain(), ref_mix64(k ^ h));
  EXPECT_EQ(book.messages(), c.before.size() + 1);
  EXPECT_TRUE(book.check_invariants());
}

Bytes live_order(std::uint64_t ref) { return msg_add(kH, ref, 'B', 100, 100000); }

TEST(Book, T3_09_EachRejectReason) {
  run_reject({"Empty", {}, {}, Reject::Empty});
  run_reject({"BadLength", {live_order(1)}, header_only('S', 13), Reject::BadLength});
  Bytes printable = msg_exec_price(kH, 1, 10, 100000);
  printable.at(31) = std::byte{'x'};
  run_reject({"BadField", {live_order(1)}, printable, Reject::BadField});
  run_reject({"ZeroShares", {}, msg_add(kH, 1, 'B', 0, 100000), Reject::ZeroShares});
  run_reject({"UnknownRef", {live_order(1)}, msg_delete(kH, 2), Reject::UnknownRef});
  run_reject({"LocateMismatch", {live_order(1)}, msg_cancel(at(8), 1, 10), Reject::LocateMismatch});
  run_reject({"DupRef", {live_order(1)}, msg_add_mpid(kH, 1, 'S', 100, 100100), Reject::DupRef});
  run_reject({"OverReduce", {live_order(1)}, msg_exec_price(kH, 1, 101, 100000), Reject::OverReduce});
}

TEST(Book, T3_10_OrderOfChecks) {  // the table after T3.40, TESTING 6
  run_reject({"X 5, 0 shares, none live", {}, msg_cancel(kH, 5, 0), Reject::ZeroShares});
  run_reject({"E 2, locate 9", {live_order(1)}, msg_exec(at(9), 2, 10), Reject::UnknownRef});
  run_reject({"E 1, 500, locate 9", {live_order(1)}, msg_exec(at(9), 1, 500), Reject::LocateMismatch});
  run_reject({"U 5 to 6, 0 shares", {}, msg_replace(kH, 5, 6, 0, 100000), Reject::ZeroShares});
  run_reject({"U 5 to 1", {live_order(1)}, msg_replace(kH, 5, 1, 10, 100000), Reject::UnknownRef});
  run_reject({"U 1 to 2, locate 9", {live_order(1), live_order(2)}, msg_replace(at(9), 1, 2, 10, 100000),
              Reject::LocateMismatch});
  run_reject({"U 1 to 1", {live_order(1)}, msg_replace(kH, 1, 1, 10, 100000), Reject::DupRef});
  run_reject({"A 1, 0 shares", {live_order(1)}, msg_add(kH, 1, 'B', 0, 100000), Reject::ZeroShares});
  run_reject({"D 1, locate 9", {live_order(1)}, msg_delete(at(9), 1), Reject::LocateMismatch});
  run_reject({"A with side b", {}, msg_add(kH, 1, 'b', 100, 100000), Reject::BadField});
  Bytes short_delete = msg_delete(kH, 1);
  short_delete.pop_back();
  run_reject({"D with 18 bytes", {live_order(1)}, short_delete, Reject::BadLength});
}

TEST(Book, OrderOfChecksEveryPairForReductions) {  // SPEC 7.3, row E C X: all combinations of four faults
  for (const char type : {'E', 'C', 'X'}) {
    for (unsigned mask = 0; mask < 16; ++mask) {
      const bool zero = (mask & 1U) != 0;
      const bool unknown = (mask & 2U) != 0;
      const bool locate = (mask & 4U) != 0;
      const bool over = (mask & 8U) != 0;
      if (zero && over) continue;
      const std::uint64_t ref = unknown ? 2 : 1;
      const std::uint32_t shares = zero ? 0 : over ? 101 : 10;
      const Hdr h = at(locate ? 8 : 7);
      const Bytes m = type == 'E'   ? msg_exec(h, ref, shares)
                      : type == 'C' ? msg_exec_price(h, ref, shares, 100000)
                                    : msg_cancel(h, ref, shares);
      const Reject want = zero      ? Reject::ZeroShares
                          : unknown ? Reject::UnknownRef
                          : locate  ? Reject::LocateMismatch
                          : over    ? Reject::OverReduce
                                    : Reject::None;
      Book book;
      ASSERT_EQ(book.apply(live_order(1)), Reject::None);
      EXPECT_EQ(book.apply(m), want) << type << mask;
      EXPECT_TRUE(book.check_invariants());
    }
  }
}

TEST(Book, UnknownTypeIsNotAReject) {  // SPEC 7.3 and 7.7
  Book book;
  const Bytes unknown = hex("7a 01 02 03");
  EXPECT_EQ(book.apply(unknown), Reject::None);
  EXPECT_EQ(book.counters().unknown_types, 1U);
  EXPECT_EQ(book.counters().types.at('z'), 0U);
  EXPECT_EQ(hex16(book.chain()), "e220a8397b1dcdaf");
  EXPECT_EQ(book.apply({}), Reject::Empty);
  EXPECT_EQ(book.counters().rejects.at(1), 1U);
  EXPECT_EQ(book.messages(), 2U);
  // a known type of the wrong length is counted under its type
  EXPECT_EQ(book.apply(header_only('D', 18)), Reject::BadLength);
  EXPECT_EQ(book.counters().types.at('D'), 1U);
}

// ---- T3.11 to T3.14 ----

TEST(Book, T3_11_ReplaceGoesToTheBack) {
  Book book;
  for (const std::uint64_t ref : {1U, 2U}) ASSERT_EQ(book.apply(live_order(ref)), Reject::None);
  ASSERT_EQ(book.apply(msg_replace(kH, 1, 3, 50, 100000)), Reject::None);
  EXPECT_EQ(book.queue(7, Side::Buy, 100000), refs({2, 3}));
  expect_level(book.best(7, Side::Buy), {100000, 150, 2});
  EXPECT_TRUE(book.queue(7, Side::Sell, 100000).empty());
  EXPECT_TRUE(book.check_invariants());
}
TEST(Book, T3_12_ReductionKeepsThePlace) {
  for (const char type : {'E', 'C', 'X'}) {
    Book book;
    for (const std::uint64_t ref : {1U, 2U}) ASSERT_EQ(book.apply(live_order(ref)), Reject::None);
    const Bytes m = type == 'E' ? msg_exec(kH, 1, 40) : type == 'C' ? msg_exec_price(kH, 1, 40, 99900)
                                                                    : msg_cancel(kH, 1, 40);
    ASSERT_EQ(book.apply(m), Reject::None);
    EXPECT_EQ(book.queue(7, Side::Buy, 100000), refs({1, 2})) << type;
    expect_level(book.best(7, Side::Buy), {100000, 160, 2});
  }
}
TEST(Book, T3_13_LastShareRemovesTheLevel) {
  for (const char type : {'E', 'C', 'X'}) {
    Book book;
    ASSERT_EQ(book.apply(msg_add(kH, 1, 'S', 100, 100000)), Reject::None);
    ASSERT_EQ(book.apply(msg_add(kH, 2, 'S', 200, 100100)), Reject::None);
    const Bytes m = type == 'E' ? msg_exec(kH, 1, 100) : type == 'C' ? msg_exec_price(kH, 1, 100, 99900)
                                                                     : msg_cancel(kH, 1, 100);
    ASSERT_EQ(book.apply(m), Reject::None);
    expect_level(book.best(7, Side::Sell), {100100, 200, 1});
    EXPECT_TRUE(book.queue(7, Side::Sell, 100000).empty());
    EXPECT_EQ(book.live_orders(), 1U);
    EXPECT_EQ(book.apply(msg_delete(kH, 1)), Reject::UnknownRef);
    EXPECT_TRUE(book.check_invariants());
  }
}
TEST(Book, T3_14_AllOnesAdd) {
  Book book;
  const Bytes m = hex(
      "41 ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff 42 ff ff ff ff 5a 5a 5a 5a 5a 5a 5a 5a ff ff ff ff");
  ASSERT_EQ(book.apply(m), Reject::None);
  EXPECT_EQ(hex16(book.state_hash()), "64e803a8b032db75");
  EXPECT_EQ(book.live_orders(), 1U);
}
TEST(Book, LevelTotalNeedsSixtyFourBits) {  // SPEC 7.1
  Book book;
  for (std::uint64_t ref = 1; ref <= 3; ++ref) ASSERT_EQ(book.apply(msg_add(kH, ref, 'B', UINT32_MAX, 5)), Reject::None);
  expect_level(book.best(7, Side::Buy), {5, 3 * std::uint64_t{UINT32_MAX}, 3});
  EXPECT_EQ(hex16(book.level_hash()), hex16(ref_level(7, 'B', 5, 3 * std::uint64_t{UINT32_MAX}, 3)));
}
TEST(Book, BestUsesUnsignedPrices) {  // SPEC 6.8: prices with the top bit set are the largest
  Book book;
  ASSERT_EQ(book.apply(msg_add(kH, 1, 'B', 1, 0x80000000U)), Reject::None);
  ASSERT_EQ(book.apply(msg_add(kH, 2, 'B', 1, 1)), Reject::None);
  ASSERT_EQ(book.apply(msg_add(kH, 3, 'S', 1, 0x80000001U)), Reject::None);
  ASSERT_EQ(book.apply(msg_add(kH, 4, 'S', 1, 0xffffffffU)), Reject::None);
  expect_level(book.best(7, Side::Buy), {0x80000000U, 1, 1});
  expect_level(book.best(7, Side::Sell), {0x80000001U, 1, 1});
}

TEST(Book, RefereeCounters) {  // SPEC 7.6
  Book book;
  const auto add = [&book](std::uint64_t ref, char side, std::uint32_t price, std::uint64_t ts) {
    ASSERT_EQ(book.apply(msg_add({7, 0, ts}, ref, side, 100, price)), Reject::None);
  };
  constexpr std::uint64_t open = 34'200'000'000'000U;
  constexpr std::uint64_t close = 57'600'000'000'000U;
  add(1, 'B', 100000, open);
  add(2, 'B', 100000, open);
  add(3, 'B', 99900, open);
  ASSERT_EQ(book.apply(msg_exec(kH, 2, 10)), Reject::None);  // best price, not the front
  ASSERT_EQ(book.apply(msg_exec(kH, 1, 10)), Reject::None);  // best price and front
  ASSERT_EQ(book.apply(msg_exec(kH, 3, 10)), Reject::None);  // front of a worse level
  ASSERT_EQ(book.apply(msg_exec_price(kH, 1, 10, 1)), Reject::None);  // C is not counted
  ASSERT_EQ(book.apply(msg_exec(kH, 9, 10)), Reject::UnknownRef);     // rejected: not counted
  EXPECT_EQ(book.counters().exec_total, 3U);
  EXPECT_EQ(book.counters().exec_best_price, 2U);
  EXPECT_EQ(book.counters().exec_front, 1U);
  add(4, 'S', 100000, open - 1);   // crossed, before the window
  EXPECT_EQ(book.counters().crossed, 0U);
  add(5, 'S', 100100, open);       // still crossed (locked at 100000), inside the window
  EXPECT_EQ(book.counters().crossed, 1U);
  add(6, 'S', 100200, close - 1);
  EXPECT_EQ(book.counters().crossed, 2U);
  add(7, 'S', 100300, close);      // outside again
  EXPECT_EQ(book.counters().crossed, 2U);
  ASSERT_EQ(book.apply(msg_replace({7, 0, open}, 7, 8, 1, 100400)), Reject::None);
  EXPECT_EQ(book.counters().crossed, 3U);
  ASSERT_EQ(book.apply(msg_add({8, 0, open}, 9, 'B', 1, 999999)), Reject::None);  // another locate
  EXPECT_EQ(book.counters().crossed, 3U);
}

// ---- T3.15 and the differential flows ----

void expect_same(const Book& book, const BookModel& model) {
  ASSERT_EQ(book.messages(), model.messages());
  ASSERT_EQ(book.live_orders(), model.live());
  ASSERT_EQ(hex16(book.state_hash()), hex16(model.state_hash()));
  ASSERT_EQ(hex16(book.chain()), hex16(model.chain()));
}
void expect_same_deep(const Book& book, const BookModel& model) {
  expect_same(book, model);
  ASSERT_FALSE(testing::Test::HasFatalFailure());
  ASSERT_EQ(hex16(book.level_hash()), hex16(model.level_hash()));
  ASSERT_EQ(hex16(book.state_hash_from_scratch()), hex16(model.state_hash()));
  for (const auto& [key, level] : model.levels()) {
    const auto& [locate, side, price] = key;
    ASSERT_EQ(book.queue(locate, side == 'B' ? Side::Buy : Side::Sell, price), model.queue(locate, side, price));
    const auto a = book.best(locate, side == 'B' ? Side::Buy : Side::Sell);
    const auto b = model.best(locate, side);
    ASSERT_TRUE(a.has_value() && b.has_value());
    ASSERT_EQ(a->price, b->price);
    ASSERT_EQ(a->shares, b->shares);
    ASSERT_EQ(a->orders, b->orders);
  }
  ASSERT_EQ(book.counters().types, model.types());
  ASSERT_EQ(book.counters().rejects, model.rejects());
  ASSERT_EQ(book.counters().unknown_types, model.unknown_types());
  ASSERT_EQ(book.counters().exec_total, model.exec_total);
  ASSERT_EQ(book.counters().exec_best_price, model.exec_best_price);
  ASSERT_EQ(book.counters().exec_front, model.exec_front);
  ASSERT_EQ(book.counters().crossed, model.crossed);
}

// Messages drawn without tracking what is live (T3.15).
Bytes blind_message(Rng& rng) {
  const Hdr h{static_cast<std::uint16_t>(rng.between(1, 3)), 0, 34'199'000'000'000U + rng.below(2'000'000'000'000U)};
  const std::uint64_t ref = rng.between(1, 40);
  const std::uint64_t other = rng.between(1, 40);
  const auto shares = static_cast<std::uint32_t>(rng.below(201));
  const auto price = static_cast<std::uint32_t>(100'000 + 100 * rng.below(10));
  const char side = rng.below(2) == 0 ? 'B' : 'S';
  switch (rng.below(7)) {
    case 0: return msg_add(h, ref, side, shares, price);
    case 1: return msg_add_mpid(h, ref, side, shares, price);
    case 2: return msg_exec(h, ref, shares);
    case 3: return msg_exec_price(h, ref, shares, price, rng.below(2) == 0 ? 'Y' : 'N');
    case 4: return msg_cancel(h, ref, shares);
    case 5: return msg_delete(h, ref);
    default: return msg_replace(h, ref, other, shares, price);
  }
}

TEST(BookRandom, T3_15_BlindFlows) {
  for (std::uint64_t seed = 1; seed <= 200; ++seed) {
    SCOPED_TRACE("seed " + std::to_string(seed_base() + seed));
    Rng rng(seed_base() + 4'000'000 + seed);
    Book book;
    BookModel model;
    for (int i = 0; i < 2'000; ++i) {
      const HeapCopy m(blind_message(rng));
      ASSERT_EQ(book.apply(m.view()), model.apply(m.view())) << "message " << i + 1;
      ASSERT_TRUE(book.check_invariants()) << "message " << i + 1;
      expect_same(book, model);
      if (i % 50 == 49) expect_same_deep(book, model);
      ASSERT_FALSE(HasFatalFailure()) << "message " << i + 1;
    }
  }
}

// A valid flow: every message is accepted. `break_ppm` breaks that share of them (hostile flow).
Bytes flow_message(Rng& rng, const BookModel& model, std::uint64_t& next_ref, std::uint64_t& ts,
                   std::uint64_t break_ppm) {
  ts += rng.below(1'000'000'000);
  const std::uint64_t pick = rng.below(100);
  Bytes m;
  if (model.live() == 0 || pick < 40) {
    const Hdr h{static_cast<std::uint16_t>(rng.between(1, 5)), 0, ts};
    const std::uint64_t ref = next_ref += 1 + rng.below(1'000'000'007);
    const auto shares = static_cast<std::uint32_t>(rng.chance(10'000) ? 0x80000000U + rng.below(1000) : rng.between(1, 900));
    const auto price = static_cast<std::uint32_t>(rng.chance(10'000) ? 0xfffffff0U : 100'000 + 100 * rng.below(12));
    const char side = rng.below(2) == 0 ? 'B' : 'S';
    m = rng.below(4) == 0 ? msg_add_mpid(h, ref, side, shares, price) : msg_add(h, ref, side, shares, price);
  } else if (pick < 46) {
    constexpr std::array<char, 16> others{'S', 'R', 'H', 'Y', 'L', 'V', 'W', 'K', 'J', 'h', 'P', 'Q', 'B', 'I', 'N', 'O'};
    const char type = others.at(static_cast<std::size_t>(rng.below(others.size())));
    m = header_only(type, type_length(type));
  } else {
    auto it = model.orders().begin();
    std::advance(it, static_cast<std::ptrdiff_t>(rng.below(model.live())));
    const auto& [ref, o] = *it;
    const Hdr h{o.locate, 0, ts};
    const bool all = rng.below(4) == 0;
    const auto part = static_cast<std::uint32_t>(all ? o.shares : rng.between(1, o.shares));
    if (pick < 58) {
      m = msg_exec(h, ref, part, rng.next());
    } else if (pick < 64) {
      m = msg_exec_price(h, ref, part, o.price + 1, rng.below(2) == 0 ? 'Y' : 'N');
    } else if (pick < 74) {
      m = msg_cancel(h, ref, part);
    } else if (pick < 88) {
      m = msg_delete(h, ref);
    } else {
      m = msg_replace(h, ref, next_ref += 1 + rng.below(1'000), static_cast<std::uint32_t>(rng.between(1, 900)),
                      static_cast<std::uint32_t>(100'000 + 100 * rng.below(12)));
    }
  }
  if (rng.chance(break_ppm)) {
    switch (rng.below(8)) {
      case 0: m.clear(); break;                                                         // empty
      case 1: m.resize(static_cast<std::size_t>(rng.below(m.size() + 4)), std::byte{0}); break;  // length
      case 2: m[0] = static_cast<std::byte>(rng.below(256)); break;                      // type
      case 3:
        if (m.size() > 2) m[2] = static_cast<std::byte>(rng.below(256));                 // locate
        break;
      case 4:
        if (m.size() > 18) m[11 + static_cast<std::size_t>(rng.below(8))] = static_cast<std::byte>(rng.below(256));
        break;                                                                           // reference
      case 5:                                                                            // no shares
        if (m[0] == std::byte{'A'} || m[0] == std::byte{'F'}) std::fill_n(m.begin() + 20, 4, std::byte{0});
        if (m[0] == std::byte{'E'} || m[0] == std::byte{'C'} || m[0] == std::byte{'X'}) {
          std::fill_n(m.begin() + 19, 4, std::byte{0});
        }
        if (m[0] == std::byte{'U'}) std::fill_n(m.begin() + 27, 4, std::byte{0});
        break;
      case 6:                                                                            // a live reference
        if (model.live() > 0 && (m[0] == std::byte{'A'} || m[0] == std::byte{'F'} || m[0] == std::byte{'U'})) {
          const std::vector<std::uint64_t> live = model.references();
          const Bytes ref = Writer().uint(live.at(static_cast<std::size_t>(rng.below(live.size()))), 8).take();
          std::copy(ref.begin(), ref.end(), m.begin() + (m[0] == std::byte{'U'} ? 19 : 11));
        }
        break;
      default:
        m[static_cast<std::size_t>(rng.below(m.size()))] = static_cast<std::byte>(rng.below(256));
    }
  }
  return m;
}

void flows(std::uint64_t first_seed, int count, std::uint64_t break_ppm) {
  std::array<std::uint64_t, 9> seen{};
  for (int f = 0; f < count; ++f) {
    const std::uint64_t seed = first_seed + static_cast<std::uint64_t>(f);
    SCOPED_TRACE("seed " + std::to_string(seed));
    Rng rng(seed);
    Book book;
    BookModel model;
    std::uint64_t next_ref = rng.next() >> 2U;
    std::uint64_t ts = 34'100'000'000'000U;
    for (int i = 0; i < 1'500; ++i) {
      const HeapCopy m(flow_message(rng, model, next_ref, ts, break_ppm));
      const Reject want = model.apply(m.view());
      ASSERT_EQ(book.apply(m.view()), want) << "message " << i + 1;
      if (break_ppm == 0) {
        ASSERT_EQ(want, Reject::None) << "message " << i + 1;
      }
      ++seen.at(static_cast<std::size_t>(want));
      expect_same(book, model);
      if (i % 100 == 99) {
        expect_same_deep(book, model);
        ASSERT_TRUE(book.check_invariants());
      }
      ASSERT_FALSE(testing::Test::HasFatalFailure()) << "message " << i + 1;
    }
  }
  if (break_ppm > 0 && count >= 50) {
    for (std::size_t r = 1; r < seen.size(); ++r) EXPECT_GT(seen[r], 0U) << "no message had reason " << r;
  }
}
TEST(BookRandom, DifferentialValidFlows) { flows(seed_base() + 5'000'000, 100, 0); }
TEST(BookRandom, DifferentialHostileFlows) { flows(seed_base() + 6'000'000, 200, 100'000); }

TEST(BookRandom, DeleteEverythingEmptiesTheBook) {  // H and V return to 0 exactly (SPEC 6.3, 6.5)
  Rng rng(seed_base() + 33);
  Book book;
  BookModel model;
  std::uint64_t next_ref = 1;
  std::uint64_t ts = 34'200'000'000'000U;
  for (int i = 0; i < 2'000; ++i) {
    const Bytes m = flow_message(rng, model, next_ref, ts, 0);
    ASSERT_EQ(book.apply(m), model.apply(m));
  }
  ASSERT_GT(model.live(), 0U);
  for (const std::uint64_t ref : model.references()) {
    const Bytes m = msg_delete(at(model.orders().at(ref).locate), ref);
    ASSERT_EQ(book.apply(m), Reject::None);
    ASSERT_EQ(model.apply(m), Reject::None);
  }
  EXPECT_EQ(book.live_orders(), 0U);
  EXPECT_EQ(book.state_hash(), 0U);
  EXPECT_EQ(book.level_hash(), 0U);
  EXPECT_EQ(book.chain(), model.chain());
  EXPECT_TRUE(book.check_invariants());
}

// ---- TESTING 8 on the model: each planted bug, and the message where G1 first shows it ----

struct Planted {
  int bug;
  std::size_t first_h;  // message with the first different H, 1-based
  std::size_t first_k;
};

TEST(BookPlanted, ModelWithoutABugIsTheTable) {
  BookModel model;
  const std::vector<Bytes> g1 = load_g1();
  for (std::size_t i = 0; i < g1.size(); ++i) {
    EXPECT_EQ(model.apply(g1[i]), kG1.at(i).result);
    EXPECT_EQ(hex16(model.state_hash()), hex16(kG1.at(i).h));
    EXPECT_EQ(hex16(model.chain()), hex16(kG1.at(i).k));
    EXPECT_EQ(hex16(model.level_hash()), hex16(kG1.at(i).v));
  }
}
TEST(BookPlanted, FirstDifferenceInG1) {
  constexpr std::array<Planted, 15> bugs{{{1, 8, 8}, {2, 9, 9}, {3, 12, 12}, {4, 14, 14}, {5, 15, 15},
                                          {6, 16, 16}, {7, 10, 10}, {8, 10, 10}, {9, 10, 10}, {10, 17, 17},
                                          {11, 6, 6}, {12, 3, 3}, {13, 3, 3}, {14, 3, 1}, {15, 18, 18}}};
  const std::vector<Bytes> g1 = load_g1();
  for (const Planted& p : bugs) {
    SCOPED_TRACE("P" + std::to_string(p.bug));
    BookModel model(p.bug);
    std::size_t first_h = 0;
    std::size_t first_k = 0;
    for (std::size_t i = 0; i < g1.size(); ++i) {
      model.apply(g1[i]);
      if (first_h == 0 && model.state_hash() != kG1.at(i).h) first_h = i + 1;
      if (first_k == 0 && model.chain() != kG1.at(i).k) first_k = i + 1;
    }
    EXPECT_EQ(first_h, p.first_h);
    EXPECT_EQ(first_k, p.first_k);
  }
}

}  // namespace
}  // namespace irrtest
