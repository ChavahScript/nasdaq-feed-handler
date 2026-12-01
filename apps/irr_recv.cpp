// The receiver as a program (SPEC 12 and 15): prints one JSON object when it stops.

#include <array>
#include <cerrno>
#include <charconv>
#include <cinttypes>
#include <csignal>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <exception>
#include <limits>
#include <memory>
#include <optional>
#include <pthread.h>
#include <sched.h>
#include <span>
#include <stop_token>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

#include "irr/book.hpp"
#include "irr/receiver.hpp"

namespace {

constexpr int exit_error = 1;
constexpr int exit_rejects = 2;
constexpr int exit_gaps = 5;
constexpr int exit_stopped = 7;

struct Options {
  irr::ReceiverConfig receiver{.if_addr = "10.77.0.1",
                               .group_a = "239.192.77.1",
                               .group_b = "239.192.77.2",
                               .reply_addr = "10.77.0.2"};
  std::string consumer = "count";
  std::string hashlog;
  std::optional<int> cpu_reader, cpu_book;
};

struct FileCloser {
  void operator()(std::FILE* file) const noexcept { std::fclose(file); }
};
using File = std::unique_ptr<std::FILE, FileCloser>;

// Forwards every message to the book and, if asked, appends H to the hash log (SPEC 6.7).
class BookConsumer final : public irr::Consumer {
 public:
  explicit BookConsumer(File hashlog) : hashlog_(std::move(hashlog)) {}

  void on_message(std::uint64_t, std::span<const std::byte> msg) override {
    if (book_.apply(msg) != irr::Reject::None) {
      ++rejects_;
    }
    if (hashlog_) {
      std::array<unsigned char, 8> bytes{};
      for (std::size_t i = 0; i < bytes.size(); ++i) {
        bytes[i] = static_cast<unsigned char>(book_.state_hash() >> (56U - 8U * i) & 0xffU);
      }
      if (std::fwrite(bytes.data(), 1, bytes.size(), hashlog_.get()) != bytes.size()) {
        write_failed_ = true;
      }
    }
  }
  std::uint64_t reply_hash() const override { return book_.state_hash(); }
  std::uint64_t reply_live() const override { return book_.live_orders(); }
  std::uint64_t rejects() const override { return rejects_; }

  // False if any byte of the hash log could not be written.
  bool finish() {
    const bool closed = !hashlog_ || std::fclose(hashlog_.release()) == 0;
    return closed && !write_failed_;
  }

 private:
  irr::Book book_;
  File hashlog_;
  std::uint64_t rejects_ = 0;
  bool write_failed_ = false;
};

int usage() {
  std::fputs(
      "usage: irr_recv [--if ADDR] [--group-a ADDR] [--group-b ADDR] [--port N]\n"
      "                [--reply ADDR:PORT] [--start-seq N] [--gap-timeout-ms N] [--queue N]\n"
      "                [--threads 1|2] [--consumer count|book] [--hashlog FILE] [--spin-us N]\n"
      "                [--cpu-reader N] [--cpu-book N]\n",
      stderr);
  return exit_error;
}

// Decimal digits only, between the limits, or nothing is stored.
template <class T>
bool parse_number(std::string_view text, T& out, std::uint64_t low, std::uint64_t high) {
  std::uint64_t value = 0;
  const char* const end = text.data() + text.size();
  const auto result = std::from_chars(text.data(), end, value);
  if (result.ec != std::errc{} || result.ptr != end || value < low || value > high) {
    return false;
  }
  out = static_cast<T>(value);
  return true;
}

bool parse_cpu(std::string_view text, std::optional<int>& out) {
  int cpu = 0;
  if (!parse_number(text, cpu, 0, CPU_SETSIZE - 1)) {
    return false;
  }
  out = cpu;
  return true;
}

bool parse_option(std::string_view name, const char* value, Options& out) {
  constexpr std::uint64_t any = std::numeric_limits<std::uint64_t>::max();
  auto& config = out.receiver;
  if (name == "--if") {
    config.if_addr = value;
  } else if (name == "--group-a") {
    config.group_a = value;
  } else if (name == "--group-b") {
    config.group_b = value;
  } else if (name == "--port") {
    return parse_number(value, config.port, 1, 65535);
  } else if (name == "--reply") {
    const std::string_view text = value;
    const auto colon = text.find(':');
    if (colon == std::string_view::npos) {
      return false;
    }
    config.reply_addr = text.substr(0, colon);
    return parse_number(text.substr(colon + 1), config.reply_port, 1, 65535);
  } else if (name == "--start-seq") {
    return parse_number(value, config.arbiter.start_seq, 0, any);
  } else if (name == "--gap-timeout-ms") {
    std::uint64_t ms = 0;
    if (!parse_number(value, ms, 0, any / 1'000'000)) {
      return false;
    }
    config.arbiter.gap_timeout_ns = ms * 1'000'000;
  } else if (name == "--queue") {
    return parse_number(value, config.queue_capacity, 1, 1'000'000);
  } else if (name == "--threads") {
    int threads = 0;
    if (!parse_number(value, threads, 1, 2)) {
      return false;
    }
    config.two_threads = threads == 2;
  } else if (name == "--consumer") {
    out.consumer = value;
    return out.consumer == "count" || out.consumer == "book";
  } else if (name == "--hashlog") {
    out.hashlog = value;
    return !out.hashlog.empty();
  } else if (name == "--spin-us") {
    return parse_number(value, config.spin_us, 0, 1'000'000);
  } else if (name == "--cpu-reader") {
    return parse_cpu(value, out.cpu_reader);
  } else if (name == "--cpu-book") {
    return parse_cpu(value, out.cpu_book);
  } else {
    return false;
  }
  return true;
}

// Runs on the thread it names. A pin that fails is reported; the run goes on without it.
void name_and_pin(std::string_view role, const std::optional<int>& cpu) {
  ::pthread_setname_np(::pthread_self(), role == "book" ? "irr-book" : "irr-reader");
  if (cpu) {
    cpu_set_t set;
    CPU_ZERO(&set);
    CPU_SET(static_cast<std::size_t>(*cpu), &set);
    const int code = ::pthread_setaffinity_np(::pthread_self(), sizeof set, &set);
    if (code != 0) {
      std::fprintf(stderr, "irr_recv: cannot pin to CPU %d: errno %d\n", *cpu, code);
    }
  }
}

// Waits for the blocked signals, because request_stop() may not be called from a handler.
void wait_for_signal(const sigset_t& signals, const std::stop_token& done,
                     std::stop_source& stop_receiver) {
  constexpr timespec step{0, 100'000'000};
  while (!done.stop_requested()) {
    if (::sigtimedwait(&signals, nullptr, &step) > 0) {
      stop_receiver.request_stop();
      return;
    }
  }
}

void print_line(const char* name, const irr::LineCounters& line) {
  std::printf("  \"%s\": {\"datagrams\": %" PRIu64 ", \"bytes\": %" PRIu64 ", \"too_short\": %" PRIu64
              ", \"truncated\": %" PRIu64 ", \"trailing\": %" PRIu64 ", \"oversize\": %" PRIu64
              ", \"kernel_drops\": %" PRIu64 ", \"rcvbuf\": %d},\n",
              name, line.datagrams, line.bytes, line.too_short, line.truncated, line.trailing,
              line.oversize, line.kernel_drops, line.rcvbuf);
}

void print_report(const irr::ReceiverReport& report, const Options& options) {
  const auto& a = report.arbiter;
  std::printf("{\n  \"ended\": %s,\n", report.ended ? "true" : "false");
  print_line("line_a", report.lines[0]);
  print_line("line_b", report.lines[1]);
  std::printf("  \"arbiter\": {\"next_seq\": %" PRIu64 ", \"heartbeats\": %" PRIu64
              ", \"wrong_session\": %" PRIu64 ", \"after_end\": %" PRIu64 ", \"bad_seq\": %" PRIu64
              ", \"eos_conflict\": %" PRIu64 ", \"dup\": %" PRIu64 ", \"late\": %" PRIu64
              ", \"partial\": %" PRIu64 ", \"pending_superseded\": %" PRIu64 ", \"overflow\": %" PRIu64
              ", \"runs\": %" PRIu64 ", \"messages\": %" PRIu64 ", \"gaps\": %" PRIu64
              ", \"missing\": %" PRIu64 "},\n",
              report.next_seq, a.heartbeats, a.wrong_session, a.after_end, a.bad_seq, a.eos_conflict,
              a.dup, a.late, a.partial, a.pending_superseded, a.overflow, a.runs, a.messages, a.gaps,
              a.missing);
  std::printf("  \"queue\": {\"full_waits\": %" PRIu64 ", \"high_water\": %" PRIu64 "},\n",
              report.full_waits, report.high_water);
  std::printf("  \"consumer\": {\"name\": \"%s\", \"messages\": %" PRIu64 ", \"rejects\": %" PRIu64
              ", \"hash\": \"%016" PRIx64 "\", \"live\": %" PRIu64 "},\n",
              options.consumer.c_str(), report.messages, report.rejects, report.hash, report.live);
  std::printf("  \"replies\": {\"sent\": %" PRIu64 ", \"send_errors\": %" PRIu64 "},\n",
              report.replies_sent, report.reply_errors);
  std::printf("  \"missing_ranges\": [");
  const char* separator = "";
  for (const auto& range : report.missing) {
    std::printf("%s[%" PRIu64 ", %" PRIu64 "]", separator, range.first, range.last);
    separator = ", ";
  }
  std::printf("]\n}\n");
}

int run(Options& options) {
  File hashlog;
  if (!options.hashlog.empty()) {
    hashlog.reset(std::fopen(options.hashlog.c_str(), "wb"));
    if (!hashlog) {
      std::fprintf(stderr, "irr_recv: cannot open %s: %s\n", options.hashlog.c_str(),
                   std::strerror(errno));
      return exit_error;
    }
  }
  irr::CountingConsumer counting;
  BookConsumer book(std::move(hashlog));
  irr::Consumer& consumer =
      options.consumer == "book" ? static_cast<irr::Consumer&>(book) : counting;
  options.receiver.on_thread_start = [&options](std::string_view role) {
    name_and_pin(role, role == "book" ? options.cpu_book : options.cpu_reader);
  };

  // Blocked before any thread starts, so that every thread inherits the mask.
  sigset_t signals;
  sigemptyset(&signals);
  sigaddset(&signals, SIGINT);
  sigaddset(&signals, SIGTERM);
  ::pthread_sigmask(SIG_BLOCK, &signals, nullptr);

  std::stop_source stop;
  irr::ReceiverReport report;
  {
    const std::jthread waiter(
        [&](const std::stop_token& done) { wait_for_signal(signals, done, stop); });
    report = irr::run_receiver(options.receiver, consumer, stop.get_token());
  }

  const bool log_written = book.finish();
  if (!report.error.empty()) {
    std::fprintf(stderr, "irr_recv: %s\n", report.error.c_str());
  }
  if (!log_written) {
    std::fprintf(stderr, "irr_recv: cannot write %s\n", options.hashlog.c_str());
  }
  print_report(report, options);
  if (!report.error.empty() || !log_written || std::fflush(stdout) != 0) {
    return exit_error;
  }
  if (report.arbiter.gaps > 0) {
    return exit_gaps;
  }
  if (report.rejects > 0) {
    return exit_rejects;
  }
  return report.ended ? 0 : exit_stopped;
}

}  // namespace

int main(int argc, char** argv) {
  Options options;
  for (int i = 1; i < argc; i += 2) {
    if (i + 1 >= argc || !parse_option(argv[i], argv[i + 1], options)) {
      return usage();
    }
  }
  if (!options.hashlog.empty() && options.consumer != "book") {
    std::fputs("irr_recv: --hashlog needs --consumer book\n", stderr);
    return usage();
  }
  try {
    return run(options);
  } catch (const std::exception& error) {
    std::fprintf(stderr, "irr_recv: %s\n", error.what());
    return exit_error;
  }
}
