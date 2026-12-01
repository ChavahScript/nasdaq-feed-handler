// T1.23: input is one message. Checks the properties of TESTING 3 and SPEC 5.2, 5.3.
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <span>

#include "irr/itch.hpp"

namespace {

namespace itch = irr::itch;

void require(bool ok) {
  if (!ok) std::abort();
}

itch::Event sentinel() { return itch::OrderCancel{{0x1234, 0x5678, 0x9abc}, 0xdef0, 0x4321}; }
bool is_sentinel(const itch::Event& e) {
  const auto* m = std::get_if<itch::OrderCancel>(&e);
  return m != nullptr && m->h.locate == 0x1234 && m->h.tracking == 0x5678 && m->h.timestamp_ns == 0x9abc &&
         m->ref == 0xdef0 && m->shares == 0x4321;
}

struct SameHeader {
  bool operator()(const itch::Header& a, const itch::Header& b) const {
    return a.locate == b.locate && a.tracking == b.tracking && a.timestamp_ns == b.timestamp_ns;
  }
};

// Two events are the same if they hold the same alternative and the same fields.
bool same(const itch::Event& a, const itch::Event& b) {
  if (a.index() != b.index()) return false;
  return std::visit(
      [&b](const auto& x) {
        using T = std::decay_t<decltype(x)>;
        const T& y = std::get<T>(b);
        if (!SameHeader{}(x.h, y.h)) return false;
        if constexpr (std::is_same_v<T, itch::SystemEvent>) return x.code == y.code;
        if constexpr (std::is_same_v<T, itch::StockDirectory>) {
          return x.stock == y.stock && x.market_category == y.market_category && x.round_lot == y.round_lot &&
                 x.authenticity == y.authenticity;
        }
        if constexpr (std::is_same_v<T, itch::AddOrder>) {
          return x.ref == y.ref && x.side == y.side && x.shares == y.shares && x.stock == y.stock &&
                 x.price == y.price && x.attributed == y.attributed && (!x.attributed || x.mpid == y.mpid);
        }
        if constexpr (std::is_same_v<T, itch::OrderExecuted>) {
          return x.ref == y.ref && x.shares == y.shares && x.match == y.match;
        }
        if constexpr (std::is_same_v<T, itch::OrderExecutedWithPrice>) {
          return x.ref == y.ref && x.shares == y.shares && x.match == y.match && x.printable == y.printable &&
                 x.price == y.price;
        }
        if constexpr (std::is_same_v<T, itch::OrderCancel>) return x.ref == y.ref && x.shares == y.shares;
        if constexpr (std::is_same_v<T, itch::OrderDelete>) return x.ref == y.ref;
        if constexpr (std::is_same_v<T, itch::OrderReplace>) {
          return x.old_ref == y.old_ref && x.new_ref == y.new_ref && x.shares == y.shares && x.price == y.price;
        }
        if constexpr (std::is_same_v<T, itch::Trade>) {
          return x.ref == y.ref && x.side == y.side && x.shares == y.shares && x.stock == y.stock &&
                 x.price == y.price && x.match == y.match;
        }
        if constexpr (std::is_same_v<T, itch::CrossTrade>) {
          return x.shares == y.shares && x.stock == y.stock && x.price == y.price && x.match == y.match &&
                 x.cross_type == y.cross_type;
        }
        if constexpr (std::is_same_v<T, itch::BrokenTrade>) return x.match == y.match;
        if constexpr (std::is_same_v<T, itch::Other>) return x.type == y.type;
      },
      a);
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
  const auto bytes = std::as_bytes(std::span(data, size));
  itch::Event first = sentinel();
  const itch::ParseStatus status = itch::parse(bytes, first);
  const std::size_t length = size == 0 ? 0 : itch::message_length(static_cast<char>(data[0]));

  switch (status) {  // one of five, and each only in its own situation (SPEC 5.2)
    case itch::ParseStatus::Empty: require(size == 0); break;
    case itch::ParseStatus::UnknownType: require(size > 0 && length == 0); break;
    case itch::ParseStatus::BadLength: require(length != 0 && length != size); break;
    case itch::ParseStatus::BadField:
      require(length == size);
      require(((data[0] == 'A' || data[0] == 'F') && data[19] != 'B' && data[19] != 'S') ||
              (data[0] == 'C' && data[31] != 'Y' && data[31] != 'N'));
      break;
    case itch::ParseStatus::Ok: require(size > 0 && length == size); break;
    default: require(false);
  }
  if (status != itch::ParseStatus::Ok) require(is_sentinel(first));

  // The same bytes again, and a copy at every other alignment, give the same result.
  for (std::size_t shift = 0; shift < 8; ++shift) {
    const std::unique_ptr<std::byte[]> block(new std::byte[size + shift]);
    if (size != 0) std::memcpy(block.get() + shift, data, size);
    itch::Event again = sentinel();
    require(itch::parse(std::span<const std::byte>(block.get() + shift, size), again) == status);
    require(status == itch::ParseStatus::Ok ? same(first, again) : is_sentinel(again));
  }
  return 0;
}
