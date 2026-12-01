// A second arbiter, written from rules R0 to R11 of SPEC 10.3 and nothing else, and the packet helpers
// of the arbiter tests. The model keeps message numbers only, no bytes.
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "irr/arbiter.hpp"
#include "irr/mold.hpp"
#include "support/bytes.hpp"
#include "support/ref_hash.hpp"

namespace irrtest {

// The bytes sent under a sequence number: a function of the number, so that any delivery can be checked.
inline Bytes message_for(std::uint64_t seq) {
  const std::uint64_t r = ref_mix64(seq);
  Bytes b(static_cast<std::size_t>(r % 7U));  // 0 to 6 bytes; a length of zero is allowed (SPEC 9.1)
  for (std::size_t i = 0; i < b.size(); ++i) b[i] = static_cast<std::byte>((r >> (8U + 8U * i)) & 0xffU);
  return b;
}
inline Bytes blocks_for(std::uint64_t first, std::uint64_t count) {
  Bytes out;
  for (std::uint64_t k = 0; k < count; ++k) append_block(out, message_for(first + k));
  return out;
}

struct Packet {
  irr::mold::PacketKind kind = irr::mold::PacketKind::Data;
  std::uint64_t seq = 0;
  std::uint16_t count = 0;
  char session = 'S';
};

struct Ev {
  char what;  // 'r' run, 'g' gap, 'e' end
  std::uint64_t first, last;
  friend bool operator==(const Ev&, const Ev&) = default;
};
inline std::string show(const std::vector<Ev>& events) {
  std::string out;
  for (const Ev& e : events) {
    if (!out.empty()) out += "; ";
    if (e.what == 'e') {
      out += "end " + std::to_string(e.first);
    } else {
      out += (e.what == 'r' ? "run " : "gap ") + std::to_string(e.first) + "-" + std::to_string(e.last);
    }
  }
  return out;
}

// Records events and checks every delivered byte against message_for.
class RecordingSink : public irr::RunSink {
 public:
  void on_run(const irr::Run& r) override {
    events.push_back({'r', r.first_seq, r.first_seq + r.count - 1});
    std::size_t at = 0;
    bool same = true;
    for (std::uint64_t k = 0; k < r.count && same; ++k) {
      if (r.blocks.size() - at < 2) {
        same = false;
        break;
      }
      const auto len = static_cast<std::size_t>(read_uint(r.blocks, at, 2));
      at += 2;
      const Bytes want = message_for(r.first_seq + k);
      if (len != want.size() || r.blocks.size() - at < len ||
          !std::equal(want.begin(), want.end(), r.blocks.begin() + static_cast<std::ptrdiff_t>(at))) {
        same = false;
        break;
      }
      at += len;
    }
    if (!same || at != r.blocks.size()) bytes_ok = false;
  }
  void on_gap(std::uint64_t first, std::uint64_t last) override { events.push_back({'g', first, last}); }
  void on_end(std::uint64_t next_seq) override { events.push_back({'e', next_seq, next_seq}); }

  std::vector<Ev> events;
  bool bytes_ok = true;
};

// Gives one packet to the arbiter. The blocks live in a heap block of exact size that is gone afterwards,
// so that ASan sees a span that is kept too long.
inline void give(irr::Arbiter& a, unsigned line, std::uint64_t now, const Packet& p) {
  const HeapCopy blocks(p.kind == irr::mold::PacketKind::Data ? blocks_for(p.seq, p.count) : Bytes{});
  irr::mold::PacketView v{};
  v.session.fill(p.session);
  v.seq = p.seq;
  v.count = p.kind == irr::mold::PacketKind::Data ? p.count : std::uint16_t{0};
  v.kind = p.kind;
  v.blocks = blocks.view();
  a.on_packet(line, now, v);
}

class ArbiterModel {
 public:
  explicit ArbiterModel(const irr::ArbiterConfig& c, bool forget_next_after_gap = false)
      : cfg_(c), next_(c.start_seq), forget_next_(forget_next_after_gap), line_next_{c.start_seq, c.start_seq} {}

  void packet(unsigned line, std::uint64_t now, const Packet& p) {
    using irr::mold::PacketKind;
    if (!session_) session_ = p.session;  // R0
    if (*session_ != p.session) {         // R1
      ++n.wrong_session;
      return;
    }
    if (ended_) {  // R2
      ++n.after_end;
      return;
    }
    const std::uint64_t count = p.kind == PacketKind::Data ? p.count : 0;
    if (p.seq > UINT64_MAX - count) {
      ++n.bad_seq;
      return;
    }
    const std::uint64_t e = p.seq + count;
    if (p.kind != PacketKind::EndOfSession && eos_ && e > *eos_) {
      ++n.eos_conflict;
      return;
    }
    delivered_ = false;
    if (p.kind == PacketKind::Heartbeat) {  // R3
      ++n.heartbeats;
      see(line, p.seq);
    } else if (p.kind == PacketKind::EndOfSession) {  // R4
      if (p.seq < evidence() || (eos_ && *eos_ != p.seq)) {
        ++n.eos_conflict;
        return;
      }
      eos_ = p.seq;
      see(line, p.seq);
    } else {
      see(line, e);
      data(p.seq, e);
    }
    settle(now);
  }

  void tick(std::uint64_t now) {
    if (ended_ || !open() || !since_ || now - *since_ < cfg_.gap_timeout_ns) return;  // R10
    delivered_ = false;
    declare();
    settle(now);
  }

  [[nodiscard]] std::uint64_t next() const { return next_; }
  [[nodiscard]] bool ended() const { return ended_; }
  [[nodiscard]] std::size_t pending() const { return pending_.size(); }

  std::vector<Ev> events;
  irr::ArbiterCounters n;

 private:
  void see(unsigned line, std::uint64_t e) { line_next_.at(line) = std::max(line_next_.at(line), e); }
  [[nodiscard]] std::uint64_t evidence() const {
    std::uint64_t m = std::max(line_next_[0], line_next_[1]);
    if (eos_) m = std::max(m, *eos_);
    for (const auto& [s, e] : pending_) m = std::max(m, e);
    return m;
  }
  [[nodiscard]] bool open() const { return evidence() > next_; }

  void deliver(std::uint64_t s, std::uint64_t e) {
    if (s < next_) ++n.partial;
    events.push_back({'r', next_, e - 1});
    ++n.runs;
    n.messages += e - next_;
    next_ = e;
    delivered_ = true;
  }
  void data(std::uint64_t s, std::uint64_t e) {
    if (e <= next_) {  // R5
      bool in_gap = false;
      for (const auto& [a, b] : gaps_) in_gap = in_gap || (s <= b && a < e);
      ++(in_gap ? n.late : n.dup);
    } else if (s <= next_) {  // R6
      deliver(s, e);
      drain();
    } else {  // R7
      const auto it = pending_.find(s);
      if (it != pending_.end() && it->second >= e) {
        ++n.dup;
        return;
      }
      pending_[s] = e;
      if (pending_.size() > cfg_.max_pending) {
        ++n.overflow;
        declare();
      }
    }
  }
  void drain() {  // R8
    while (!pending_.empty() && pending_.begin()->first <= next_) {
      const auto [s, e] = *pending_.begin();
      pending_.erase(pending_.begin());
      if (e > next_) {
        deliver(s, e);
      } else {
        ++n.pending_superseded;
      }
    }
  }
  void declare() {  // R11
    const std::uint64_t target = pending_.empty() ? evidence() : pending_.begin()->first;
    events.push_back({'g', next_, target - 1});
    gaps_.emplace_back(next_, target - 1);
    ++n.gaps;
    n.missing += target - next_;
    if (!forget_next_) next_ = target;
    drain();
  }
  void settle(std::uint64_t now) {  // R9
    if (eos_ && next_ == *eos_ && pending_.empty()) {
      events.push_back({'e', next_, next_});
      ended_ = true;
    }
    if (!open()) {
      since_.reset();
    } else if (!since_ || delivered_) {
      since_ = now;
    }
  }

  irr::ArbiterConfig cfg_;
  std::uint64_t next_;
  bool forget_next_;
  // SPEC 10.2 gives no first value. Before any packet both lines expect start_seq; with 0 an end number below
  // the start would be accepted and the stream could never end, against SPEC 10.5.
  std::array<std::uint64_t, 2> line_next_;
  std::optional<char> session_;
  std::map<std::uint64_t, std::uint64_t> pending_;  // first -> one past the last
  std::optional<std::uint64_t> since_, eos_;
  std::vector<std::pair<std::uint64_t, std::uint64_t>> gaps_;
  bool ended_ = false, delivered_ = false;
};

inline std::string show(const irr::ArbiterCounters& c) {
  std::string out;
  const auto add = [&out](const char* name, std::uint64_t v) {
    if (v != 0) out += std::string(out.empty() ? "" : " ") + name + "=" + std::to_string(v);
  };
  add("heartbeats", c.heartbeats);
  add("wrong_session", c.wrong_session);
  add("after_end", c.after_end);
  add("bad_seq", c.bad_seq);
  add("eos_conflict", c.eos_conflict);
  add("dup", c.dup);
  add("late", c.late);
  add("partial", c.partial);
  add("pending_superseded", c.pending_superseded);
  add("overflow", c.overflow);
  add("runs", c.runs);
  add("messages", c.messages);
  add("gaps", c.gaps);
  add("missing", c.missing);
  return out;
}

}  // namespace irrtest
