#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <variant>

// ITCH 5.0 messages (SPEC 4) and the parser (SPEC 5).
namespace irr::itch {

enum class Side : std::uint8_t { Buy = 'B', Sell = 'S' };

struct Header {
  std::uint16_t locate;
  std::uint16_t tracking;
  std::uint64_t timestamp_ns;  // since midnight; 48 bits on the wire
};

struct SystemEvent {  // S
  Header h;
  char code;
};

struct StockDirectory {  // R, four of its fields
  Header h;
  std::array<char, 8> stock;
  char market_category;
  std::uint32_t round_lot;
  char authenticity;
};

struct AddOrder {  // A, F
  Header h;
  std::uint64_t ref;
  Side side;
  std::uint32_t shares;
  std::array<char, 8> stock;
  std::uint32_t price;
  bool attributed;           // true for F
  std::array<char, 4> mpid;  // zero bytes for A
};

struct OrderExecuted {  // E
  Header h;
  std::uint64_t ref;
  std::uint32_t shares;
  std::uint64_t match;
};

struct OrderExecutedWithPrice {  // C
  Header h;
  std::uint64_t ref;
  std::uint32_t shares;
  std::uint64_t match;
  bool printable;
  std::uint32_t price;  // of the execution; the order keeps its own
};

struct OrderCancel {  // X, part of the order
  Header h;
  std::uint64_t ref;
  std::uint32_t shares;
};

struct OrderDelete {  // D
  Header h;
  std::uint64_t ref;
};

struct OrderReplace {  // U
  Header h;
  std::uint64_t old_ref;
  std::uint64_t new_ref;
  std::uint32_t shares;
  std::uint32_t price;
};

struct Trade {  // P
  Header h;
  std::uint64_t ref;
  char side;
  std::uint32_t shares;
  std::array<char, 8> stock;
  std::uint32_t price;
  std::uint64_t match;
};

struct CrossTrade {  // Q
  Header h;
  std::uint64_t shares;  // 8 bytes here, 4 in every other type
  std::array<char, 8> stock;
  std::uint32_t price;
  std::uint64_t match;
  char cross_type;
};

struct BrokenTrade {  // B
  Header h;
  std::uint64_t match;
};

struct Other {  // the header-only types of SPEC 4.3
  Header h;
  char type;
};

using Event = std::variant<SystemEvent, StockDirectory, AddOrder, OrderExecuted,
                           OrderExecutedWithPrice, OrderCancel, OrderDelete, OrderReplace, Trade,
                           CrossTrade, BrokenTrade, Other>;

enum class ParseStatus : std::uint8_t { Ok, Empty, UnknownType, BadLength, BadField };

// The exact length of a message of this type, type byte included; 0 for an unknown type.
std::size_t message_length(char type) noexcept;

// Decodes one message. `out` changes only when the status is Ok.
ParseStatus parse(std::span<const std::byte> msg, Event& out) noexcept;

}  // namespace irr::itch
