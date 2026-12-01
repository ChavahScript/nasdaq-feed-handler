// Bare echo (SPEC 13 and 15): the same two sockets as the receiver, but no arbiter, no queue and
// no book. Answers each data packet on line A and ends at the first end-of-session packet.
// It is the baseline the receiver is compared with, so it shares no receiver code.

#include <arpa/inet.h>
#include <array>
#include <cerrno>
#include <charconv>
#include <cinttypes>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <netinet/in.h>
#include <poll.h>
#include <span>
#include <string>
#include <string_view>
#include <sys/socket.h>
#include <system_error>

#include "irr/mold.hpp"

namespace {

constexpr int exit_error = 1;
constexpr std::size_t max_datagram = 1472;
constexpr std::uint8_t flag_end = 2, flag_echo = 8;

struct Options {
  std::string if_addr = "10.77.0.1", group_a = "239.192.77.1", group_b = "239.192.77.2",
              reply_addr = "10.77.0.2";
  std::uint16_t port = 30777, reply_port = 30778;
};

int usage() {
  std::fputs(
      "usage: irr_echo [--if ADDR] [--group-a ADDR] [--group-b ADDR] [--port N]\n"
      "                [--reply ADDR:PORT]\n",
      stderr);
  return exit_error;
}

bool parse_port(std::string_view text, std::uint16_t& out) {
  const char* const end = text.data() + text.size();
  const auto result = std::from_chars(text.data(), end, out);
  return result.ec == std::errc{} && result.ptr == end && out > 0;
}

bool parse_option(std::string_view name, std::string_view value, Options& out) {
  if (name == "--if") {
    out.if_addr = value;
  } else if (name == "--group-a") {
    out.group_a = value;
  } else if (name == "--group-b") {
    out.group_b = value;
  } else if (name == "--port") {
    return parse_port(value, out.port);
  } else if (name == "--reply") {
    const auto colon = value.find(':');
    if (colon == std::string_view::npos) {
      return false;
    }
    out.reply_addr = value.substr(0, colon);
    return parse_port(value.substr(colon + 1), out.reply_port);
  } else {
    return false;
  }
  return true;
}

// Prints which call failed.
bool succeeded(int result, const char* call) {
  if (result < 0) {
    std::fprintf(stderr, "irr_echo: %s: errno %d (%s)\n", call, errno, std::strerror(errno));
  }
  return result >= 0;
}

bool make_address(const std::string& text, std::uint16_t port, sockaddr_in& out) {
  out = {};
  out.sin_family = AF_INET;
  out.sin_port = htons(port);
  if (::inet_pton(AF_INET, text.c_str(), &out.sin_addr) != 1) {
    std::fprintf(stderr, "irr_echo: not an address: %s\n", text.c_str());
    return false;
  }
  return true;
}

int open_socket() { return ::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0); }

// The options of SPEC 12.1.
int open_line(const Options& options, const std::string& group) {
  sockaddr_in address{};
  sockaddr_in interface{};
  if (!make_address(group, options.port, address) || !make_address(options.if_addr, 0, interface)) {
    return -1;
  }
  const int fd = open_socket();
  const int on = 1;
  const int off = 0;
  const int rcvbuf = 8 * 1024 * 1024;
  const ip_mreqn membership{address.sin_addr, interface.sin_addr, 0};
  const bool ok =
      succeeded(fd, "socket") &&
      succeeded(::setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on), "SO_REUSEADDR") &&
      succeeded(::setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &rcvbuf, sizeof rcvbuf), "SO_RCVBUF") &&
      succeeded(::setsockopt(fd, SOL_SOCKET, SO_RXQ_OVFL, &on, sizeof on), "SO_RXQ_OVFL") &&
      succeeded(::setsockopt(fd, IPPROTO_IP, IP_MULTICAST_ALL, &off, sizeof off),
                "IP_MULTICAST_ALL") &&
      succeeded(::bind(fd, reinterpret_cast<const sockaddr*>(&address), sizeof address), "bind") &&
      succeeded(::setsockopt(fd, IPPROTO_IP, IP_ADD_MEMBERSHIP, &membership, sizeof membership),
                "IP_ADD_MEMBERSHIP");
  return ok ? fd : -1;
}

int open_reply(const Options& options) {
  sockaddr_in local{};
  sockaddr_in remote{};
  if (!make_address(options.if_addr, 0, local) ||
      !make_address(options.reply_addr, options.reply_port, remote)) {
    return -1;
  }
  const int fd = open_socket();
  const bool ok =
      succeeded(fd, "socket") &&
      succeeded(::bind(fd, reinterpret_cast<const sockaddr*>(&local), sizeof local), "bind") &&
      succeeded(::connect(fd, reinterpret_cast<const sockaddr*>(&remote), sizeof remote), "connect");
  return ok ? fd : -1;
}

std::uint64_t now_ns() {
  timespec time{};
  ::clock_gettime(CLOCK_MONOTONIC, &time);
  return static_cast<std::uint64_t>(time.tv_sec) * 1'000'000'000 +
         static_cast<std::uint64_t>(time.tv_nsec);
}

void store_be(std::span<std::byte> out, std::uint64_t value) {
  for (std::size_t i = out.size(); i-- > 0; value >>= 8U) {
    out[i] = static_cast<std::byte>(value & 0xffU);
  }
}

class Echo {
 public:
  explicit Echo(int reply_fd) : reply_fd_(reply_fd) {}

  enum class Step { Empty, Again, End, Failed };

  // Receives and answers at most one datagram.
  Step receive(int fd, bool answer_data) {
    const ssize_t received = ::recv(fd, buffer_.data(), buffer_.size(), MSG_TRUNC);
    const std::uint64_t time = now_ns();
    if (received < 0) {
      if (errno == EAGAIN || errno == EWOULDBLOCK) {
        return Step::Empty;
      }
      return errno == EINTR ? Step::Again : Step::Failed;
    }
    const auto size = static_cast<std::size_t>(received);
    irr::mold::PacketView packet{};
    if (size > max_datagram || irr::mold::decode(std::span<const std::byte>(buffer_).first(size),
                                                 packet) != irr::mold::DecodeStatus::Ok) {
      ++bad_;
      return Step::Again;
    }
    if (packet.kind == irr::mold::PacketKind::EndOfSession) {
      reply(flag_end | flag_echo, 0, packet.seq - 1, time);
      return Step::End;
    }
    if (packet.kind == irr::mold::PacketKind::Data && answer_data) {
      reply(flag_echo, packet.count, packet.seq + packet.count - 1, time);
    }
    return Step::Again;
  }

  void print() const {
    std::printf("replies=%" PRIu64 " send_errors=%" PRIu64 " bad_datagrams=%" PRIu64 "\n", replies_,
                send_errors_, bad_);
  }

 private:
  void reply(std::uint8_t flags, std::uint16_t count, std::uint64_t last_seq, std::uint64_t time) {
    std::array<std::byte, 40> out{std::byte{'I'}, std::byte{'R'}, std::byte{'R'}, std::byte{'1'},
                                  std::byte{1}, std::byte{flags}};
    store_be(std::span(out).subspan(6, 2), count);
    store_be(std::span(out).subspan(8, 8), last_seq);
    store_be(std::span(out).subspan(32, 8), now_ns() - time);  // hash and live stay 0
    if (::send(reply_fd_, out.data(), out.size(), MSG_NOSIGNAL) == static_cast<ssize_t>(out.size())) {
      ++replies_;
    } else {
      ++send_errors_;
    }
  }

  int reply_fd_;
  std::uint64_t replies_ = 0, send_errors_ = 0, bad_ = 0;
  std::array<std::byte, 2048> buffer_{};
};

}  // namespace

int main(int argc, char** argv) {
  Options options;
  for (int i = 1; i < argc; i += 2) {
    if (i + 1 >= argc || !parse_option(argv[i], argv[i + 1], options)) {
      return usage();
    }
  }
  const int line_a = open_line(options, options.group_a);
  const int line_b = open_line(options, options.group_b);
  const int reply = open_reply(options);
  if (line_a < 0 || line_b < 0 || reply < 0) {
    return exit_error;
  }

  Echo echo(reply);
  for (;;) {
    std::array<pollfd, 2> polled{{{line_a, POLLIN, 0}, {line_b, POLLIN, 0}}};
    if (::poll(polled.data(), polled.size(), -1) < 0 && errno != EINTR) {
      succeeded(-1, "poll");
      return exit_error;
    }
    for (const auto& ready : polled) {
      auto step = ready.revents != 0 ? Echo::Step::Again : Echo::Step::Empty;
      for (int i = 0; i < 64 && step == Echo::Step::Again; ++i) {
        step = echo.receive(ready.fd, ready.fd == line_a);
      }
      if (step == Echo::Step::Failed) {
        succeeded(-1, "recv");
        return exit_error;
      }
      if (step == Echo::Step::End) {
        echo.print();
        return 0;
      }
    }
  }
}
