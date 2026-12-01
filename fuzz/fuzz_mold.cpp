// T2.10: input is one datagram. Ok implies that 20 plus the sum of (2 + length) is the size, and that walking
// the blocks stays inside (SPEC 9.3).
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <span>

#include "irr/mold.hpp"

namespace {

void require(bool ok) {
  if (!ok) std::abort();
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
  namespace mold = irr::mold;
  const auto bytes = std::as_bytes(std::span(data, size));
  mold::PacketView p{};
  p.seq = 0xabcdef;
  p.count = 777;
  const mold::DecodeStatus status = mold::decode(bytes, p);
  if (status != mold::DecodeStatus::Ok) {
    require(p.seq == 0xabcdef && p.count == 777 && p.blocks.empty());
    require((status == mold::DecodeStatus::TooShort) == (size < 20));
    return 0;
  }
  require(size >= 20);
  const unsigned count = data[18] * 256U + data[19];
  std::uint64_t seq = 0;
  for (std::size_t i = 10; i < 18; ++i) seq = (seq << 8U) | data[i];
  require(p.seq == seq);
  require(p.kind == (count == 0       ? mold::PacketKind::Heartbeat
                     : count == 65535 ? mold::PacketKind::EndOfSession
                                      : mold::PacketKind::Data));
  require(p.count == (count == 65535 ? 0U : count));
  require(p.blocks.size() == size - 20);
  require(p.blocks.empty() || p.blocks.data() == bytes.data() + 20);

  std::size_t at = 20;
  for (unsigned k = 0; k < p.count; ++k) {
    require(size - at >= 2);
    const std::size_t length = data[at] * 256U + data[at + 1];
    require(mold::skip_blocks(p, static_cast<std::uint16_t>(k)).size() == size - at);
    at += 2;
    require(size - at >= length);
    at += length;
    if (k > 64) break;  // skip_blocks walks from the front; all blocks would be quadratic
  }
  if (p.count <= 64) require(at == size);
  require(mold::skip_blocks(p, p.count).empty());
  return 0;
}
