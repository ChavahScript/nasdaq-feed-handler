// Receiver (SPEC 12 and 13): two multicast sockets, the arbiter, the queue, a consumer, replies.
// Linux only.
#pragma once

#include "irr/arbiter.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

namespace irr {

struct ReceiverConfig {
  std::string if_addr, group_a, group_b, reply_addr;
  std::uint16_t port = 30777, reply_port = 30778;
  ArbiterConfig arbiter{};
  std::size_t queue_capacity = 1024;
  bool two_threads = true;
  std::uint32_t spin_us = 0;                                     // busy-wait before each reply (16.8)
  std::function<void(std::string_view role)> on_thread_start{};  // "reader" or "book"
};

struct Consumer {
  virtual ~Consumer() = default;
  virtual void on_message(std::uint64_t seq, std::span<const std::byte> msg) = 0;
  virtual std::uint64_t reply_hash() const = 0;  // F in M2, H from M3
  virtual std::uint64_t reply_live() const = 0;  // 0 in M2
  virtual std::uint64_t rejects() const = 0;
};

// Keeps the stream hash F (SPEC 6.6) and the message count.
class CountingConsumer final : public Consumer {
 public:
  void on_message(std::uint64_t seq, std::span<const std::byte> msg) override;
  std::uint64_t reply_hash() const override { return hash_; }
  std::uint64_t reply_live() const override { return 0; }
  std::uint64_t rejects() const override { return 0; }
  std::uint64_t messages() const noexcept { return messages_; }

 private:
  std::uint64_t hash_ = 0xcbf29ce484222325;
  std::uint64_t messages_ = 0;
};

struct LineCounters {
  std::uint64_t datagrams = 0, bytes = 0, too_short = 0, truncated = 0, trailing = 0, oversize = 0,
                kernel_drops = 0;
  int rcvbuf = 0;  // what the kernel gave for SO_RCVBUF
};

struct MissingRange {
  std::uint64_t first;
  std::uint64_t last;  // inclusive
};

struct ReceiverReport {
  std::string error;   // empty, or the call that failed and errno
  bool ended = false;  // the end of the session was reached
  std::array<LineCounters, 2> lines{};
  ArbiterCounters arbiter;
  std::uint64_t next_seq = 0;
  std::uint64_t full_waits = 0, high_water = 0;
  std::uint64_t messages = 0, rejects = 0, hash = 0, live = 0;
  std::uint64_t replies_sent = 0, reply_errors = 0;
  std::vector<MissingRange> missing;  // one entry per declared gap, in order
};

ReceiverReport run_receiver(const ReceiverConfig& config, Consumer& consumer,
                            std::stop_token stop);  // counters of 12.6

}  // namespace irr
