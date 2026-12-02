#include "irr/receiver.hpp"

#include "irr/mold.hpp"
#include "irr/queue.hpp"

#include <algorithm>
#include <arpa/inet.h>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <thread>
#include <unistd.h>
#include <utility>

namespace irr {
namespace {

constexpr std::size_t max_datagram = 1472;
constexpr std::size_t receive_buffer_size = 2048;
constexpr int socket_buffer_size = 8 * 1024 * 1024;
constexpr int poll_timeout_ms = 10;  // the receiver tick
constexpr int datagrams_per_turn = 64;
constexpr int datagrams_after_end = 4096;

std::uint64_t now_ns() noexcept {
  return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                                        std::chrono::steady_clock::now().time_since_epoch())
                                        .count());
}

std::string errno_text(const char* call) {
  const int code = errno;
  return std::string(call) + ": errno " + std::to_string(code) + " (" + std::strerror(code) + ")";
}

// ---- sockets (12.1) ----

class Socket {
 public:
  Socket() = default;
  ~Socket() {
    if (fd_ >= 0) {
      ::close(fd_);
    }
  }
  Socket(const Socket&) = delete;
  Socket& operator=(const Socket&) = delete;
  bool open() noexcept {
    fd_ = ::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    return fd_ >= 0;
  }
  int fd() const noexcept { return fd_; }

 private:
  int fd_ = -1;
};

bool make_address(const std::string& text, std::uint16_t port, sockaddr_in& out) noexcept {
  out = {};
  out.sin_family = AF_INET;
  out.sin_port = htons(port);
  return ::inet_pton(AF_INET, text.c_str(), &out.sin_addr) == 1;
}

bool call_bind(int fd, const sockaddr_in& address) noexcept {
  return ::bind(fd, reinterpret_cast<const sockaddr*>(&address), sizeof address) == 0;
}

template <class T>
bool set_option(int fd, int level, int name, const T& value) noexcept {
  return ::setsockopt(fd, level, name, &value, sizeof value) == 0;
}

// An empty string, or what failed.
std::string open_line(const ReceiverConfig& config, const std::string& group, Socket& socket,
                      int& rcvbuf) {
  sockaddr_in group_address{};
  sockaddr_in if_address{};
  if (!make_address(group, config.port, group_address) ||
      !IN_MULTICAST(ntohl(group_address.sin_addr.s_addr))) {
    return "not a multicast group: " + group;
  }
  // With the wildcard address the kernel would choose the default interface.
  if (!make_address(config.if_addr, 0, if_address) || if_address.sin_addr.s_addr == INADDR_ANY) {
    return "not an interface address: " + config.if_addr;
  }
  if (!socket.open()) {
    return errno_text("socket");
  }
  const int on = 1;
  const int off = 0;
  if (!set_option(socket.fd(), SOL_SOCKET, SO_REUSEADDR, on)) {
    return errno_text("setsockopt SO_REUSEADDR");
  }
  if (!set_option(socket.fd(), SOL_SOCKET, SO_RCVBUF, socket_buffer_size)) {
    return errno_text("setsockopt SO_RCVBUF");
  }
  socklen_t length = sizeof rcvbuf;
  if (::getsockopt(socket.fd(), SOL_SOCKET, SO_RCVBUF, &rcvbuf, &length) != 0) {
    return errno_text("getsockopt SO_RCVBUF");
  }
  if (!set_option(socket.fd(), SOL_SOCKET, SO_RXQ_OVFL, on)) {
    return errno_text("setsockopt SO_RXQ_OVFL");
  }
  if (!set_option(socket.fd(), IPPROTO_IP, IP_MULTICAST_ALL, off)) {
    return errno_text("setsockopt IP_MULTICAST_ALL");
  }
  if (!call_bind(socket.fd(), group_address)) {
    return errno_text("bind to the group");
  }
  ip_mreqn membership{};
  membership.imr_multiaddr = group_address.sin_addr;
  membership.imr_address = if_address.sin_addr;
  if (!set_option(socket.fd(), IPPROTO_IP, IP_ADD_MEMBERSHIP, membership)) {
    return errno_text("setsockopt IP_ADD_MEMBERSHIP");
  }
  return {};
}

std::string open_reply(const ReceiverConfig& config, Socket& socket) {
  sockaddr_in local{};
  sockaddr_in remote{};
  if (!make_address(config.if_addr, 0, local)) {
    return "not an interface address: " + config.if_addr;
  }
  if (!make_address(config.reply_addr, config.reply_port, remote)) {
    return "not a reply address: " + config.reply_addr;
  }
  if (!socket.open()) {
    return errno_text("socket");
  }
  if (!call_bind(socket.fd(), local)) {
    return errno_text("bind the reply socket");
  }
  if (::connect(socket.fd(), reinterpret_cast<const sockaddr*>(&remote), sizeof remote) != 0) {
    return errno_text("connect the reply socket");
  }
  return {};
}

// ---- from the reader to the book ----

struct Batch {
  enum class Kind : std::uint8_t { Run, Gap, End };
  Kind kind = Kind::Run;
  std::uint64_t first_seq = 0;  // for the end: the next sequence number
  std::uint64_t count = 0;      // messages in the run or in the gap
  std::uint64_t recv_ns = 0;    // return of the receive call that made this deliverable, or the tick
  std::size_t length = 0;
  std::array<std::byte, max_datagram> bytes{};
};

// ---- book side (12.3, 13) ----

class BookSide {
 public:
  BookSide(Consumer& consumer, int reply_fd, std::uint32_t spin_us, ReceiverReport& report)
      : consumer_(consumer), reply_fd_(reply_fd), spin_us_(spin_us), report_(report) {}

  // False after the end of the session.
  bool handle(const Batch& batch) {
    switch (batch.kind) {
      case Batch::Kind::Run:
        apply_run(batch);
        reply(0, static_cast<std::uint16_t>(batch.count), batch.first_seq + batch.count - 1,
              batch.recv_ns);
        return true;
      case Batch::Kind::Gap:
        gap_seen_ = true;
        report_.missing.push_back({batch.first_seq, batch.first_seq + batch.count - 1});
        return true;
      case Batch::Kind::End:
        break;
    }
    reply(flag_end, 0, batch.first_seq - 1, batch.recv_ns);
    return false;
  }

 private:
  static constexpr std::uint8_t flag_gap = 1, flag_end = 2, flag_reject = 4;

  // The decoder has checked the block lengths.
  void apply_run(const Batch& batch) {
    auto rest = std::span<const std::byte>(batch.bytes).first(batch.length);
    for (std::uint64_t i = 0; i < batch.count; ++i) {
      const auto length = std::to_integer<std::size_t>(rest[0]) * 256U + std::to_integer<std::size_t>(rest[1]);
      consumer_.on_message(batch.first_seq + i, rest.subspan(2, length));
      rest = rest.subspan(2 + length);
      ++report_.messages;
    }
  }

  void reply(std::uint8_t flags, std::uint16_t count, std::uint64_t last_seq, std::uint64_t recv_ns) {
    flags |= gap_seen_ ? flag_gap : std::uint8_t{0};
    flags |= consumer_.rejects() > 0 ? flag_reject : std::uint8_t{0};
    if (spin_us_ > 0) {
      const std::uint64_t until = now_ns() + std::uint64_t{spin_us_} * 1000;
      while (now_ns() < until) {
      }
    }
    std::array<std::byte, 40> out{std::byte{'I'}, std::byte{'R'}, std::byte{'R'}, std::byte{'1'},
                                  std::byte{1}, std::byte{flags}};
    store_be(std::span(out).subspan(6, 2), count);
    store_be(std::span(out).subspan(8, 8), last_seq);
    store_be(std::span(out).subspan(16, 8), consumer_.reply_hash());
    store_be(std::span(out).subspan(24, 8), consumer_.reply_live());
    store_be(std::span(out).subspan(32, 8), now_ns() - recv_ns);
    // The socket does not block: a reply that cannot leave is counted, never waited for.
    if (::send(reply_fd_, out.data(), out.size(), MSG_NOSIGNAL) == static_cast<ssize_t>(out.size())) {
      ++report_.replies_sent;
    } else {
      ++report_.reply_errors;
    }
  }

  static void store_be(std::span<std::byte> out, std::uint64_t value) noexcept {
    for (std::size_t i = out.size(); i-- > 0; value >>= 8U) {
      out[i] = static_cast<std::byte>(value & 0xffU);
    }
  }

  Consumer& consumer_;
  int reply_fd_;
  std::uint32_t spin_us_;
  ReceiverReport& report_;
  bool gap_seen_ = false;
};

// ---- reader (12.2) ----

// Copies what the arbiter hands on into batches. `recv_ns` is set before every call into it.
class BatchSink final : public RunSink {
 public:
  explicit BatchSink(std::function<void(Batch&&)> emit) : emit_(std::move(emit)) {}

  void on_run(const Run& run) override {
    Batch batch{Batch::Kind::Run, run.first_seq, run.count, recv_ns, run.blocks.size()};
    std::ranges::copy(run.blocks, batch.bytes.begin());
    emit_(std::move(batch));
  }
  void on_gap(std::uint64_t first, std::uint64_t last) override {
    emit_(Batch{Batch::Kind::Gap, first, last - first + 1, recv_ns, 0});
  }
  void on_end(std::uint64_t next_seq) override {
    emit_(Batch{Batch::Kind::End, next_seq, 0, recv_ns, 0});
  }

  std::uint64_t recv_ns = 0;

 private:
  std::function<void(Batch&&)> emit_;
};

class Reader {
 public:
  Reader(const std::array<int, 2>& fds, Arbiter& arbiter, BatchSink& sink, ReceiverReport& report)
      : fds_(fds), arbiter_(arbiter), sink_(sink), report_(report) {}

  // Returns when the arbiter has ended, a stop was requested, or a socket failed for good.
  void run(const std::stop_token& stop) {
    while (!arbiter_.ended() && !stop.stop_requested()) {
      std::array<pollfd, 2> polled{{{fds_[0], POLLIN, 0}, {fds_[1], POLLIN, 0}}};
      if (::poll(polled.data(), polled.size(), poll_timeout_ms) < 0 && errno != EINTR) {
        report_.error = errno_text("poll");
        return;
      }
      for (unsigned line = 0; line < polled.size(); ++line) {
        if (polled[line].revents != 0 && !drain_line(line, datagrams_per_turn)) {
          return;
        }
      }
      // A reader that is behind (a full queue, a turn that hit its cap) must not time a gap out while
      // the datagram that fills it may be waiting in a socket: tick only when both are empty.
      if (sockets_empty()) {
        sink_.recv_ns = now_ns();
        arbiter_.on_tick(sink_.recv_ns);
      }
    }
    // One line may reach the end while the other still holds datagrams sent before it. They cannot
    // change the result any more, but they belong in the counters.
    for (unsigned line = 0; arbiter_.ended() && line < fds_.size(); ++line) {
      drain_line(line, datagrams_after_end);
    }
  }

 private:
  // No datagram is waiting in either socket. An interrupted poll counts as "not known to be empty".
  bool sockets_empty() const {
    std::array<pollfd, 2> waiting{{{fds_[0], POLLIN, 0}, {fds_[1], POLLIN, 0}}};
    return ::poll(waiting.data(), waiting.size(), 0) == 0;
  }

  // At most `limit`, so that one line cannot starve the other. False on a socket error.
  bool drain_line(unsigned line, int limit) {
    for (int i = 0; i < limit; ++i) {
      iovec vector{buffer_.data(), buffer_.size()};
      alignas(cmsghdr) std::array<std::byte, CMSG_SPACE(sizeof(std::uint32_t))> control{};
      msghdr header{};
      header.msg_iov = &vector;
      header.msg_iovlen = 1;
      header.msg_control = control.data();
      header.msg_controllen = control.size();
      // With MSG_TRUNC the result is the size on the wire, even beyond the buffer.
      const ssize_t received = ::recvmsg(fds_[line], &header, MSG_TRUNC);
      const std::uint64_t time = now_ns();
      if (received < 0) {
        if (errno == EINTR) {
          continue;
        }
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
          return true;
        }
        report_.error = errno_text("recvmsg");
        return false;
      }
      count_kernel_drops(line, header);
      on_datagram(line, time, static_cast<std::size_t>(received));
    }
    return true;
  }

  void on_datagram(unsigned line, std::uint64_t time, std::size_t size) {
    LineCounters& counters = report_.lines[line];
    ++counters.datagrams;
    counters.bytes += size;
    if (size > max_datagram) {
      ++counters.oversize;
      return;
    }
    mold::PacketView packet{};
    switch (mold::decode(std::span<const std::byte>(buffer_).first(size), packet)) {
      case mold::DecodeStatus::Ok:
        sink_.recv_ns = time;
        arbiter_.on_packet(line, time, packet);
        break;
      case mold::DecodeStatus::TooShort:
        ++counters.too_short;
        break;
      case mold::DecodeStatus::Truncated:
        ++counters.truncated;
        break;
      case mold::DecodeStatus::Trailing:
        ++counters.trailing;
        break;
    }
  }

  // The kernel's count is per socket, cumulative and 32 bits wide; it may wrap.
  void count_kernel_drops(unsigned line, msghdr& header) {
    for (cmsghdr* item = CMSG_FIRSTHDR(&header); item != nullptr; item = CMSG_NXTHDR(&header, item)) {
      if (item->cmsg_level == SOL_SOCKET && item->cmsg_type == SO_RXQ_OVFL) {
        std::uint32_t total = 0;
        std::memcpy(&total, CMSG_DATA(item), sizeof total);
        report_.lines[line].kernel_drops += static_cast<std::uint32_t>(total - last_drops_[line]);
        last_drops_[line] = total;
      }
    }
  }

  std::array<int, 2> fds_;
  Arbiter& arbiter_;
  BatchSink& sink_;
  ReceiverReport& report_;
  std::array<std::uint32_t, 2> last_drops_{};
  std::array<std::byte, receive_buffer_size> buffer_{};
};

struct CloseOnExit {
  BoundedQueue<Batch>& queue;
  ~CloseOnExit() { queue.close(); }
};

}  // namespace

void CountingConsumer::on_message(std::uint64_t, std::span<const std::byte> msg) {
  const auto feed = [this](std::uint64_t byte) { hash_ = (hash_ ^ byte) * 0x100000001b3; };
  feed(msg.size() >> 8U & 0xffU);
  feed(msg.size() & 0xffU);
  for (const std::byte b : msg) {
    feed(std::to_integer<std::uint64_t>(b));
  }
  ++messages_;
}

ReceiverReport run_receiver(const ReceiverConfig& config, Consumer& consumer,
                            std::stop_token stop) {
  ReceiverReport report;
  std::array<Socket, 2> lines;
  Socket reply;
  report.error = open_line(config, config.group_a, lines[0], report.lines[0].rcvbuf);
  if (report.error.empty()) {
    report.error = open_line(config, config.group_b, lines[1], report.lines[1].rcvbuf);
  }
  if (report.error.empty()) {
    report.error = open_reply(config, reply);
  }
  if (!report.error.empty()) {
    return report;
  }

  // The reader writes error and lines; the book side writes messages, missing and the reply counts.
  // Everything else is filled in here after both have joined.
  BookSide book(consumer, reply.fd(), config.spin_us, report);
  BoundedQueue<Batch> queue(config.two_threads ? config.queue_capacity : 1);
  BatchSink sink([&](Batch&& batch) {
    if (config.two_threads) {
      queue.push(std::move(batch));
    } else {
      book.handle(batch);
    }
  });
  Arbiter arbiter(config.arbiter, sink);
  Reader reader({lines[0].fd(), lines[1].fd()}, arbiter, sink, report);
  const auto started = [&config](std::string_view role) {
    if (config.on_thread_start) {
      config.on_thread_start(role);
    }
  };
  {
    std::jthread book_thread;
    // Declared after the book thread, so it also wakes that thread if the reader cannot be started.
    const CloseOnExit close_if_not_started{queue};
    if (config.two_threads) {
      book_thread = std::jthread([&] {
        started("book");
        for (auto batch = queue.pop(); batch && book.handle(*batch); batch = queue.pop()) {
        }
      });
    }
    std::jthread([&] {
      const CloseOnExit close_after_last_batch{queue};
      started("reader");
      reader.run(stop);
    }).join();
  }

  report.ended = arbiter.ended();
  report.arbiter = arbiter.counters();
  report.next_seq = arbiter.next_seq();
  report.full_waits = queue.full_waits();
  report.high_water = queue.high_water();
  report.rejects = consumer.rejects();
  report.hash = consumer.reply_hash();
  report.live = consumer.reply_live();
  return report;
}

}  // namespace irr
