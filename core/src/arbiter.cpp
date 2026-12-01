#include "irr/arbiter.hpp"

#include <algorithm>
#include <limits>

namespace irr {

// line_next_ starts at start_seq, not at 0: an end number below the first sequence number to
// deliver could never be reached, so R4 has to see it as a conflict (SPEC 10.5).
Arbiter::Arbiter(const ArbiterConfig& config, RunSink& sink)
    : config_(config),
      sink_(sink),
      next_(config.start_seq),
      line_next_{config.start_seq, config.start_seq} {}

// The end of every pending packet and eos are covered: both went into line_next_ on arrival.
std::uint64_t Arbiter::evidence() const noexcept {
  return std::max(line_next_[0], line_next_[1]);
}

void Arbiter::on_packet(unsigned line, std::uint64_t now_ns, const mold::PacketView& packet) {
  if (!session_) {  // R0
    session_ = packet.session;
  } else if (*session_ != packet.session) {  // R1
    ++counters_.wrong_session;
    return;
  }
  if (ended_) {  // R2
    ++counters_.after_end;
    return;
  }
  if (packet.seq > std::numeric_limits<std::uint64_t>::max() - packet.count) {
    ++counters_.bad_seq;
    return;
  }
  const std::uint64_t end = packet.seq + packet.count;
  const std::uint64_t delivered_before = counters_.messages;
  if (packet.kind == mold::PacketKind::EndOfSession) {  // R4
    if (packet.seq < evidence() || (eos_ && *eos_ != packet.seq)) {
      ++counters_.eos_conflict;
      return;
    }
    eos_ = packet.seq;
  } else if (eos_ && end > *eos_) {  // R2
    ++counters_.eos_conflict;
    return;
  }
  auto& line_next = line_next_[line == 0 ? 0 : 1];
  line_next = std::max(line_next, end);
  if (packet.kind == mold::PacketKind::Heartbeat) {  // R3
    ++counters_.heartbeats;
  } else if (packet.kind == mold::PacketKind::Data) {
    on_data(packet);
  }
  settle(now_ns, counters_.messages != delivered_before);
}

void Arbiter::on_tick(std::uint64_t now_ns) {  // R10
  // since_ is set exactly while a gap is open (R9). A clock value before it is no time at all.
  if (!since_ || now_ns < *since_ || now_ns - *since_ < config_.gap_timeout_ns) {
    return;
  }
  const std::uint64_t delivered_before = counters_.messages;
  declare();
  settle(now_ns, counters_.messages != delivered_before);
}

void Arbiter::on_data(const mold::PacketView& packet) {
  const std::uint64_t first = packet.seq;
  const std::uint64_t end = first + packet.count;
  if (end <= next_) {  // R5
    ++(in_declared_gap(first, end) ? counters_.late : counters_.dup);
    return;
  }
  if (first <= next_) {  // R6
    deliver(first, packet.count, packet.blocks);
    drain();
    return;
  }
  // R7
  const auto found = pending_.find(first);
  if (found != pending_.end() && found->second.count >= packet.count) {
    ++counters_.dup;
    return;
  }
  pending_.insert_or_assign(
      first, Held{packet.count, std::vector<std::byte>(packet.blocks.begin(), packet.blocks.end())});
  if (pending_.size() > config_.max_pending) {
    ++counters_.overflow;
    declare();
  }
}

// Hands on the part of the packet that is not delivered yet. first <= next_ < first + count.
void Arbiter::deliver(std::uint64_t first, std::uint16_t count, std::span<const std::byte> blocks) {
  const auto skip = static_cast<std::uint16_t>(next_ - first);
  if (skip > 0) {
    ++counters_.partial;
  }
  const mold::PacketView view{{}, first, count, mold::PacketKind::Data, blocks};
  const Run run{next_, static_cast<std::uint16_t>(count - skip), mold::skip_blocks(view, skip)};
  next_ = first + count;
  ++counters_.runs;
  counters_.messages += run.count;
  sink_.on_run(run);
}

void Arbiter::drain() {  // R8
  while (!pending_.empty() && pending_.begin()->first <= next_) {
    const auto node = pending_.extract(pending_.begin());
    if (node.key() + node.mapped().count > next_) {
      deliver(node.key(), node.mapped().count, node.mapped().blocks);
    } else {
      ++counters_.pending_superseded;
    }
  }
}

void Arbiter::declare() {  // R11
  const std::uint64_t target = pending_.empty() ? evidence() : pending_.begin()->first;
  const Range gap{next_, target - 1};
  gaps_.push_back(gap);
  ++counters_.gaps;
  counters_.missing += target - next_;
  next_ = target;
  sink_.on_gap(gap.first, gap.last);
  drain();
}

void Arbiter::settle(std::uint64_t now_ns, bool delivered) {  // R9
  if (evidence() <= next_) {
    since_.reset();
  } else if (!since_ || delivered) {
    since_ = now_ns;
  }
  if (eos_ && next_ == *eos_ && pending_.empty() && !ended_) {
    ended_ = true;
    sink_.on_end(next_);
  }
}

bool Arbiter::in_declared_gap(std::uint64_t first, std::uint64_t end) const noexcept {
  const auto gap = std::ranges::lower_bound(gaps_, first, {}, &Range::last);
  return gap != gaps_.end() && gap->first < end;
}

}  // namespace irr
