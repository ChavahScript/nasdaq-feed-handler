// A/B arbiter (SPEC 10): packets and a clock value in, events out.
// No sockets, no threads, no clock of its own.
#pragma once

#include "irr/mold.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <vector>

namespace irr {

struct Run {
  std::uint64_t first_seq;
  std::uint16_t count;
  std::span<const std::byte> blocks;
};

struct RunSink {
  virtual ~RunSink() = default;
  virtual void on_run(const Run&) = 0;                               // span valid during the call only
  virtual void on_gap(std::uint64_t first, std::uint64_t last) = 0;  // both inclusive
  virtual void on_end(std::uint64_t next_seq) = 0;                   // at most once
};

struct ArbiterConfig {
  std::uint64_t start_seq = 1;
  std::uint64_t gap_timeout_ns = 50'000'000;
  std::size_t max_pending = 256;
};

struct ArbiterCounters {
  std::uint64_t heartbeats = 0, wrong_session = 0, after_end = 0, bad_seq = 0, eos_conflict = 0,
                dup = 0, late = 0, partial = 0, pending_superseded = 0, overflow = 0, runs = 0,
                messages = 0, gaps = 0, missing = 0;  // messages delivered; messages in gaps
};

class Arbiter {
 public:
  Arbiter(const ArbiterConfig& config, RunSink& sink);

  void on_packet(unsigned line, std::uint64_t now_ns, const mold::PacketView& packet);
  void on_tick(std::uint64_t now_ns);

  std::uint64_t next_seq() const noexcept { return next_; }
  bool ended() const noexcept { return ended_; }
  const ArbiterCounters& counters() const noexcept { return counters_; }

 private:
  struct Held {
    std::uint16_t count;
    std::vector<std::byte> blocks;
  };
  struct Range {
    std::uint64_t first;
    std::uint64_t last;
  };

  std::uint64_t evidence() const noexcept;
  void on_data(const mold::PacketView& packet);
  void deliver(std::uint64_t first, std::uint16_t count, std::span<const std::byte> blocks);
  void drain();
  void declare();
  void settle(std::uint64_t now_ns, bool delivered);
  bool in_declared_gap(std::uint64_t first, std::uint64_t end) const noexcept;

  ArbiterConfig config_;
  RunSink& sink_;
  ArbiterCounters counters_;
  std::uint64_t next_;
  std::optional<std::array<char, 10>> session_;
  std::map<std::uint64_t, Held> pending_;  // by first sequence number; all start beyond next_
  std::optional<std::uint64_t> since_;     // when the open gap was noticed
  std::array<std::uint64_t, 2> line_next_;
  std::optional<std::uint64_t> eos_;
  std::vector<Range> gaps_;  // ascending and disjoint, because next_ only grows
  bool ended_ = false;
};

}  // namespace irr
