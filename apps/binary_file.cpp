#include "binary_file.hpp"

#include <charconv>
#include <cstring>
#include <system_error>

namespace irr::app {
namespace {

constexpr std::size_t kLengthBytes = 2;
constexpr std::size_t kMaxRecord = kLengthBytes + 0xFFFF;
constexpr std::size_t kBufferBytes = std::size_t{1} << 20;  // holds many of the largest records
static_assert(kBufferBytes >= kMaxRecord);

}  // namespace

RecordReader::RecordReader(std::FILE* in) : in_(in), buffer_(kBufferBytes) {}

std::optional<std::span<const std::byte>> RecordReader::next() {
  if (ended_ != End::None) {
    return std::nullopt;
  }
  if (!fill(kLengthBytes)) {
    return stop(begin_ == end_ ? End::Eof : End::Truncated);
  }
  const std::size_t length = (std::to_integer<std::size_t>(buffer_[begin_]) << 8) |
                             std::to_integer<std::size_t>(buffer_[begin_ + 1]);
  if (length == 0) {
    return stop(fill(kLengthBytes + 1) ? End::Trailing : End::Marker);
  }
  if (!fill(kLengthBytes + length)) {
    return stop(End::Truncated);
  }
  const std::span message{buffer_.data() + begin_ + kLengthBytes, length};
  begin_ += kLengthBytes + length;
  return message;
}

End RecordReader::end() const noexcept { return ended_; }

bool RecordReader::fill(std::size_t needed) {
  if (end_ - begin_ >= needed) {
    return true;
  }
  std::memmove(buffer_.data(), buffer_.data() + begin_, end_ - begin_);
  end_ -= begin_;
  begin_ = 0;
  while (end_ < needed) {
    const std::size_t got = std::fread(buffer_.data() + end_, 1, buffer_.size() - end_, in_);
    if (got == 0) {
      return false;  // end of input or an error; stop() tells them apart
    }
    end_ += got;
  }
  return true;
}

std::nullopt_t RecordReader::stop(End reason) noexcept {
  ended_ = std::ferror(in_) != 0 ? End::ReadError : reason;
  return std::nullopt;
}

std::string_view end_name(End end) noexcept {
  switch (end) {
    case End::None: return "limit";
    case End::Eof: return "eof";
    case End::Marker:
    case End::Trailing: return "marker";  // the marker was there; the exit code tells the rest
    case End::Truncated: return "truncated";
    case End::ReadError: break;
  }
  return "error";
}

int exit_code(std::string_view program, End end, bool rejects) {
  const auto complain = [program](const char* what) {
    std::fprintf(stderr, "%.*s: %s\n", static_cast<int>(program.size()), program.data(), what);
  };
  switch (end) {
    case End::ReadError:
      complain("cannot read standard input");
      return kExitError;
    case End::Trailing:
      complain("bytes after the end marker");
      return kExitTrailing;
    case End::Truncated:
      complain("input ends inside a record");
      return kExitTruncated;
    case End::None:
    case End::Eof:
    case End::Marker: break;
  }
  return rejects ? kExitReject : kExitOk;
}

std::optional<std::uint64_t> parse_number(std::string_view text) noexcept {
  std::uint64_t value = 0;
  const char* const last = text.data() + text.size();
  const auto [stopped, error] = std::from_chars(text.data(), last, value);
  if (error != std::errc{} || stopped != last || value > kLargestNumber) {
    return std::nullopt;
  }
  return value;
}

}  // namespace irr::app
