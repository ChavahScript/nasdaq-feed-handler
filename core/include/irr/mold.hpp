// MoldUDP64 downstream packets (SPEC 9).
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace irr::mold {

enum class DecodeStatus : std::uint8_t { Ok, TooShort, Truncated, Trailing };
enum class PacketKind : std::uint8_t { Data, Heartbeat, EndOfSession };

struct PacketView {
  std::array<char, 10> session;
  std::uint64_t seq;
  std::uint16_t count;  // blocks; 0 for heartbeat and end of session
  PacketKind kind;
  std::span<const std::byte> blocks;  // exactly the block bytes, already checked
};

// Fills `out` only when the result is Ok.
DecodeStatus decode(std::span<const std::byte> datagram, PacketView& out) noexcept;

// The block bytes that remain after the first `skip` blocks; skip <= p.count.
std::span<const std::byte> skip_blocks(const PacketView& p, std::uint16_t skip) noexcept;

}  // namespace irr::mold
