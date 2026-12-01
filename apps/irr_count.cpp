// Counts the messages of a BinaryFILE on standard input by type, length and parse status (SPEC 15).

#include <array>
#include <cinttypes>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <map>
#include <optional>
#include <string_view>
#include <utility>

#include "binary_file.hpp"
#include "irr/itch.hpp"

namespace {

using irr::itch::ParseStatus;

struct Counts {
  std::uint64_t messages = 0;
  std::map<std::pair<unsigned, std::size_t>, std::uint64_t> types;  // type byte, length in the file
  std::array<std::uint64_t, 5> statuses{};                          // by ParseStatus

  std::uint64_t of(ParseStatus status) const { return statuses[static_cast<std::size_t>(status)]; }
};

void print(const Counts& counts, irr::app::End end) {
  std::printf("end=%s\n", irr::app::end_name(end).data());
  std::printf("messages=%" PRIu64 "\n", counts.messages);
  for (const auto& [key, count] : counts.types) {
    const auto [type, length] = key;
    if (type > 0x20 && type < 0x7F) {
      std::printf("type %c", static_cast<int>(type));
    } else {  // keep the line readable when the input is not an ITCH file
      std::printf("type 0x%02x", type);
    }
    std::printf(" length %zu count %" PRIu64 "\n", length, count);
  }
  std::printf("status ok=%" PRIu64 " empty=%" PRIu64 " unknown_type=%" PRIu64 " bad_length=%" PRIu64
              " bad_field=%" PRIu64 "\n",
              counts.of(ParseStatus::Ok), counts.of(ParseStatus::Empty),
              counts.of(ParseStatus::UnknownType), counts.of(ParseStatus::BadLength),
              counts.of(ParseStatus::BadField));
}

int usage() {
  std::fputs("usage: irr_count [--limit N] < records\n", stderr);
  return irr::app::kExitError;
}

}  // namespace

int main(int argc, char** argv) {
  std::uint64_t limit = std::numeric_limits<std::uint64_t>::max();
  for (int i = 1; i < argc; i += 2) {
    const auto value = i + 1 < argc ? irr::app::parse_number(argv[i + 1]) : std::nullopt;
    if (std::string_view{argv[i]} != "--limit" || !value) {
      return usage();
    }
    limit = *value;
  }

  irr::app::RecordReader reader{stdin};
  Counts counts;
  irr::itch::Event event;
  while (counts.messages < limit) {
    const auto msg = reader.next();
    if (!msg) {
      break;
    }
    ++counts.messages;
    ++counts.types[{std::to_integer<unsigned>((*msg)[0]), msg->size()}];
    ++counts.statuses[static_cast<std::size_t>(irr::itch::parse(*msg, event))];
  }

  print(counts, reader.end());
  if (std::fflush(stdout) != 0 || std::ferror(stdout) != 0) {
    std::perror("irr_count: standard output");
    return irr::app::kExitError;
  }
  // An unknown type is not a reject (SPEC 7.3).
  const bool rejects = counts.of(ParseStatus::Empty) + counts.of(ParseStatus::BadLength) +
                           counts.of(ParseStatus::BadField) > 0;
  return irr::app::exit_code("irr_count", reader.end(), rejects);
}
