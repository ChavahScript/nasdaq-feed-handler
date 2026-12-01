#include "irr/itch.hpp"

#include <concepts>

namespace irr::itch {
namespace {

// The length is checked before any field is read, so every offset below is inside the message.
// Byte by byte: no alignment, host byte order or signed shift is involved.
template <std::size_t Width>
std::uint64_t read_be(std::span<const std::byte> msg, std::size_t offset) noexcept {
  static_assert(Width <= 8);
  std::uint64_t value = 0;
  for (std::size_t i = 0; i < Width; ++i) {
    value = (value << 8) | std::to_integer<std::uint64_t>(msg[offset + i]);
  }
  return value;
}

template <std::unsigned_integral T>
T read_uint(std::span<const std::byte> msg, std::size_t offset) noexcept {
  return static_cast<T>(read_be<sizeof(T)>(msg, offset));
}

char read_char(std::span<const std::byte> msg, std::size_t offset) noexcept {
  return static_cast<char>(msg[offset]);
}

template <std::size_t Width>
std::array<char, Width> read_alpha(std::span<const std::byte> msg, std::size_t offset) noexcept {
  std::array<char, Width> text{};
  for (std::size_t i = 0; i < Width; ++i) {
    text[i] = read_char(msg, offset + i);
  }
  return text;
}

Header read_header(std::span<const std::byte> msg) noexcept {
  return {.locate = read_uint<std::uint16_t>(msg, 1),
          .tracking = read_uint<std::uint16_t>(msg, 3),
          .timestamp_ns = read_be<6>(msg, 5)};
}

ParseStatus parse_add(std::span<const std::byte> msg, bool attributed, Event& out) noexcept {
  const char side = read_char(msg, 19);
  if (side != 'B' && side != 'S') {
    return ParseStatus::BadField;
  }
  out = AddOrder{.h = read_header(msg),
                 .ref = read_uint<std::uint64_t>(msg, 11),
                 .side = side == 'B' ? Side::Buy : Side::Sell,
                 .shares = read_uint<std::uint32_t>(msg, 20),
                 .stock = read_alpha<8>(msg, 24),
                 .price = read_uint<std::uint32_t>(msg, 32),
                 .attributed = attributed,
                 .mpid = attributed ? read_alpha<4>(msg, 36) : std::array<char, 4>{}};
  return ParseStatus::Ok;
}

ParseStatus parse_executed_with_price(std::span<const std::byte> msg, Event& out) noexcept {
  const char printable = read_char(msg, 31);
  if (printable != 'Y' && printable != 'N') {
    return ParseStatus::BadField;
  }
  out = OrderExecutedWithPrice{.h = read_header(msg),
                               .ref = read_uint<std::uint64_t>(msg, 11),
                               .shares = read_uint<std::uint32_t>(msg, 19),
                               .match = read_uint<std::uint64_t>(msg, 23),
                               .printable = printable == 'Y',
                               .price = read_uint<std::uint32_t>(msg, 32)};
  return ParseStatus::Ok;
}

}  // namespace

std::size_t message_length(char type) noexcept {
  switch (type) {
    case 'S': return 12;
    case 'R': return 39;
    case 'H': return 25;
    case 'Y': return 20;
    case 'L': return 26;
    case 'V': return 35;
    case 'W': return 12;
    case 'K': return 28;
    case 'J': return 35;
    case 'h': return 21;
    case 'A': return 36;
    case 'F': return 40;
    case 'E': return 31;
    case 'C': return 36;
    case 'X': return 23;
    case 'D': return 19;
    case 'U': return 35;
    case 'P': return 44;
    case 'Q': return 40;
    case 'B': return 19;
    case 'I': return 50;
    case 'N': return 20;
    case 'O': return 48;
    default: return 0;
  }
}

ParseStatus parse(std::span<const std::byte> msg, Event& out) noexcept {
  if (msg.empty()) {
    return ParseStatus::Empty;
  }
  const char type = read_char(msg, 0);
  const std::size_t length = message_length(type);
  if (length == 0) {
    return ParseStatus::UnknownType;
  }
  if (msg.size() != length) {
    return ParseStatus::BadLength;
  }

  switch (type) {
    case 'S':
      out = SystemEvent{.h = read_header(msg), .code = read_char(msg, 11)};
      break;
    case 'R':
      out = StockDirectory{.h = read_header(msg),
                           .stock = read_alpha<8>(msg, 11),
                           .market_category = read_char(msg, 19),
                           .round_lot = read_uint<std::uint32_t>(msg, 21),
                           .authenticity = read_char(msg, 29)};
      break;
    case 'A':
      return parse_add(msg, false, out);
    case 'F':
      return parse_add(msg, true, out);
    case 'E':
      out = OrderExecuted{.h = read_header(msg),
                          .ref = read_uint<std::uint64_t>(msg, 11),
                          .shares = read_uint<std::uint32_t>(msg, 19),
                          .match = read_uint<std::uint64_t>(msg, 23)};
      break;
    case 'C':
      return parse_executed_with_price(msg, out);
    case 'X':
      out = OrderCancel{.h = read_header(msg),
                        .ref = read_uint<std::uint64_t>(msg, 11),
                        .shares = read_uint<std::uint32_t>(msg, 19)};
      break;
    case 'D':
      out = OrderDelete{.h = read_header(msg), .ref = read_uint<std::uint64_t>(msg, 11)};
      break;
    case 'U':
      out = OrderReplace{.h = read_header(msg),
                         .old_ref = read_uint<std::uint64_t>(msg, 11),
                         .new_ref = read_uint<std::uint64_t>(msg, 19),
                         .shares = read_uint<std::uint32_t>(msg, 27),
                         .price = read_uint<std::uint32_t>(msg, 31)};
      break;
    case 'P':
      out = Trade{.h = read_header(msg),
                  .ref = read_uint<std::uint64_t>(msg, 11),
                  .side = read_char(msg, 19),
                  .shares = read_uint<std::uint32_t>(msg, 20),
                  .stock = read_alpha<8>(msg, 24),
                  .price = read_uint<std::uint32_t>(msg, 32),
                  .match = read_uint<std::uint64_t>(msg, 36)};
      break;
    case 'Q':
      out = CrossTrade{.h = read_header(msg),
                       .shares = read_uint<std::uint64_t>(msg, 11),
                       .stock = read_alpha<8>(msg, 19),
                       .price = read_uint<std::uint32_t>(msg, 27),
                       .match = read_uint<std::uint64_t>(msg, 31),
                       .cross_type = read_char(msg, 39)};
      break;
    case 'B':
      out = BrokenTrade{.h = read_header(msg), .match = read_uint<std::uint64_t>(msg, 11)};
      break;
    default:
      out = Other{.h = read_header(msg), .type = type};
      break;
  }
  return ParseStatus::Ok;
}

}  // namespace irr::itch
