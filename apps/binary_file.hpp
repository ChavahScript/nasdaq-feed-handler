#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

// What irr_count and irr_book share: the records of SPEC 3, the numbers of their arguments and
// the exit codes of SPEC 15.
namespace irr::app {

enum class End : std::uint8_t { None, Eof, Marker, Truncated, Trailing, ReadError };

// Reads length-prefixed records from a stream it does not own.
class RecordReader {
 public:
  explicit RecordReader(std::FILE* in);

  // The next message, or nothing once the input has ended. The bytes stay valid until the next
  // call.
  std::optional<std::span<const std::byte>> next();

  End end() const noexcept;  // None until next() has returned nothing

 private:
  bool fill(std::size_t needed);  // true if that many unread bytes are in the buffer
  std::nullopt_t stop(End reason) noexcept;

  std::FILE* in_;
  std::vector<std::byte> buffer_;
  std::size_t begin_ = 0;  // unread bytes are [begin_, end_)
  std::size_t end_ = 0;
  End ended_ = End::None;
};

constexpr int kExitOk = 0;
constexpr int kExitError = 1;
constexpr int kExitReject = 2;
constexpr int kExitTrailing = 3;
constexpr int kExitTruncated = 4;

// The value of the first output line; End::None means that --limit stopped the reading.
std::string_view end_name(End end) noexcept;

// Reports on standard error what a wrong end means, and returns the exit code of the program.
int exit_code(std::string_view program, End end, bool rejects);

// What the programs accept for N (SPEC 15): digits only, at most 2^63 - 1, or nothing.
inline constexpr std::uint64_t kLargestNumber = 0x7fff'ffff'ffff'ffff;
std::optional<std::uint64_t> parse_number(std::string_view text) noexcept;

}  // namespace irr::app
