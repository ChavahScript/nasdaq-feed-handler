// T2.41 to T2.54: the receiver over real sockets (SPEC 12 and 13), Linux only.
//
// Each test has two multicast groups and a data port of its own on the loopback interface, so that
// tests and test programs can run in parallel, and listens for replies on a port of its own. Datagrams leave with TTL 0
// and IP_MULTICAST_LOOP: the kernel delivers them on this machine and sends nothing on a wire.
// The consumer is the test's own: it records what it is given, and its hash and live count follow
// rules of this file, so every reply field can be predicted without the receiver.
#include <gtest/gtest.h>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <future>
#include <mutex>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "irr/receiver.hpp"
#include "support/bytes.hpp"

namespace irrtest {
namespace {

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

constexpr std::string_view kSession = "IRRTEST001";
constexpr unsigned kA = 0;
constexpr unsigned kB = 1;
constexpr std::uint8_t kFlagGap = 1, kFlagEnd = 2, kFlagReject = 4;

// ---- datagrams of SPEC 9.1 ----

// A message of the test: a type byte, its sequence number and padding. The receiver does not parse it.
Bytes message(std::uint64_t seq, std::size_t size = 12, char type = 'M') {
  Bytes m = Writer().chr(type).uint(seq, 8).take();
  m.resize(size, std::byte{'p'});
  return m;
}

Bytes data_packet(std::uint64_t first, std::uint16_t count, std::size_t size = 12, char type = 'M') {
  Bytes out = downstream_header(kSession, first, count);
  for (std::uint16_t i = 0; i < count; ++i) append_block(out, message(first + i, size, type));
  return out;
}

Bytes heartbeat(std::uint64_t next) { return downstream_header(kSession, next, 0); }
Bytes end_of_session(std::uint64_t next) { return downstream_header(kSession, next, 0xffff); }

// ---- the reply of SPEC 13 ----

struct Reply {
  std::uint8_t flags = 0;
  std::uint16_t count = 0;
  std::uint64_t last_seq = 0, hash = 0, live = 0, inside_ns = 0;
};

// ---- the consumer ----

// Hash rule of this file: what a reply must carry after a message.
std::uint64_t next_hash(std::uint64_t hash, std::uint64_t seq, View msg) {
  hash = (hash ^ seq) * 0x100000001b3U;
  for (const std::byte b : msg) hash = (hash ^ std::to_integer<std::uint64_t>(b)) * 0x100000001b3U;
  return hash;
}

class Recorder final : public irr::Consumer {
 public:
  // The book thread stops inside message `seq` until release().
  void hold_at(std::uint64_t seq) { hold_at_ = seq; }

  void on_message(std::uint64_t seq, View msg) override {
    if (seq == hold_at_) {
      std::unique_lock lock(mutex_);
      held_ = true;
      changed_.notify_all();
      changed_.wait(lock, [this] { return released_; });
    }
    seqs_.push_back(seq);
    bytes_.emplace_back(msg.begin(), msg.end());
    hash_ = next_hash(hash_, seq, msg);
    if (!msg.empty() && msg[0] == std::byte{'Z'}) ++rejects_;  // rule of this file: type Z is a reject
  }
  std::uint64_t reply_hash() const override { return hash_; }
  std::uint64_t reply_live() const override { return 1000 + seqs_.size(); }
  std::uint64_t rejects() const override { return rejects_; }

  bool wait_held(std::chrono::milliseconds limit) {
    std::unique_lock lock(mutex_);
    return changed_.wait_for(lock, limit, [this] { return held_; });
  }
  void release() {
    const std::scoped_lock lock(mutex_);
    released_ = true;
    changed_.notify_all();
  }

  // Read only after the receiver has returned.
  const std::vector<std::uint64_t>& seqs() const { return seqs_; }
  const std::vector<Bytes>& bytes() const { return bytes_; }

 private:
  std::uint64_t hold_at_ = 0;
  std::mutex mutex_;
  std::condition_variable changed_;
  bool held_ = false;
  bool released_ = false;
  std::vector<std::uint64_t> seqs_;
  std::vector<Bytes> bytes_;
  std::uint64_t hash_ = 0;
  std::uint64_t rejects_ = 0;
};

// What the consumer must hold after messages first to last, each of the default size.
std::uint64_t hash_of(const std::vector<std::uint64_t>& seqs, std::size_t size = 12) {
  std::uint64_t hash = 0;
  for (const std::uint64_t s : seqs) hash = next_hash(hash, s, message(s, size));
  return hash;
}
std::vector<std::uint64_t> range(std::uint64_t first, std::uint64_t last) {
  std::vector<std::uint64_t> out;
  for (std::uint64_t s = first; s <= last; ++s) out.push_back(s);
  return out;
}

// ---- sockets ----

// Open file descriptors of this process: the receiver must close every socket it opened.
std::size_t open_fds() {
  std::size_t n = 0;
  for (const auto& entry : std::filesystem::directory_iterator("/proc/self/fd")) {
    static_cast<void>(entry);
    ++n;
  }
  return n;
}

class Fd {
 public:
  explicit Fd(int fd = -1) : fd_(fd) {}
  ~Fd() {
    if (fd_ >= 0) ::close(fd_);
  }
  Fd(const Fd&) = delete;
  Fd& operator=(const Fd&) = delete;
  int get() const { return fd_; }

 private:
  int fd_;
};

sockaddr_in address(const std::string& ip, std::uint16_t port) {
  sockaddr_in a{};
  a.sin_family = AF_INET;
  a.sin_port = htons(port);
  if (::inet_pton(AF_INET, ip.c_str(), &a.sin_addr) != 1) fail_now("bad address " + ip);
  return a;
}

// A UDP port that no socket on 127.0.0.1 holds at the moment.
std::uint16_t free_port() {
  const Fd probe(::socket(AF_INET, SOCK_DGRAM, 0));
  sockaddr_in local = address("127.0.0.1", 0);
  socklen_t length = sizeof local;
  if (::bind(probe.get(), reinterpret_cast<const sockaddr*>(&local), sizeof local) != 0 ||
      ::getsockname(probe.get(), reinterpret_cast<sockaddr*>(&local), &length) != 0) {
    fail_now("no free port");
  }
  return ntohs(local.sin_port);
}

// One receiver on its own groups and port, with a sender socket and a reply socket for the test.
class Rig {
 public:
  explicit Rig(unsigned index) : sender_(::socket(AF_INET, SOCK_DGRAM, 0)), replies_(::socket(AF_INET, SOCK_DGRAM, 0)) {
    config_.if_addr = "127.0.0.1";
    // Groups of this process and this test, and a port the kernel chose: two runs of these tests at
    // the same time on one machine (two builds, two copies of the mutant runner) never hear each other.
    const unsigned tag = static_cast<unsigned>(::getpid()) % 1024U;
    const std::string prefix = "239." + std::to_string(192 + tag / 256) + "." + std::to_string(tag % 256) + ".";
    config_.group_a = prefix + std::to_string(2 * index + 1);
    config_.group_b = prefix + std::to_string(2 * index + 2);
    config_.port = free_port();
    config_.arbiter.gap_timeout_ns = 50'000'000;
    if (sender_.get() < 0 || replies_.get() < 0) fail_now("socket");
    const in_addr loopback = address("127.0.0.1", 0).sin_addr;
    const unsigned char ttl = 0, loop = 1;
    if (::setsockopt(sender_.get(), IPPROTO_IP, IP_MULTICAST_IF, &loopback, sizeof loopback) != 0 ||
        ::setsockopt(sender_.get(), IPPROTO_IP, IP_MULTICAST_TTL, &ttl, sizeof ttl) != 0 ||
        ::setsockopt(sender_.get(), IPPROTO_IP, IP_MULTICAST_LOOP, &loop, sizeof loop) != 0) {
      fail_now("sender options");
    }
    sockaddr_in local = address("127.0.0.1", 0);
    socklen_t length = sizeof local;
    if (::bind(replies_.get(), reinterpret_cast<const sockaddr*>(&local), sizeof local) != 0 ||
        ::getsockname(replies_.get(), reinterpret_cast<sockaddr*>(&local), &length) != 0) {
      fail_now("reply socket");
    }
    config_.reply_addr = "127.0.0.1";
    config_.reply_port = ntohs(local.sin_port);
    group_[kA] = address(config_.group_a, config_.port);
    group_[kB] = address(config_.group_b, config_.port);
  }

  Rig(const Rig&) = delete;
  Rig& operator=(const Rig&) = delete;

  ~Rig() {
    if (consumer_ != nullptr) consumer_->release();
    stop_.request_stop();
    if (thread_.joinable()) thread_.join();
  }

  irr::ReceiverConfig& config() { return config_; }

  // Starts run_receiver on a thread of its own. The reader thread starts only once both lines are
  // joined (SPEC 12.4), so after this returns nothing that is sent can be missed.
  void start(Recorder& consumer) {
    consumer_ = &consumer;
    std::future<void> ready = reading_.get_future();
    config_.on_thread_start = [this](std::string_view role) {
      const std::scoped_lock lock(roles_mutex_);
      roles_.emplace_back(role);
      if (role == "reader") reading_.set_value();
    };
    thread_ = std::thread([this, &consumer] {
      report_ = irr::run_receiver(config_, consumer, stop_.get_token());
      returned_.set_value();
    });
    if (ready.wait_for(5s) != std::future_status::ready) fail_now("the reader thread did not start");
  }

  void send(unsigned line, const Bytes& datagram) {
    const auto sent = ::sendto(sender_.get(), datagram.data(), datagram.size(), 0,
                               reinterpret_cast<const sockaddr*>(&group_[line]), sizeof group_[line]);
    if (sent != static_cast<ssize_t>(datagram.size())) fail_now("sendto");
  }

  // The next reply, or nothing within `limit`.
  std::optional<Reply> reply(std::chrono::milliseconds limit = 3000ms) {
    pollfd p{replies_.get(), POLLIN, 0};
    if (::poll(&p, 1, static_cast<int>(limit.count())) != 1) return std::nullopt;
    std::array<std::byte, 64> buffer{};
    const auto n = ::recv(replies_.get(), buffer.data(), buffer.size(), 0);
    EXPECT_EQ(n, 40) << "a reply has 40 bytes (SPEC 13)";
    if (n != 40) return std::nullopt;
    const View b(buffer.data(), 40);
    EXPECT_EQ(read_uint(b, 0, 4), 0x49525231U) << "magic IRR1";
    EXPECT_EQ(read_uint(b, 4, 1), 1U) << "version";
    return Reply{static_cast<std::uint8_t>(read_uint(b, 5, 1)), static_cast<std::uint16_t>(read_uint(b, 6, 2)),
                 read_uint(b, 8, 8),  read_uint(b, 16, 8), read_uint(b, 24, 8), read_uint(b, 32, 8)};
  }

  // Waits for run_receiver to return by itself.
  irr::ReceiverReport finish(std::chrono::milliseconds limit = 5000ms) {
    if (returned_.get_future().wait_for(limit) != std::future_status::ready) {
      ADD_FAILURE() << "run_receiver did not return within " << limit.count() << " ms";
      if (consumer_ != nullptr) consumer_->release();
      stop_.request_stop();
    }
    thread_.join();
    return report_;
  }

  void request_stop() { stop_.request_stop(); }
  std::vector<std::string> roles() {
    const std::scoped_lock lock(roles_mutex_);
    return roles_;
  }

 private:
  irr::ReceiverConfig config_;
  Fd sender_;
  Fd replies_;
  std::array<sockaddr_in, 2> group_{};
  Recorder* consumer_ = nullptr;
  std::stop_source stop_;
  std::thread thread_;
  std::promise<void> reading_;
  std::promise<void> returned_;
  irr::ReceiverReport report_;
  std::mutex roles_mutex_;
  std::vector<std::string> roles_;  // threads that started, by role
};

void expect_reply(const std::optional<Reply>& r, std::uint8_t flags, std::uint16_t count, std::uint64_t last,
                  std::uint64_t hash, std::uint64_t live) {
  ASSERT_TRUE(r.has_value()) << "no reply for last sequence " << last;
  EXPECT_EQ(r->flags, flags) << "last " << last;
  EXPECT_EQ(r->count, count) << "last " << last;
  EXPECT_EQ(r->last_seq, last);
  EXPECT_EQ(hex16(r->hash), hex16(hash)) << "last " << last;
  EXPECT_EQ(r->live, live) << "last " << last;
  EXPECT_LT(r->inside_ns, 1'000'000'000U) << "last " << last;
}

// ---- tests ----

// SPEC 13: one 40-byte reply per delivered run with the consumer's hash and live count after its last
// message; at the end one more with flag bit 1, count 0 and last sequence next - 1. SPEC 12.6: the report.
TEST(Receiver, T2_41_OneReplyPerRunAndOneAtTheEnd) {
  Recorder rec;
  Rig rig(1);
  const std::size_t fds_before = open_fds();
  rig.start(rec);
  rig.send(kA, data_packet(1, 2));
  expect_reply(rig.reply(), 0, 2, 2, hash_of(range(1, 2)), 1002);
  rig.send(kA, data_packet(3, 3));
  expect_reply(rig.reply(), 0, 3, 5, hash_of(range(1, 5)), 1005);
  rig.send(kA, end_of_session(6));
  expect_reply(rig.reply(), kFlagEnd, 0, 5, hash_of(range(1, 5)), 1005);

  const irr::ReceiverReport report = rig.finish();
  EXPECT_EQ(report.error, "");
  EXPECT_TRUE(report.ended);
  EXPECT_EQ(report.next_seq, 6U);
  EXPECT_EQ(report.messages, 5U);
  EXPECT_EQ(report.arbiter.messages, 5U);
  EXPECT_EQ(report.arbiter.runs, 2U);
  EXPECT_EQ(report.replies_sent, 3U);
  EXPECT_EQ(report.reply_errors, 0U);
  EXPECT_EQ(report.hash, hash_of(range(1, 5)));
  EXPECT_EQ(report.live, 1005U);
  EXPECT_EQ(report.rejects, 0U);
  EXPECT_TRUE(report.missing.empty());
  EXPECT_EQ(report.lines[kA].datagrams, 3U);
  EXPECT_EQ(report.lines[kA].bytes, 20U + 2 * 14 + 20 + 3 * 14 + 20);
  EXPECT_EQ(report.lines[kB].datagrams, 0U);
  EXPECT_GT(report.lines[kA].rcvbuf, 0);
  EXPECT_GT(report.lines[kB].rcvbuf, 0);
  EXPECT_EQ(rec.seqs(), range(1, 5));
  for (std::size_t i = 0; i < rec.bytes().size(); ++i) EXPECT_EQ(rec.bytes()[i], message(i + 1)) << i + 1;
  // No thread before its sockets are ready, and both threads named (SPEC 12.4, 12).
  EXPECT_EQ(rig.roles().size(), 2U);
  EXPECT_EQ(open_fds(), fds_before) << "every socket of the receiver is closed";
}

// SPEC 13: a packet that delivers nothing new gets no reply; a packet that delivers part of itself is
// answered for that part only. Replies leave in sequence order, so a reply for a copy would come first.
TEST(Receiver, T2_42_CopiesGetNoReply) {
  Recorder rec;
  Rig rig(2);
  rig.start(rec);
  rig.send(kA, data_packet(1, 2));
  rig.send(kB, data_packet(1, 2));
  rig.send(kB, data_packet(2, 2));
  rig.send(kA, end_of_session(4));
  expect_reply(rig.reply(), 0, 2, 2, hash_of(range(1, 2)), 1002);
  expect_reply(rig.reply(), 0, 1, 3, hash_of(range(1, 3)), 1003);
  expect_reply(rig.reply(), kFlagEnd, 0, 3, hash_of(range(1, 3)), 1003);
  const irr::ReceiverReport report = rig.finish();
  EXPECT_TRUE(report.ended);
  EXPECT_EQ(report.arbiter.dup, 1U);
  EXPECT_EQ(report.arbiter.partial, 1U);
  EXPECT_EQ(report.replies_sent, 3U);
  EXPECT_EQ(rec.seqs(), range(1, 3));
  EXPECT_EQ(report.lines[kB].datagrams, 2U);
}

// SPEC 10, the reason for two lines: what line A loses, line B repairs, and nothing is missing.
TEST(Receiver, T2_43_TheOtherLineRepairs) {
  Recorder rec;
  Rig rig(3);
  rig.start(rec);
  rig.send(kA, data_packet(1, 1));
  rig.send(kA, data_packet(3, 2));  // line A lost 2
  rig.send(kB, data_packet(2, 1));
  rig.send(kB, end_of_session(5));
  expect_reply(rig.reply(), 0, 1, 1, hash_of({1}), 1001);
  expect_reply(rig.reply(), 0, 1, 2, hash_of(range(1, 2)), 1002);
  expect_reply(rig.reply(), 0, 2, 4, hash_of(range(1, 4)), 1004);
  expect_reply(rig.reply(), kFlagEnd, 0, 4, hash_of(range(1, 4)), 1004);
  const irr::ReceiverReport report = rig.finish();
  EXPECT_TRUE(report.ended);
  EXPECT_EQ(report.arbiter.gaps, 0U);
  EXPECT_TRUE(report.missing.empty());
  EXPECT_EQ(rec.seqs(), range(1, 4));
}

// SPEC 12.3 and 13: a gap sets the sticky flag bit 0 on every later reply, the gap is in the report as a
// range, and a run that a tick made deliverable is answered as well.
TEST(Receiver, T2_44_GapSetsTheStickyFlag) {
  Recorder rec;
  Rig rig(4);
  rig.config().arbiter.gap_timeout_ns = 30'000'000;
  rig.start(rec);
  rig.send(kA, data_packet(1, 1));
  expect_reply(rig.reply(), 0, 1, 1, hash_of({1}), 1001);
  rig.send(kA, data_packet(4, 1));  // 2 and 3 lost on both lines
  expect_reply(rig.reply(), kFlagGap, 1, 4, hash_of({1, 4}), 1002);
  rig.send(kA, data_packet(5, 1));
  expect_reply(rig.reply(), kFlagGap, 1, 5, hash_of({1, 4, 5}), 1003);
  rig.send(kB, end_of_session(6));
  expect_reply(rig.reply(), kFlagGap | kFlagEnd, 0, 5, hash_of({1, 4, 5}), 1003);
  const irr::ReceiverReport report = rig.finish();
  EXPECT_TRUE(report.ended);
  ASSERT_EQ(report.missing.size(), 1U);
  EXPECT_EQ(report.missing[0].first, 2U);
  EXPECT_EQ(report.missing[0].last, 3U);
  EXPECT_EQ(report.arbiter.gaps, 1U);
  EXPECT_EQ(report.arbiter.missing, 2U);
  EXPECT_EQ(report.messages, 3U);
  EXPECT_EQ(rec.seqs(), (std::vector<std::uint64_t>{1, 4, 5}));
}

// SPEC 13: flag bit 2 once the consumer has counted a reject, on that reply and every later one.
TEST(Receiver, T2_45_RejectFlag) {
  Recorder rec;
  Rig rig(5);
  rig.start(rec);
  rig.send(kA, data_packet(1, 1));
  expect_reply(rig.reply(), 0, 1, 1, hash_of({1}), 1001);
  rig.send(kA, data_packet(2, 1, 12, 'Z'));
  const std::uint64_t after_reject = next_hash(hash_of({1}), 2, message(2, 12, 'Z'));
  expect_reply(rig.reply(), kFlagReject, 1, 2, after_reject, 1002);
  rig.send(kA, data_packet(3, 1));
  const std::uint64_t after_three = next_hash(after_reject, 3, message(3));
  expect_reply(rig.reply(), kFlagReject, 1, 3, after_three, 1003);
  rig.send(kA, end_of_session(4));
  expect_reply(rig.reply(), kFlagReject | kFlagEnd, 0, 3, after_three, 1003);
  const irr::ReceiverReport report = rig.finish();
  EXPECT_EQ(report.rejects, 1U);
}

// SPEC 12.1 and 12.6: a datagram of 1,472 bytes is accepted, a larger one is counted `oversize` and
// dropped, also beyond the 2,048-byte buffer; each decode failure is counted on its line; bytes are the
// sizes of the datagrams.
TEST(Receiver, T2_46_SizesAndDecodeFailures) {
  Recorder rec;
  Rig rig(6);
  rig.start(rec);
  const Bytes largest = data_packet(1, 1, 1450);  // 20 + 2 + 1,450
  ASSERT_EQ(largest.size(), 1472U);
  const Bytes too_large = data_packet(2, 1, 1451);
  ASSERT_EQ(too_large.size(), 1473U);
  const Bytes far_too_large = data_packet(2, 1, 2978);
  ASSERT_EQ(far_too_large.size(), 3000U);
  rig.send(kA, largest);
  expect_reply(rig.reply(), 0, 1, 1, hash_of({1}, 1450), 1001);
  rig.send(kA, too_large);
  rig.send(kA, far_too_large);
  Bytes short_one = heartbeat(2);
  short_one.pop_back();
  Bytes truncated = downstream_header(kSession, 2, 1);
  append_block(truncated, message(2));
  truncated.pop_back();
  Bytes trailing = heartbeat(2);
  trailing.push_back(std::byte{0});
  rig.send(kB, short_one);
  rig.send(kB, truncated);
  rig.send(kB, trailing);
  rig.send(kB, Bytes{});  // an empty datagram is too short, not an error of the socket
  rig.send(kA, data_packet(2, 1));
  const std::uint64_t after_two = next_hash(hash_of({1}, 1450), 2, message(2));
  expect_reply(rig.reply(), 0, 1, 2, after_two, 1002);
  rig.send(kA, end_of_session(3));
  expect_reply(rig.reply(), kFlagEnd, 0, 2, after_two, 1002);

  const irr::ReceiverReport report = rig.finish();
  const irr::LineCounters& a = report.lines[kA];
  const irr::LineCounters& b = report.lines[kB];
  EXPECT_EQ(a.datagrams, 5U);
  EXPECT_EQ(a.bytes, 1472U + 1473U + 3000U + 34U + 20U);
  EXPECT_EQ(a.oversize, 2U);
  EXPECT_EQ(a.too_short + a.truncated + a.trailing, 0U);
  EXPECT_EQ(b.datagrams, 4U);
  EXPECT_EQ(b.bytes, 19U + 33U + 21U);
  EXPECT_EQ(b.too_short, 2U);
  EXPECT_EQ(b.truncated, 1U);
  EXPECT_EQ(b.trailing, 1U);
  EXPECT_EQ(b.oversize, 0U);
  EXPECT_EQ(report.arbiter.messages, 2U);
  EXPECT_EQ(rec.bytes().front(), message(1, 1450));
}

// SPEC 11 and 12.6: with the book thread held and a queue of one batch, the reader waits and the socket
// overflows. Every datagram is then either received or counted as a kernel drop (the drops are reported
// with the next datagram that arrives), what was dropped is reported missing, and the session still ends.
TEST(Receiver, T2_47_KernelDropsAreCountedAndReportedMissing) {
  constexpr std::uint64_t kFlood = 20'000;  // 1,022-byte datagrams: more than any SO_RCVBUF of 8 MiB, doubled, holds
  Recorder rec;
  rec.hold_at(1);
  Rig rig(7);
  rig.config().queue_capacity = 1;
  rig.config().arbiter.gap_timeout_ns = 20'000'000;
  rig.start(rec);
  rig.send(kA, data_packet(1, 1, 1000));
  ASSERT_TRUE(rec.wait_held(5s));
  for (std::uint64_t s = 2; s <= kFlood; ++s) rig.send(kA, data_packet(s, 1, 1000));
  rec.release();
  // The end of session goes out once the reader has had time to empty the socket, so that it is not dropped.
  std::this_thread::sleep_for(300ms);
  // Every datagram after the overflow carries the kernel's running total; it must be counted once.
  for (int i = 0; i < 5; ++i) rig.send(kA, heartbeat(kFlood + 1));
  rig.send(kA, end_of_session(kFlood + 1));

  const irr::ReceiverReport report = rig.finish();
  const irr::LineCounters& a = report.lines[kA];
  EXPECT_TRUE(report.ended);
  EXPECT_EQ(report.next_seq, kFlood + 1);
  EXPECT_GT(a.kernel_drops, 0U) << "the test needs an overflow";
  EXPECT_EQ(a.datagrams + a.kernel_drops, kFlood + 6) << "received and dropped add up to what was sent";
  EXPECT_EQ(report.arbiter.messages + report.arbiter.missing, kFlood);
  EXPECT_EQ(report.arbiter.missing, a.kernel_drops) << "one message per datagram, one line: missing = dropped";
  EXPECT_EQ(report.arbiter.late, 0U);
  EXPECT_EQ(report.high_water, 1U);
  EXPECT_GE(report.full_waits, 1U);
  std::uint64_t in_ranges = 0;
  for (const irr::MissingRange& m : report.missing) in_ranges += m.last - m.first + 1;
  EXPECT_EQ(in_ranges, report.arbiter.missing);
  EXPECT_EQ(rec.seqs().size(), report.arbiter.messages);
}

// SPEC 12.4: after the end the reader receives what is still in both sockets, for the counters only.
// The reader is kept waiting on a full queue while both lines fill: line A with the end and 100
// datagrams behind it (more than the turn that reads the end can take), line B with 10. All of them
// are counted, on their line and as `after_end`.
TEST(Receiver, T2_48_DatagramsAfterTheEndAreCounted) {
  Recorder rec;
  rec.hold_at(1);
  Rig rig(8);
  rig.config().queue_capacity = 1;
  rig.start(rec);
  rig.send(kA, data_packet(1, 1));
  rig.send(kA, data_packet(2, 1));
  rig.send(kA, data_packet(3, 1));
  ASSERT_TRUE(rec.wait_held(5s));
  rig.send(kA, end_of_session(4));
  for (int i = 0; i < 100; ++i) rig.send(kA, data_packet(1, 3));
  for (int i = 0; i < 10; ++i) rig.send(kB, data_packet(1, 3));
  std::this_thread::sleep_for(50ms);
  rec.release();
  const irr::ReceiverReport report = rig.finish();
  EXPECT_TRUE(report.ended);
  EXPECT_EQ(report.lines[kA].datagrams, 104U);
  EXPECT_EQ(report.lines[kB].datagrams, 10U);
  EXPECT_EQ(report.arbiter.after_end, 110U);
  EXPECT_EQ(report.messages, 3U);
}

// SPEC 12: `--threads 1` calls the consumer from the reader; the replies are the same and the queue is
// never used.
TEST(Receiver, T2_49_OneThread) {
  Recorder rec;
  Rig rig(9);
  rig.config().two_threads = false;
  rig.start(rec);
  rig.send(kA, data_packet(1, 2));
  expect_reply(rig.reply(), 0, 2, 2, hash_of(range(1, 2)), 1002);
  rig.send(kB, data_packet(3, 1));
  expect_reply(rig.reply(), 0, 1, 3, hash_of(range(1, 3)), 1003);
  rig.send(kA, end_of_session(4));
  expect_reply(rig.reply(), kFlagEnd, 0, 3, hash_of(range(1, 3)), 1003);
  const irr::ReceiverReport report = rig.finish();
  EXPECT_TRUE(report.ended);
  EXPECT_EQ(report.high_water, 0U);
  EXPECT_EQ(report.full_waits, 0U);
  EXPECT_EQ(rig.roles(), (std::vector<std::string>{"reader"}));
}

// SPEC 12.4: a stop request ends the receiver within a second, without the end of the session.
TEST(Receiver, T2_50_StopRequest) {
  Recorder rec;
  Rig rig(10);
  rig.start(rec);
  rig.send(kA, data_packet(1, 1));
  expect_reply(rig.reply(), 0, 1, 1, hash_of({1}), 1001);
  const auto from = Clock::now();
  rig.request_stop();
  const irr::ReceiverReport report = rig.finish(1000ms);
  EXPECT_LT(Clock::now() - from, 1s);
  EXPECT_FALSE(report.ended);
  EXPECT_EQ(report.error, "");
  EXPECT_EQ(report.next_seq, 2U);
  EXPECT_EQ(report.messages, 1U);
  EXPECT_FALSE(rig.reply(100ms).has_value()) << "no end reply without the end of the session";
}

// SPEC 12.7 and 12.4: an address that cannot be used is reported with the call that failed, and no thread
// is started.
TEST(Receiver, T2_51_SetupErrors) {
  struct Case {
    std::string what, group_a, if_addr, reply_addr, expect;
  };
  const std::vector<Case> cases{
      {"group is unicast", "10.77.0.9", "127.0.0.1", "127.0.0.1", "not a multicast group"},
      {"wildcard interface", "239.192.78.31", "0.0.0.0", "127.0.0.1", "not an interface address"},
      {"no interface has the address", "239.192.78.31", "192.0.2.1", "127.0.0.1", "IP_ADD_MEMBERSHIP"},
      {"reply address", "239.192.78.31", "127.0.0.1", "not-an-address", "not a reply address"},
  };
  for (const Case& c : cases) {
    SCOPED_TRACE(c.what);
    irr::ReceiverConfig config;
    config.if_addr = c.if_addr;
    config.group_a = c.group_a;
    config.group_b = "239.192.78.32";
    config.port = 30815;
    config.reply_addr = c.reply_addr;
    bool started = false;
    config.on_thread_start = [&started](std::string_view) { started = true; };
    Recorder rec;
    std::stop_source stop;
    const std::size_t fds_before = open_fds();
    const irr::ReceiverReport report = irr::run_receiver(config, rec, stop.get_token());
    EXPECT_EQ(open_fds(), fds_before) << "sockets opened before the failure are closed";
    EXPECT_NE(report.error.find(c.expect), std::string::npos) << report.error;
    EXPECT_FALSE(started);
    EXPECT_FALSE(report.ended);
  }
}

// SPEC 13: with --spin-us the reply's inside time includes the busy wait.
TEST(Receiver, T2_52_SpinIsInsideTheReplyTime) {
  Recorder rec;
  Rig rig(11);
  rig.config().spin_us = 3000;
  rig.start(rec);
  rig.send(kA, data_packet(1, 1));
  const std::optional<Reply> r = rig.reply();
  ASSERT_TRUE(r.has_value());
  EXPECT_GE(r->inside_ns, 3'000'000U);
  rig.send(kA, end_of_session(2));
  ASSERT_TRUE(rig.reply().has_value());
  EXPECT_TRUE(rig.finish().ended);
}

// SPEC 12.2: a gap is declared by time only once the reader has read what the sockets hold. Here the book
// thread is held for longer than the gap timeout while the reader waits on a full queue with the gap 4..4
// open; packet 4 is already in the socket, behind 100 heartbeats (more than one turn reads). It reached
// the receiver in time, so nothing may be declared missing. Once on each line.
TEST(Receiver, T2_53_NoGapWhileTheRepairIsInTheSocket) {
  for (const unsigned line : {kB, kA}) {
    SCOPED_TRACE(line == kA ? "line A" : "line B");
    Recorder rec;
    rec.hold_at(1);
    Rig rig(line == kB ? 12 : 14);
    rig.config().queue_capacity = 1;
    rig.config().arbiter.gap_timeout_ns = 100'000'000;
    rig.start(rec);
    // Run 1 is held in the book, run 2 waits in the queue, 5 opens the gap 4..4, run 3 makes the reader wait.
    for (const std::uint64_t s : {1U, 2U, 5U, 3U}) rig.send(line, data_packet(s, 1));
    for (int i = 0; i < 100; ++i) rig.send(line, heartbeat(4));
    rig.send(line, data_packet(4, 1));
    ASSERT_TRUE(rec.wait_held(5s));
    std::this_thread::sleep_for(300ms);
    rec.release();
    for (std::uint64_t s = 1; s <= 5; ++s) expect_reply(rig.reply(), 0, 1, s, hash_of(range(1, s)), 1000 + s);
    rig.send(line, end_of_session(6));
    expect_reply(rig.reply(), kFlagEnd, 0, 5, hash_of(range(1, 5)), 1005);
    const irr::ReceiverReport report = rig.finish();
    EXPECT_TRUE(report.ended);
    EXPECT_EQ(report.arbiter.gaps, 0U);
    EXPECT_EQ(report.arbiter.late, 0U);
    EXPECT_TRUE(report.missing.empty());
    EXPECT_EQ(report.arbiter.heartbeats, 100U);
    EXPECT_EQ(rec.seqs(), range(1, 5));
  }
}

// SPEC 12.7: a reply that cannot be sent is counted and the book goes on. Nobody listens on the reply
// port, so the kernel answers each reply with "port unreachable" and the next send on the connected
// socket fails (ECONNREFUSED); the session still runs to its end.
TEST(Receiver, T2_54_RepliesNobodyReceivesDoNotStopTheBook) {
  Recorder rec;
  Rig rig(13);
  {
    const Fd closed(::socket(AF_INET, SOCK_DGRAM, 0));
    sockaddr_in local = address("127.0.0.1", 0);
    socklen_t length = sizeof local;
    ASSERT_EQ(::bind(closed.get(), reinterpret_cast<const sockaddr*>(&local), sizeof local), 0);
    ASSERT_EQ(::getsockname(closed.get(), reinterpret_cast<sockaddr*>(&local), &length), 0);
    rig.config().reply_port = ntohs(local.sin_port);
  }  // closed: the port has no socket any more
  rig.start(rec);
  for (std::uint64_t s = 1; s <= 10; ++s) {
    rig.send(kA, data_packet(s, 1));
    std::this_thread::sleep_for(2ms);
  }
  rig.send(kA, end_of_session(11));
  const irr::ReceiverReport report = rig.finish();
  EXPECT_TRUE(report.ended);
  EXPECT_EQ(report.messages, 10U);
  EXPECT_EQ(report.replies_sent + report.reply_errors, 11U) << "10 runs and the end";
  EXPECT_GE(report.reply_errors, 1U);
  EXPECT_EQ(rec.seqs(), range(1, 10));
}

}  // namespace
}  // namespace irrtest
