#include "irr/mold.hpp"

namespace irr::mold {
namespace {

constexpr std::size_t header_size = 20;
constexpr std::uint16_t end_of_session_count = 0xffff;

// Big-endian, byte by byte: the datagram has no alignment.
std::uint64_t load_be(std::span<const std::byte> bytes) noexcept {
  std::uint64_t value = 0;
  for (const std::byte b : bytes) {
    value = (value << 8U) | std::to_integer<std::uint64_t>(b);
  }
  return value;
}

// Takes one block off the front. False if the length field or the message does not fit.
bool drop_block(std::span<const std::byte>& rest) noexcept {
  if (rest.size() < 2) {
    return false;
  }
  const auto length = static_cast<std::size_t>(load_be(rest.first(2)));
  if (rest.size() - 2 < length) {
    return false;
  }
  rest = rest.subspan(2 + length);
  return true;
}

}  // namespace

DecodeStatus decode(std::span<const std::byte> datagram, PacketView& out) noexcept {
  if (datagram.size() < header_size) {
    return DecodeStatus::TooShort;
  }
  const auto blocks = datagram.subspan(header_size);
  const auto count = static_cast<std::uint16_t>(load_be(datagram.subspan(18, 2)));
  const bool ends = count == end_of_session_count;

  const std::uint16_t block_count = ends ? std::uint16_t{0} : count;
  auto rest = blocks;
  for (std::uint16_t i = 0; i < block_count; ++i) {
    if (!drop_block(rest)) {
      return DecodeStatus::Truncated;
    }
  }
  if (!rest.empty()) {
    return DecodeStatus::Trailing;
  }

  for (std::size_t i = 0; i < out.session.size(); ++i) {
    out.session[i] = static_cast<char>(std::to_integer<unsigned char>(datagram[i]));
  }
  out.seq = load_be(datagram.subspan(10, 8));
  out.count = block_count;
  out.kind = ends         ? PacketKind::EndOfSession
             : count == 0 ? PacketKind::Heartbeat
                          : PacketKind::Data;
  out.blocks = blocks;
  return DecodeStatus::Ok;
}

std::span<const std::byte> skip_blocks(const PacketView& p, std::uint16_t skip) noexcept {
  auto rest = p.blocks;
  for (std::uint16_t i = 0; i < skip && drop_block(rest); ++i) {
  }
  return rest;
}

}  // namespace irr::mold
