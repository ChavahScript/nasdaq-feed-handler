#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <list>
#include <map>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

#include "irr/itch.hpp"

// The hashes of SPEC 6 and the slow book of SPEC 7.
namespace irr {

std::uint64_t mix64(std::uint64_t x) noexcept;
std::uint64_t order_contribution(std::uint64_t ref, std::uint32_t price, std::uint32_t shares,
                                 std::uint16_t locate, itch::Side side) noexcept;
std::uint64_t level_contribution(std::uint16_t locate, itch::Side side, std::uint32_t price,
                                 std::uint64_t shares, std::uint64_t orders) noexcept;

enum class Reject : std::uint8_t {
  None, Empty, BadLength, BadField, ZeroShares, UnknownRef, LocateMismatch, DupRef, OverReduce
};

struct LevelView {
  std::uint32_t price;
  std::uint64_t shares;
  std::uint64_t orders;
};

struct BookCounters {
  std::array<std::uint64_t, 256> types{};  // by type byte; known types only, accepted or not
  std::array<std::uint64_t, 9> rejects{};  // by Reject; entry 0 stays 0
  std::uint64_t unknown_types = 0;
  std::uint64_t exec_total = 0, exec_best_price = 0, exec_front = 0, crossed = 0;  // SPEC 7.6
};

class Book {
 public:
  Book() = default;
  Book(const Book&) = delete;  // orders hold iterators into the queues of their own book
  Book& operator=(const Book&) = delete;
  Book(Book&&) = default;
  Book& operator=(Book&&) = default;
  ~Book() = default;

  Reject apply(std::span<const std::byte> msg);  // parse, change the book, update H and K

  std::uint64_t messages() const noexcept;
  std::uint64_t state_hash() const noexcept;      // H
  std::uint64_t chain() const noexcept;           // K
  std::uint64_t level_hash() const;               // V, from scratch
  std::uint64_t state_hash_from_scratch() const;  // for tests
  std::size_t live_orders() const noexcept;
  std::optional<LevelView> best(std::uint16_t locate, itch::Side side) const;
  const BookCounters& counters() const noexcept;

  // For tests and --check-every: these walk everything.
  bool check_invariants() const;
  std::vector<std::uint64_t> queue(std::uint16_t locate, itch::Side side,
                                   std::uint32_t price) const;  // references, front first

 private:
  using Queue = std::list<std::uint64_t>;  // references in arrival order

  struct Level {
    std::uint64_t shares = 0;  // the sum of 32-bit shares needs 64 bits
    Queue queue;
  };
  using Levels = std::map<std::uint32_t, Level>;  // by price, ascending

  struct SideKey {
    std::uint16_t locate;
    itch::Side side;
    bool operator==(const SideKey&) const = default;
  };
  struct SideKeyHash {
    std::size_t operator()(const SideKey& key) const noexcept;
  };

  struct Order {
    std::uint16_t locate;
    itch::Side side;
    std::uint32_t price;
    std::uint32_t shares;   // remaining
    Queue::iterator place;  // in the queue of its level; a list iterator stays valid
  };
  using Orders = std::unordered_map<std::uint64_t, Order>;

  Reject apply_event(const itch::AddOrder& add);
  Reject apply_event(const itch::OrderExecuted& executed);
  Reject apply_event(const itch::OrderExecutedWithPrice& executed);
  Reject apply_event(const itch::OrderCancel& cancel);
  Reject apply_event(const itch::OrderDelete& erased);
  Reject apply_event(const itch::OrderReplace& replace);
  template <class Event>
  Reject apply_event(const Event&);  // every type that does not change the book

  Reject check_reduction(Orders::const_iterator found, std::uint16_t locate,
                         std::uint32_t shares) const;
  void reduce(Orders::iterator found, std::uint32_t shares);
  void insert(std::uint64_t ref, std::uint16_t locate, itch::Side side, std::uint32_t price,
              std::uint32_t shares);
  void remove(Orders::iterator found);
  Level& level_of(const Order& order);
  const Levels* find_side(std::uint16_t locate, itch::Side side) const;
  void count_execution(const Order& order);
  void count_crossed(const itch::Header& h);

  Orders orders_;
  std::unordered_map<SideKey, Levels, SideKeyHash> sides_;
  std::uint64_t messages_ = 0;
  std::uint64_t state_hash_ = 0;
  std::uint64_t chain_ = 0;
  BookCounters counters_;
};

}  // namespace irr
