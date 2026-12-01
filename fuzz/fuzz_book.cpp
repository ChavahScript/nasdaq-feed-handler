// T3.31: the input is a list of (length byte, message bytes), with the type byte biased to the seven book
// types. Checks SPEC 7.5: the invariants hold and H equals H from scratch, after every message.
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <span>

#include "irr/book.hpp"

namespace {

void require(bool ok) {
  if (!ok) std::abort();
}

struct Shape {
  std::uint8_t type;
  std::uint8_t length;
};
constexpr std::array<Shape, 7> kBook{
    {{'A', 36}, {'F', 40}, {'E', 31}, {'C', 36}, {'X', 23}, {'D', 19}, {'U', 35}}};

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
  irr::Book book;
  std::uint64_t accepted_or_not = 0;
  std::size_t at = 0;
  while (at < size && accepted_or_not < 200) {
    std::size_t length = data[at++];
    std::uint8_t type = 0;
    const bool biased = length < 224;  // 7 of 8 length bytes select a book type and its right length
    if (biased) {
      const Shape& s = kBook.at(length % kBook.size());
      type = s.type;
      length = s.length;
    } else {
      length -= 224;
    }
    const std::unique_ptr<std::byte[]> block(new std::byte[length]);
    for (std::size_t i = 0; i < length; ++i) block[i] = at < size ? std::byte{data[at++]} : std::byte{0};
    if (biased) {
      block[0] = std::byte{type};
      // Few locates and references, so that messages meet live orders.
      block[1] = std::byte{0};
      block[2] &= std::byte{3};
      for (std::size_t i = 11; i < 18; ++i) block[i] = std::byte{0};
      block[18] &= std::byte{15};
      if (type == 'U') {
        for (std::size_t i = 19; i < 26; ++i) block[i] = std::byte{0};
        block[26] &= std::byte{15};
      }
      if ((type == 'A' || type == 'F') && (block[19] & std::byte{0xf0}) != std::byte{0xf0}) {
        block[19] = (block[19] & std::byte{1}) == std::byte{0} ? std::byte{'B'} : std::byte{'S'};
      }
      if (type == 'C' && (block[31] & std::byte{0xf0}) != std::byte{0xf0}) block[31] = std::byte{'Y'};
    }
    const std::uint64_t h = book.state_hash();
    const std::uint64_t k = book.chain();
    const irr::Reject r = book.apply(std::span<const std::byte>(block.get(), length));
    ++accepted_or_not;
    require(book.messages() == accepted_or_not);
    require(book.check_invariants());
    require(book.state_hash() == book.state_hash_from_scratch());
    require(book.chain() == irr::mix64(k ^ book.state_hash()));
    if (r != irr::Reject::None) require(book.state_hash() == h);
    if (book.live_orders() == 0) require(book.state_hash() == 0 && book.level_hash() == 0);
  }
  std::uint64_t rejects = 0;
  for (const std::uint64_t n : book.counters().rejects) rejects += n;
  require(book.counters().rejects[0] == 0 && rejects <= accepted_or_not);
  return 0;
}
