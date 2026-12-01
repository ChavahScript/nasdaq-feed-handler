#include "irr/book.hpp"

#include <iterator>
#include <variant>

namespace irr {
namespace {

// Half open, as SPEC 7.6: the opening instant counts, the closing one does not.
constexpr std::uint64_t kNanosPerSecond = 1'000'000'000;
constexpr std::uint64_t kMarketOpen = 34'200 * kNanosPerSecond;   // 09:30:00
constexpr std::uint64_t kMarketClose = 57'600 * kNanosPerSecond;  // 16:00:00

Reject to_reject(itch::ParseStatus status) noexcept {
  switch (status) {
    case itch::ParseStatus::Empty: return Reject::Empty;
    case itch::ParseStatus::BadLength: return Reject::BadLength;
    case itch::ParseStatus::BadField: return Reject::BadField;
    case itch::ParseStatus::Ok:
    case itch::ParseStatus::UnknownType: break;  // counted, not rejected (SPEC 7.3)
  }
  return Reject::None;
}

}  // namespace

std::uint64_t mix64(std::uint64_t x) noexcept {
  x += 0x9E3779B97F4A7C15U;
  x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9U;
  x = (x ^ (x >> 27)) * 0x94D049BB133111EBU;
  return x ^ (x >> 31);
}

std::uint64_t order_contribution(std::uint64_t ref, std::uint32_t price, std::uint32_t shares,
                                 std::uint16_t locate, itch::Side side) noexcept {
  const std::uint64_t w2 = (std::uint64_t{price} << 32) + shares;
  const std::uint64_t w3 = (std::uint64_t{locate} << 8) + static_cast<std::uint64_t>(side);
  return mix64(mix64(mix64(ref) ^ w2) ^ w3);
}

std::uint64_t level_contribution(std::uint16_t locate, itch::Side side, std::uint32_t price,
                                 std::uint64_t shares, std::uint64_t orders) noexcept {
  const std::uint64_t w4 =
      (std::uint64_t{locate} << 40) + (static_cast<std::uint64_t>(side) << 32) + price;
  return mix64(mix64(mix64(w4) ^ shares) ^ orders);
}

std::size_t Book::SideKeyHash::operator()(const SideKey& key) const noexcept {
  return (std::size_t{key.locate} << 8) | static_cast<std::size_t>(key.side);
}

// The chain moves after every message of any type, accepted or not (SPEC 6.4).
Reject Book::apply(std::span<const std::byte> msg) {
  itch::Event event;
  const itch::ParseStatus status = itch::parse(msg, event);

  if (status == itch::ParseStatus::UnknownType) {
    ++counters_.unknown_types;
  } else if (status != itch::ParseStatus::Empty) {
    ++counters_.types[std::to_integer<std::size_t>(msg[0])];
  }

  Reject result = to_reject(status);
  if (status == itch::ParseStatus::Ok) {
    result = std::visit([this](const auto& e) { return apply_event(e); }, event);
  }
  if (result != Reject::None) {
    ++counters_.rejects[static_cast<std::size_t>(result)];
  }

  ++messages_;
  chain_ = mix64(chain_ ^ state_hash_);
  return result;
}

// The order of the checks in the functions below is the one of SPEC 7.3: both books must name
// the same reason. Nothing changes before the last check has passed.

Reject Book::apply_event(const itch::AddOrder& add) {
  if (add.shares == 0) {
    return Reject::ZeroShares;
  }
  if (orders_.contains(add.ref)) {
    return Reject::DupRef;
  }
  insert(add.ref, add.h.locate, add.side, add.price, add.shares);
  count_crossed(add.h);
  return Reject::None;
}

Reject Book::apply_event(const itch::OrderExecuted& executed) {
  return reduce(executed.ref, executed.h.locate, executed.shares, true);
}

// The printed price is not the displayed one, so it says nothing about the queue (SPEC 4.6, 7.6).
Reject Book::apply_event(const itch::OrderExecutedWithPrice& executed) {
  return reduce(executed.ref, executed.h.locate, executed.shares, false);
}

Reject Book::apply_event(const itch::OrderCancel& cancel) {
  return reduce(cancel.ref, cancel.h.locate, cancel.shares, false);
}

Reject Book::apply_event(const itch::OrderDelete& erased) {
  const auto found = orders_.find(erased.ref);
  if (found == orders_.end()) {
    return Reject::UnknownRef;
  }
  if (found->second.locate != erased.h.locate) {
    return Reject::LocateMismatch;
  }
  remove(found);
  return Reject::None;
}

Reject Book::apply_event(const itch::OrderReplace& replace) {
  if (replace.shares == 0) {
    return Reject::ZeroShares;
  }
  const auto found = orders_.find(replace.old_ref);
  if (found == orders_.end()) {
    return Reject::UnknownRef;
  }
  if (found->second.locate != replace.h.locate) {
    return Reject::LocateMismatch;
  }
  if (orders_.contains(replace.new_ref)) {  // the original counts as live
    return Reject::DupRef;
  }
  const itch::Side side = found->second.side;  // not in the message; carried over
  remove(found);
  insert(replace.new_ref, replace.h.locate, side, replace.price, replace.shares);
  count_crossed(replace.h);
  return Reject::None;
}

template <class Event>
Reject Book::apply_event(const Event&) {
  return Reject::None;
}

Reject Book::reduce(std::uint64_t ref, std::uint16_t locate, std::uint32_t shares,
                    bool ask_referee) {
  if (shares == 0) {
    return Reject::ZeroShares;
  }
  const auto found = orders_.find(ref);
  if (found == orders_.end()) {
    return Reject::UnknownRef;
  }
  Order& order = found->second;
  if (order.locate != locate) {
    return Reject::LocateMismatch;
  }
  if (shares > order.shares) {
    return Reject::OverReduce;
  }
  if (ask_referee) {
    count_execution(order);
  }
  if (shares == order.shares) {
    remove(found);
    return Reject::None;
  }
  state_hash_ -= contribution(ref, order);
  order.shares -= shares;
  state_hash_ += contribution(ref, order);
  level_of(order).shares -= shares;
  return Reject::None;
}

void Book::insert(std::uint64_t ref, std::uint16_t locate, itch::Side side, std::uint32_t price,
                  std::uint32_t shares) {
  Level& level = sides_[SideKey{locate, side}][price];
  level.shares += shares;
  level.queue.push_back(ref);
  const Order order{.locate = locate, .side = side, .price = price, .shares = shares,
                    .place = std::prev(level.queue.end())};
  orders_.emplace(ref, order);
  state_hash_ += contribution(ref, order);
}

void Book::remove(Orders::iterator found) {
  const Order& order = found->second;
  state_hash_ -= contribution(found->first, order);
  Levels& levels = sides_.find(SideKey{order.locate, order.side})->second;
  const auto level = levels.find(order.price);
  level->second.shares -= order.shares;
  level->second.queue.erase(order.place);
  if (level->second.queue.empty()) {
    levels.erase(level);
  }
  orders_.erase(found);
}

std::uint64_t Book::contribution(std::uint64_t ref, const Order& order) noexcept {
  return order_contribution(ref, order.price, order.shares, order.locate, order.side);
}

Book::Level& Book::level_of(const Order& order) {
  return sides_.find(SideKey{order.locate, order.side})->second.find(order.price)->second;
}

const Book::Levels* Book::find_side(std::uint16_t locate, itch::Side side) const {
  const auto found = sides_.find(SideKey{locate, side});
  return found == sides_.end() ? nullptr : &found->second;
}

std::optional<LevelView> Book::best(std::uint16_t locate, itch::Side side) const {
  const Levels* levels = find_side(locate, side);
  if (levels == nullptr || levels->empty()) {
    return std::nullopt;
  }
  const auto& [price, level] = side == itch::Side::Buy ? *levels->rbegin() : *levels->begin();
  return LevelView{.price = price, .shares = level.shares, .orders = level.queue.size()};
}

void Book::count_execution(const Order& order) {
  ++counters_.exec_total;
  const auto top = best(order.locate, order.side);
  if (top && top->price == order.price) {
    ++counters_.exec_best_price;
    if (level_of(order).queue.begin() == order.place) {
      ++counters_.exec_front;
    }
  }
}

void Book::count_crossed(const itch::Header& h) {
  if (h.timestamp_ns < kMarketOpen || h.timestamp_ns >= kMarketClose) {
    return;
  }
  const auto bid = best(h.locate, itch::Side::Buy);
  const auto ask = best(h.locate, itch::Side::Sell);
  if (bid && ask && bid->price >= ask->price) {
    ++counters_.crossed;
  }
}

std::uint64_t Book::messages() const noexcept { return messages_; }
std::uint64_t Book::state_hash() const noexcept { return state_hash_; }
std::uint64_t Book::chain() const noexcept { return chain_; }
std::size_t Book::live_orders() const noexcept { return orders_.size(); }
const BookCounters& Book::counters() const noexcept { return counters_; }

std::uint64_t Book::level_hash() const {
  std::uint64_t sum = 0;
  for (const auto& [key, levels] : sides_) {
    for (const auto& [price, level] : levels) {
      sum += level_contribution(key.locate, key.side, price, level.shares, level.queue.size());
    }
  }
  return sum;
}

std::uint64_t Book::state_hash_from_scratch() const {
  std::uint64_t sum = 0;
  for (const auto& [ref, order] : orders_) {
    sum += contribution(ref, order);
  }
  return sum;
}

// Every queue entry must be the place that its own order remembers. Distinct entries then belong
// to distinct orders, so equal totals mean that each live order is in exactly one level.
bool Book::check_invariants() const {
  if (state_hash_ != state_hash_from_scratch()) {
    return false;
  }
  std::size_t queued = 0;
  for (const auto& [key, levels] : sides_) {
    for (const auto& [price, level] : levels) {
      if (level.queue.empty()) {
        return false;
      }
      std::uint64_t shares = 0;
      for (auto place = level.queue.begin(); place != level.queue.end(); ++place) {
        const auto found = orders_.find(*place);
        if (found == orders_.end()) {
          return false;
        }
        const Order& order = found->second;
        if (Queue::const_iterator{order.place} != place || order.shares == 0 ||
            order.price != price || SideKey{order.locate, order.side} != key) {
          return false;
        }
        shares += order.shares;
        ++queued;
      }
      if (shares != level.shares) {
        return false;
      }
    }
  }
  return queued == orders_.size() && queued == live_orders();
}

std::vector<std::uint64_t> Book::queue(std::uint16_t locate, itch::Side side,
                                       std::uint32_t price) const {
  const Levels* levels = find_side(locate, side);
  if (levels == nullptr) {
    return {};
  }
  const auto level = levels->find(price);
  if (level == levels->end()) {
    return {};
  }
  return {level->second.queue.begin(), level->second.queue.end()};
}

}  // namespace irr
