// A second order book for the tests, written from SPEC 4.4, 6 and 7 only: one flat map of orders, and
// everything else computed from it on demand. Any of the planted bugs P1 to P15 of TESTING 8 can be
// switched on, which shows that the golden script notices it at the listed message.
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <tuple>
#include <vector>

#include "irr/book.hpp"
#include "support/bytes.hpp"
#include "support/ref_hash.hpp"

namespace irrtest {

class BookModel {
 public:
  explicit BookModel(int planted_bug = 0) : bug_(planted_bug) {}

  irr::Reject apply(View m) {
    const irr::Reject r = step(m);
    if (r != irr::Reject::None) ++rejects_.at(static_cast<std::size_t>(r));
    ++messages_;
    chain_ = mix(chain_ ^ state_hash());
    return r;
  }

  [[nodiscard]] std::uint64_t messages() const { return messages_; }
  [[nodiscard]] std::uint64_t chain() const { return chain_; }
  [[nodiscard]] std::size_t live() const { return orders_.size(); }
  [[nodiscard]] std::uint64_t unknown_types() const { return unknown_types_; }
  [[nodiscard]] const std::array<std::uint64_t, 256>& types() const { return types_; }
  [[nodiscard]] const std::array<std::uint64_t, 9>& rejects() const { return rejects_; }
  std::uint64_t exec_total = 0, exec_best_price = 0, exec_front = 0, crossed = 0;

  [[nodiscard]] std::uint64_t state_hash() const {
    std::uint64_t h = 0;
    for (const auto& [ref, o] : orders_) h += contribution(ref, o);
    return h;
  }

  struct Level {
    std::uint64_t shares = 0, orders = 0;
  };
  using Key = std::tuple<std::uint16_t, char, std::uint32_t>;  // locate, side, price
  [[nodiscard]] std::map<Key, Level> levels() const {
    std::map<Key, Level> out;
    for (const auto& [ref, o] : orders_) {
      Level& l = out[{o.locate, o.side, o.price}];
      l.shares += o.shares;
      ++l.orders;
    }
    return out;
  }
  [[nodiscard]] std::uint64_t level_hash() const {
    std::uint64_t v = 0;
    for (const auto& [k, l] : levels()) v += ref_level(std::get<0>(k), std::get<1>(k), std::get<2>(k), l.shares, l.orders);
    return v;
  }
  [[nodiscard]] std::optional<irr::LevelView> best(std::uint16_t locate, char side) const {
    std::optional<irr::LevelView> out;
    for (const auto& [ref, o] : orders_) {
      if (o.locate != locate || o.side != side) continue;
      const bool better = !out || (side == 'B' ? o.price > out->price : o.price < out->price);
      if (better) {
        out = irr::LevelView{o.price, o.shares, 1};
      } else if (o.price == out->price) {
        out->shares += o.shares;
        ++out->orders;
      }
    }
    return out;
  }
  [[nodiscard]] std::vector<std::uint64_t> queue(std::uint16_t locate, char side, std::uint32_t price) const {
    std::vector<std::pair<std::uint64_t, std::uint64_t>> found;  // arrival, reference
    for (const auto& [ref, o] : orders_) {
      if (o.locate == locate && o.side == side && o.price == price) found.emplace_back(o.arrival, ref);
    }
    std::sort(found.begin(), found.end());
    std::vector<std::uint64_t> out;
    for (const auto& [arrival, ref] : found) out.push_back(ref);
    return out;
  }
  [[nodiscard]] std::vector<std::uint64_t> references() const {
    std::vector<std::uint64_t> out;
    for (const auto& [ref, o] : orders_) out.push_back(ref);
    return out;
  }

  struct Order {
    std::uint16_t locate;
    char side;
    std::uint32_t price, shares;
    std::uint64_t arrival;
  };
  [[nodiscard]] const std::map<std::uint64_t, Order>& orders() const { return orders_; }

 private:
  [[nodiscard]] bool planted(int n) const { return bug_ == n; }

  [[nodiscard]] std::uint64_t mix(std::uint64_t x) const {
    if (!planted(14)) return ref_mix64(x);
    // P14: arithmetic shifts. C++20 defines >> of a negative value as arithmetic.
    const auto sar = [](std::uint64_t v, unsigned n) {
      return static_cast<std::uint64_t>(static_cast<std::int64_t>(v) >> n);
    };
    std::uint64_t z = x + 0x9E3779B97F4A7C15U;
    z = (z ^ sar(z, 30)) * 0xBF58476D1CE4E5B9U;
    z = (z ^ sar(z, 27)) * 0x94D049BB133111EBU;
    return z ^ sar(z, 31);
  }
  [[nodiscard]] std::uint64_t contribution(std::uint64_t ref, const Order& o) const {
    std::uint64_t w2 = (std::uint64_t{o.price} << 32U) + o.shares;
    if (planted(11)) {
      w2 = (std::uint64_t{o.price} << 32U) +
           static_cast<std::uint64_t>(std::int64_t{static_cast<std::int32_t>(o.shares)});
    }
    std::uint64_t w3 = (std::uint64_t{o.locate} << 8U) + static_cast<unsigned char>(o.side);
    if (planted(12)) w3 = std::uint64_t{o.locate} << 8U;
    if (planted(13)) w3 = static_cast<unsigned char>(o.side);
    return mix(mix(mix(ref) ^ w2) ^ w3);
  }

  irr::Reject step(View m) {
    using irr::Reject;
    if (m.empty()) return Reject::Empty;
    const auto byte = std::to_integer<unsigned char>(m[0]);
    const char type = static_cast<char>(byte);
    const std::size_t length = type_length(type);
    if (length == 0) {
      ++unknown_types_;
      return Reject::None;
    }
    ++types_.at(byte);
    if (m.size() != length) return Reject::BadLength;
    const auto locate = static_cast<std::uint16_t>(read_uint(m, 1, 2));
    const std::uint64_t ts = read_uint(m, 5, 6);
    const auto u32 = [&m](std::size_t at) { return static_cast<std::uint32_t>(read_uint(m, at, 4)); };
    switch (type) {
      case 'A':
      case 'F': {
        const char side = static_cast<char>(std::to_integer<unsigned char>(m[19]));
        if (side != 'B' && side != 'S') return Reject::BadField;
        return add(read_uint(m, 11, 8), locate, side, u32(20), u32(32), ts);
      }
      case 'E':
        return reduce(type, locate, read_uint(m, 11, 8), u32(19));
      case 'C': {
        if (m[31] != std::byte{'Y'} && m[31] != std::byte{'N'}) return Reject::BadField;
        if (planted(1)) return Reject::None;
        return reduce(type, locate, read_uint(m, 11, 8), u32(19));
      }
      case 'X':
        if (planted(2)) return erase(locate, read_uint(m, 11, 8));
        return reduce(type, locate, read_uint(m, 11, 8), u32(19));
      case 'D':
        return erase(locate, read_uint(m, 11, 8));
      case 'U':
        return replace(locate, read_uint(m, 11, 8), read_uint(m, 19, 8), u32(27), u32(31), ts);
      default:
        return Reject::None;
    }
  }

  irr::Reject add(std::uint64_t ref, std::uint16_t locate, char side, std::uint32_t shares, std::uint32_t price,
                  std::uint64_t ts) {
    if (shares == 0 && !planted(15)) return irr::Reject::ZeroShares;
    if (orders_.contains(ref)) {
      if (!planted(5)) return irr::Reject::DupRef;
      orders_.erase(ref);
    }
    orders_[ref] = {locate, side, price, shares, arrivals_++};
    count_crossed(locate, ts);
    return irr::Reject::None;
  }
  irr::Reject reduce(char type, std::uint16_t locate, std::uint64_t ref, std::uint32_t shares) {
    if (shares == 0) return irr::Reject::ZeroShares;
    const auto it = orders_.find(ref);
    if (it == orders_.end()) return irr::Reject::UnknownRef;
    Order& o = it->second;
    if (o.locate != locate) return irr::Reject::LocateMismatch;
    if (shares > o.shares) {
      if (!planted(4)) return irr::Reject::OverReduce;
      shares = o.shares;
    }
    if (type == 'E') {
      ++exec_total;
      if (best(o.locate, o.side)->price == o.price) {
        ++exec_best_price;
        if (queue(o.locate, o.side, o.price).front() == ref) ++exec_front;
      }
    }
    o.shares -= shares;
    if (o.shares == 0 && !planted(3)) orders_.erase(it);
    return irr::Reject::None;
  }
  irr::Reject erase(std::uint16_t locate, std::uint64_t ref) {
    const auto it = orders_.find(ref);
    if (it == orders_.end()) return irr::Reject::UnknownRef;
    if (it->second.locate != locate && !planted(6)) return irr::Reject::LocateMismatch;
    orders_.erase(it);
    return irr::Reject::None;
  }
  irr::Reject replace(std::uint16_t locate, std::uint64_t old_ref, std::uint64_t new_ref, std::uint32_t shares,
                      std::uint32_t price, std::uint64_t ts) {
    if (shares == 0) return irr::Reject::ZeroShares;
    const auto it = orders_.find(old_ref);
    if (it == orders_.end()) return irr::Reject::UnknownRef;
    if (it->second.locate != locate) return irr::Reject::LocateMismatch;
    if (orders_.contains(new_ref) && !planted(10)) return irr::Reject::DupRef;
    const Order old = it->second;
    orders_.erase(it);
    orders_[planted(8) ? old_ref : new_ref] = {old.locate, old.side, planted(7) ? old.price : price,
                                               planted(9) ? old.shares : shares, arrivals_++};
    count_crossed(locate, ts);
    return irr::Reject::None;
  }
  void count_crossed(std::uint16_t locate, std::uint64_t ts) {  // SPEC 7.6
    if (ts < 34'200'000'000'000U || ts >= 57'600'000'000'000U) return;
    const auto bid = best(locate, 'B');
    const auto ask = best(locate, 'S');
    if (bid && ask && bid->price >= ask->price) ++crossed;
  }

  int bug_;
  std::map<std::uint64_t, Order> orders_;
  std::uint64_t arrivals_ = 0, messages_ = 0, chain_ = 0, unknown_types_ = 0;
  std::array<std::uint64_t, 256> types_{};
  std::array<std::uint64_t, 9> rejects_{};
};

}  // namespace irrtest
