// Byte helpers for the tests. Nothing here comes from the code under test: the encoders follow the
// offset table of SPEC 4.4 and the packet layouts of SPEC 3, 9 and 14.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace irrtest {

using Bytes = std::vector<std::byte>;
using View = std::span<const std::byte>;

[[noreturn]] inline void fail_now(const std::string& what) {
  std::cerr << "test helper: " << what << '\n';
  std::abort();
}

inline Bytes hex(std::string_view text) {
  const auto digit = [](char c) -> int {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
  };
  Bytes out;
  int high = -1;
  for (const char c : text) {
    if (c == ' ' || c == '\n' || c == '\r') continue;
    const int d = digit(c);
    if (d < 0) fail_now("bad hex digit");
    if (high < 0) {
      high = d;
    } else {
      out.push_back(static_cast<std::byte>(high * 16 + d));
      high = -1;
    }
  }
  if (high >= 0) fail_now("odd number of hex digits");
  return out;
}

inline std::string hex16(std::uint64_t v) {
  static constexpr std::string_view digits = "0123456789abcdef";
  std::string out(16, '0');
  for (std::size_t i = 0; i < 16; ++i) out[15 - i] = digits[static_cast<std::size_t>((v >> (4 * i)) & 15U)];
  return out;
}

// Big-endian writer.
class Writer {
 public:
  Writer& uint(std::uint64_t v, unsigned width) {
    for (unsigned i = width; i-- > 0;) bytes_.push_back(static_cast<std::byte>((v >> (8U * i)) & 0xffU));
    return *this;
  }
  Writer& chr(char c) {
    bytes_.push_back(static_cast<std::byte>(static_cast<unsigned char>(c)));
    return *this;
  }
  template <std::size_t N>
  Writer& text(const std::array<char, N>& t) {
    for (const char c : t) chr(c);
    return *this;
  }
  Writer& raw(View b) {
    bytes_.insert(bytes_.end(), b.begin(), b.end());
    return *this;
  }
  [[nodiscard]] Bytes take() { return std::move(bytes_); }

 private:
  Bytes bytes_;
};

inline std::uint64_t read_uint(View b, std::size_t offset, std::size_t width) {
  if (offset + width > b.size()) fail_now("read past the end");
  std::uint64_t v = 0;
  for (std::size_t i = 0; i < width; ++i) v = (v << 8U) | std::to_integer<std::uint64_t>(b[offset + i]);
  return v;
}

// A copy in a heap block of exactly the given size, so that ASan sees a read one byte too far.
class HeapCopy {
 public:
  explicit HeapCopy(View b, std::size_t shift = 0)
      : size_(b.size()), shift_(shift), block_(new std::byte[b.size() + shift]) {
    if (!b.empty()) std::memcpy(block_.get() + shift, b.data(), b.size());
  }
  [[nodiscard]] View view() const { return {block_.get() + shift_, size_}; }

 private:
  std::size_t size_;
  std::size_t shift_;
  std::unique_ptr<std::byte[]> block_;
};

// ---- ITCH messages, SPEC 4.2 to 4.4 ----

struct Hdr {
  std::uint16_t locate = 7;
  std::uint16_t tracking = 0;
  std::uint64_t ts = 34'200'000'000'000U;
};
inline constexpr std::array<char, 8> kStock{'I', 'R', 'R', 'A', ' ', ' ', ' ', ' '};

inline Writer head(char type, const Hdr& h) {
  Writer w;
  w.chr(type).uint(h.locate, 2).uint(h.tracking, 2).uint(h.ts, 6);
  return w;
}
inline Bytes msg_add(const Hdr& h, std::uint64_t ref, char side, std::uint32_t shares, std::uint32_t price,
                     const std::array<char, 8>& stock = kStock) {
  return head('A', h).uint(ref, 8).chr(side).uint(shares, 4).text(stock).uint(price, 4).take();
}
inline Bytes msg_add_mpid(const Hdr& h, std::uint64_t ref, char side, std::uint32_t shares, std::uint32_t price,
                          const std::array<char, 8>& stock = kStock,
                          const std::array<char, 4>& mpid = {'T', 'E', 'S', 'T'}) {
  return head('F', h).uint(ref, 8).chr(side).uint(shares, 4).text(stock).uint(price, 4).text(mpid).take();
}
inline Bytes msg_exec(const Hdr& h, std::uint64_t ref, std::uint32_t shares, std::uint64_t match = 1) {
  return head('E', h).uint(ref, 8).uint(shares, 4).uint(match, 8).take();
}
inline Bytes msg_exec_price(const Hdr& h, std::uint64_t ref, std::uint32_t shares, std::uint32_t price,
                            char printable = 'Y', std::uint64_t match = 1) {
  return head('C', h).uint(ref, 8).uint(shares, 4).uint(match, 8).chr(printable).uint(price, 4).take();
}
inline Bytes msg_cancel(const Hdr& h, std::uint64_t ref, std::uint32_t shares) {
  return head('X', h).uint(ref, 8).uint(shares, 4).take();
}
inline Bytes msg_delete(const Hdr& h, std::uint64_t ref) { return head('D', h).uint(ref, 8).take(); }
inline Bytes msg_replace(const Hdr& h, std::uint64_t old_ref, std::uint64_t new_ref, std::uint32_t shares,
                         std::uint32_t price) {
  return head('U', h).uint(old_ref, 8).uint(new_ref, 8).uint(shares, 4).uint(price, 4).take();
}
inline Bytes msg_system(const Hdr& h, char code) { return head('S', h).chr(code).take(); }

// The 23 types and lengths of SPEC 4.3.
struct TypeLength {
  char type;
  std::size_t length;
};
inline constexpr std::array<TypeLength, 23> kTypes{{{'S', 12}, {'R', 39}, {'H', 25}, {'Y', 20}, {'L', 26},
                                                    {'V', 35}, {'W', 12}, {'K', 28}, {'J', 35}, {'h', 21},
                                                    {'A', 36}, {'F', 40}, {'E', 31}, {'C', 36}, {'X', 23},
                                                    {'D', 19}, {'U', 35}, {'P', 44}, {'Q', 40}, {'B', 19},
                                                    {'I', 50}, {'N', 20}, {'O', 48}}};
inline std::size_t type_length(char type) {
  for (const TypeLength& t : kTypes) {
    if (t.type == type) return t.length;
  }
  return 0;
}
// The rule for header-only vectors at the end of SPEC 5.4, used for any type.
inline Bytes header_only(char type, std::size_t length) {
  Bytes b = hex("00 01 02 03 04 05 06 07 08 09 0a");
  b[0] = static_cast<std::byte>(static_cast<unsigned char>(type));
  b.resize(length, std::byte{0x20});
  return b;
}

// ---- Records and blocks, SPEC 3 and 9.1 ----

inline void append_block(Bytes& out, View msg) {
  const Bytes block = Writer().uint(msg.size(), 2).raw(msg).take();
  out.insert(out.end(), block.begin(), block.end());
}
inline Bytes binary_file(const std::vector<Bytes>& msgs) {
  Bytes out;
  for (const Bytes& m : msgs) append_block(out, m);
  return out;
}
inline Bytes downstream_header(std::string_view session, std::uint64_t seq, std::uint16_t count) {
  Writer w;
  for (const char c : session) w.chr(c);
  return w.uint(seq, 8).uint(count, 2).take();
}

// The 22 messages of the golden script, TESTING 5.1.
inline std::vector<Bytes> load_g1() {
  std::ifstream in(std::string(IRR_TEST_DATA_DIR) + "/g1.hex");
  std::vector<Bytes> out;
  for (std::string line; std::getline(in, line);) {
    if (!line.empty()) out.push_back(hex(line));
  }
  if (out.size() != 22) fail_now("tests/data/g1.hex must have 22 messages");
  return out;
}

}  // namespace irrtest
