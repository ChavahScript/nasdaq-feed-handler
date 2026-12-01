// Applies the messages of a BinaryFILE on standard input to the book and prints SPEC 7.7.

#include <array>
#include <cerrno>
#include <cinttypes>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <memory>
#include <numeric>
#include <optional>
#include <string>
#include <string_view>

#include "binary_file.hpp"
#include "irr/book.hpp"

namespace {

struct Options {
  std::optional<std::string> hashlog;
  std::uint64_t limit = std::numeric_limits<std::uint64_t>::max();
  std::uint64_t checkpoint = 1'000'000;
  std::uint64_t check_every = 0;         // 0: never
};

std::optional<Options> parse_options(int argc, char** argv) {
  Options options;
  for (int i = 1; i < argc; i += 2) {
    if (i + 1 >= argc) {
      return std::nullopt;
    }
    const std::string_view name = argv[i];
    if (name == "--hashlog") {
      options.hashlog = argv[i + 1];
      continue;
    }
    const auto value = irr::app::parse_number(argv[i + 1]);
    if (!value) {
      return std::nullopt;
    }
    if (name == "--limit") {
      options.limit = *value;
    } else if (name == "--checkpoint" && *value != 0) {
      options.checkpoint = *value;
    } else if (name == "--check-every" && *value != 0) {
      options.check_every = *value;
    } else {
      return std::nullopt;
    }
  }
  return options;
}

struct CloseFile {
  void operator()(std::FILE* file) const noexcept { std::fclose(file); }
};

// One H per message, 8 bytes, big-endian, no header (SPEC 6.7).
class HashLog {
 public:
  bool open(const std::string& path) {
    file_.reset(std::fopen(path.c_str(), "wb"));
    return file_ != nullptr;
  }

  bool write(std::uint64_t hash) {
    if (!file_) {
      return true;
    }
    std::array<unsigned char, 8> bytes;
    for (std::size_t i = 0; i < bytes.size(); ++i) {
      bytes[i] = static_cast<unsigned char>(hash >> (56 - 8 * i));
    }
    return std::fwrite(bytes.data(), 1, bytes.size(), file_.get()) == bytes.size();
  }

  // The last bytes may fail only here, when the buffer is flushed.
  bool close() { return !file_ || std::fclose(file_.release()) == 0; }

 private:
  std::unique_ptr<std::FILE, CloseFile> file_;
};

bool due(std::uint64_t messages, std::uint64_t interval) {
  return interval != 0 && messages % interval == 0;
}

void print_state(const irr::Book& book) {
  std::printf("live=%zu H=%016" PRIx64 " K=%016" PRIx64 " V=%016" PRIx64 "\n", book.live_orders(),
              book.state_hash(), book.chain(), book.level_hash());
}

void print_summary(const irr::Book& book, irr::app::End end) {
  static constexpr std::array<const char*, 9> kReasons = {
      "none",        "empty",           "bad_length", "bad_field",  "zero_shares",
      "unknown_ref", "locate_mismatch", "dup_ref",    "over_reduce"};
  const irr::BookCounters& counters = book.counters();

  std::printf("end=%s\n", irr::app::end_name(end).data());
  std::printf("messages=%" PRIu64 " unknown_types=%" PRIu64 " ", book.messages(),
              counters.unknown_types);
  print_state(book);
  std::printf("rejects");
  for (std::size_t i = 1; i < kReasons.size(); ++i) {
    std::printf(" %s=%" PRIu64, kReasons[i], counters.rejects[i]);
  }
  std::printf("\ntypes");
  for (std::size_t type = 0; type < counters.types.size(); ++type) {
    if (counters.types[type] != 0) {
      std::printf(" %c=%" PRIu64, static_cast<int>(type), counters.types[type]);
    }
  }
  std::printf("\nreferee exec_total=%" PRIu64 " exec_best_price=%" PRIu64 " exec_front=%" PRIu64
              " crossed=%" PRIu64 "\n",
              counters.exec_total, counters.exec_best_price, counters.exec_front, counters.crossed);
}

int fail(const char* what, const char* detail) {
  std::fprintf(stderr, "irr_book: %s: %s\n", what, detail);
  return irr::app::kExitError;
}

}  // namespace

int main(int argc, char** argv) {
  const auto options = parse_options(argc, argv);
  if (!options) {
    std::fputs("usage: irr_book [--hashlog FILE] [--limit N] [--checkpoint N] [--check-every N]"
               " < records\n", stderr);
    return irr::app::kExitError;
  }
  HashLog log;
  if (options->hashlog && !log.open(*options->hashlog)) {
    return fail(options->hashlog->c_str(), std::strerror(errno));
  }

  irr::app::RecordReader reader{stdin};
  irr::Book book;
  while (book.messages() < options->limit) {
    const auto msg = reader.next();
    if (!msg) {
      break;
    }
    book.apply(*msg);
    if (!log.write(book.state_hash())) {
      return fail("cannot write the hash log", std::strerror(errno));
    }
    if (due(book.messages(), options->checkpoint)) {
      std::printf("checkpoint n=%" PRIu64 " ", book.messages());
      print_state(book);
    }
    if (due(book.messages(), options->check_every) && !book.check_invariants()) {
      const std::string n = std::to_string(book.messages());
      return fail("an invariant of SPEC 7.5 is broken after message", n.c_str());
    }
  }
  if (!log.close()) {
    return fail("cannot write the hash log", std::strerror(errno));
  }

  print_summary(book, reader.end());
  if (std::fflush(stdout) != 0 || std::ferror(stdout) != 0) {
    return fail("standard output", std::strerror(errno));
  }
  const auto& rejects = book.counters().rejects;
  const bool rejected = std::accumulate(rejects.begin(), rejects.end(), std::uint64_t{0}) != 0;
  return irr::app::exit_code("irr_book", reader.end(), rejected);
}
