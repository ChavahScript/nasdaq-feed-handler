// T2.32: the input is a list of (line, kind, sequence, count, time step); checks SPEC 10.5.
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <span>
#include <vector>

#include "irr/arbiter.hpp"

namespace {

void require(bool ok) {
  if (!ok) std::abort();
}

// The message sent under a sequence number: 0 to 3 bytes, a function of the number.
std::size_t message_length(std::uint64_t seq) { return static_cast<std::size_t>(seq % 4U); }
std::byte message_byte(std::uint64_t seq, std::size_t i) {
  return static_cast<std::byte>((seq * 131U + i * 17U) & 0xffU);
}

class Checker : public irr::RunSink {
 public:
  explicit Checker(std::uint64_t start) : next_(start) {}
  void on_run(const irr::Run& r) override {
    require(!ended_ && r.count > 0 && r.first_seq == next_);
    std::size_t at = 0;
    for (unsigned k = 0; k < r.count; ++k) {
      const std::uint64_t seq = r.first_seq + k;
      require(r.blocks.size() - at >= 2);
      const std::size_t length = std::to_integer<std::size_t>(r.blocks[at]) * 256U +
                                 std::to_integer<std::size_t>(r.blocks[at + 1]);
      at += 2;
      require(length == message_length(seq) && r.blocks.size() - at >= length);
      for (std::size_t i = 0; i < length; ++i) require(r.blocks[at + i] == message_byte(seq, i));
      at += length;
    }
    require(at == r.blocks.size());
    next_ += r.count;
    ++runs;
    messages += r.count;
  }
  void on_gap(std::uint64_t first, std::uint64_t last) override {
    require(!ended_ && first == next_ && last >= first);
    next_ = last + 1;
    ++gaps;
    missing += last - first + 1;
  }
  void on_end(std::uint64_t next_seq) override {
    require(!ended_ && next_seq == next_);
    ended_ = true;
  }
  [[nodiscard]] std::uint64_t next() const { return next_; }
  [[nodiscard]] bool ended() const { return ended_; }
  std::uint64_t runs = 0, messages = 0, gaps = 0, missing = 0;

 private:
  std::uint64_t next_;
  bool ended_ = false;
};

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
  if (size < 2) return 0;
  irr::ArbiterConfig config;
  config.start_seq = data[0] < 250 ? 1U + data[0] : UINT64_MAX - data[0];
  config.max_pending = data[1] % 9U;
  if (config.max_pending == 8) config.max_pending = 256;
  Checker sink(config.start_seq);
  irr::Arbiter arbiter(config, sink);
  std::uint64_t now = 0;
  std::optional<char> session;  // of the first packet (R0)
  bool end_accepted = false;

  // One step is 5 bytes: line and kind, sequence (2, relative to the start), count, time step in ms.
  for (std::size_t at = 2; at + 5 <= size; at += 5) {
    const std::uint8_t what = data[at];
    now += std::uint64_t{data[at + 4]} * 1'000'000U;
    const unsigned kind = (what >> 1U) % 16U;
    if (kind < 3) {
      arbiter.on_tick(now);
    } else {
      irr::mold::PacketView p{};
      p.session.fill((what & 0xe0U) == 0xe0U ? 'T' : 'S');
      if (!session) session = p.session[0];
      const std::uint64_t offset = data[at + 1] * 256U + data[at + 2];
      // The top bit of the offset reaches for the neighbourhood of 2^64.
      p.seq = offset >= 0xfff0U ? UINT64_MAX - (0xffffU - offset) : config.start_seq - 2U + offset % 512U;
      std::vector<std::byte> blocks;
      if (kind == 3) {
        p.kind = irr::mold::PacketKind::EndOfSession;
      } else if (kind == 4) {
        p.kind = irr::mold::PacketKind::Heartbeat;
      } else {
        p.kind = irr::mold::PacketKind::Data;
        p.count = static_cast<std::uint16_t>(1U + data[at + 3] % 8U);
        for (unsigned k = 0; k < p.count; ++k) {
          const std::uint64_t seq = p.seq + k;
          blocks.push_back(std::byte{0});
          blocks.push_back(static_cast<std::byte>(message_length(seq)));
          for (std::size_t i = 0; i < message_length(seq); ++i) blocks.push_back(message_byte(seq, i));
        }
        p.blocks = blocks;
      }
      const irr::ArbiterCounters before = arbiter.counters();
      arbiter.on_packet(what & 1U, now, p);
      const irr::ArbiterCounters& after = arbiter.counters();
      if (kind == 3 && after.wrong_session == before.wrong_session && after.after_end == before.after_end &&
          after.eos_conflict == before.eos_conflict && after.bad_seq == before.bad_seq) {
        end_accepted = true;
      }
    }
    const irr::ArbiterCounters& c = arbiter.counters();
    require(arbiter.next_seq() == sink.next() && arbiter.ended() == sink.ended());
    require(c.runs == sink.runs && c.messages == sink.messages && c.gaps == sink.gaps && c.missing == sink.missing);
  }

  // Ticks alone close every open gap, one timeout each (at most 256 pending packets and one tail), and lead
  // to the end once an end has been accepted.
  for (int i = 0; i < 300 && !arbiter.ended(); ++i) {
    now += config.gap_timeout_ns;
    arbiter.on_tick(now);
  }
  if (end_accepted) require(arbiter.ended());
  if (!arbiter.ended()) {
    // Nothing is open now, so an end right here is accepted and ends the session at once.
    irr::mold::PacketView end{};
    end.session.fill(session.value_or('S'));
    end.kind = irr::mold::PacketKind::EndOfSession;
    end.seq = arbiter.next_seq();
    arbiter.on_packet(0, now, end);
    require(arbiter.ended());
  }
  return 0;
}
