// The expected state after each message of the golden script: TESTING 5.2 and 5.3.
#pragma once

#include <array>
#include <cstdint>

#include "irr/book.hpp"

namespace irrtest {

struct G1Level {  // 0 orders: that side is empty
  std::uint32_t price;
  std::uint64_t shares, orders;
};
struct G1Row {
  char type;
  irr::Reject result;
  std::size_t live;
  G1Level bid, ask;  // best levels of locate 7
  std::uint64_t h, k, v, f;
};

inline constexpr std::array<G1Row, 22> kG1{{
    G1Row{'S', irr::Reject::None, 0, {0, 0, 0}, {0, 0, 0}, 0x0000000000000000U, 0xe220a8397b1dcdafU, 0x0000000000000000U, 0xfa159e1c5c8e37f1U},
    G1Row{'R', irr::Reject::None, 0, {0, 0, 0}, {0, 0, 0}, 0x0000000000000000U, 0xa706dd2f4d197e6fU, 0x0000000000000000U, 0xc7258d11edf44322U},
    G1Row{'A', irr::Reject::None, 1, {100000, 500, 1}, {0, 0, 0}, 0x25198a2c82ce2046U, 0x849969f89a523481U, 0xdfbc62ccdb2cdf6bU, 0x8fefd4d74ac9a421U},
    G1Row{'A', irr::Reject::None, 2, {100000, 800, 2}, {0, 0, 0}, 0xe10f53c8083d44feU, 0x151c6526e1b71307U, 0x76ddc5d68954f1fcU, 0x1db51c07655fec1aU},
    G1Row{'F', irr::Reject::None, 3, {100000, 800, 2}, {100500, 200, 1}, 0x41d07cbb8d44df42U, 0x2524d35aede498d5U, 0xdf8336e421abc7e6U, 0x4bcc69835158a6eeU},
    G1Row{'A', irr::Reject::None, 4, {100000, 800, 2}, {100500, 200, 1}, 0x90e2f917d7a41360U, 0xa8527f6e5b66bae1U, 0x26d5f06ef678aaa6U, 0xc1adceb18709b719U},
    G1Row{'E', irr::Reject::None, 4, {100000, 600, 2}, {100500, 200, 1}, 0xf98116e0689ac449U, 0x2788d06fe75e41a0U, 0x3a331474fcfab11bU, 0xf916056ae1920aa3U},
    G1Row{'C', irr::Reject::None, 4, {100000, 600, 2}, {100500, 150, 1}, 0x2e907e2416d26772U, 0x131984ca18381dabU, 0x6468fd1de9c87131U, 0x07e2fe7c29c91330U},
    G1Row{'X', irr::Reject::None, 4, {100000, 500, 2}, {100500, 150, 1}, 0x9cba7663c684c805U, 0x321930d9a14f6c37U, 0x32fa38eb79e25f17U, 0xa8769b7c3f399efaU},
    G1Row{'U', irr::Reject::None, 4, {100100, 400, 1}, {100500, 150, 1}, 0x3b32a93effd3439dU, 0xd550bf7067f0a8e3U, 0xfc8c0368f77657f6U, 0xe4713ed67714be87U},
    G1Row{'P', irr::Reject::None, 4, {100100, 400, 1}, {100500, 150, 1}, 0x3b32a93effd3439dU, 0xe863c6f5515227c5U, 0xfc8c0368f77657f6U, 0xecfa0e2802d25da2U},
    G1Row{'E', irr::Reject::None, 3, {100100, 400, 1}, {100500, 150, 1}, 0xad7b0149ec0e726eU, 0x9fb3aa38234918a0U, 0xbba9b5ff093a66c3U, 0xe1611b8055d5f291U},
    G1Row{'E', irr::Reject::UnknownRef, 3, {100100, 400, 1}, {100500, 150, 1}, 0xad7b0149ec0e726eU, 0x951aa85c5718714eU, 0xbba9b5ff093a66c3U, 0xf0650849345f8181U},
    G1Row{'X', irr::Reject::OverReduce, 3, {100100, 400, 1}, {100500, 150, 1}, 0xad7b0149ec0e726eU, 0xff6f14052d38dbfeU, 0xbba9b5ff093a66c3U, 0x76890e3315bc2540U},
    G1Row{'A', irr::Reject::DupRef, 3, {100100, 400, 1}, {100500, 150, 1}, 0xad7b0149ec0e726eU, 0xe6ff3d13907ee746U, 0xbba9b5ff093a66c3U, 0x193dc3be40d14c6eU},
    G1Row{'D', irr::Reject::LocateMismatch, 3, {100100, 400, 1}, {100500, 150, 1}, 0xad7b0149ec0e726eU, 0x697a984db8a67c9aU, 0xbba9b5ff093a66c3U, 0xf610aec08d242550U},
    G1Row{'U', irr::Reject::DupRef, 3, {100100, 400, 1}, {100500, 150, 1}, 0xad7b0149ec0e726eU, 0x8882adcc97d52308U, 0xbba9b5ff093a66c3U, 0xfb6291ffff096912U},
    G1Row{'A', irr::Reject::ZeroShares, 3, {100100, 400, 1}, {100500, 150, 1}, 0xad7b0149ec0e726eU, 0x998b6b9ad0fc5ee0U, 0xbba9b5ff093a66c3U, 0x27de27506f16690eU},
    G1Row{'D', irr::Reject::None, 2, {100100, 400, 1}, {100500, 150, 1}, 0x5e6884eda1af3e50U, 0x77f96eca51cff706U, 0x7456fc74346d8403U, 0x56698c798012e8efU},
    G1Row{'D', irr::Reject::None, 1, {100100, 400, 1}, {0, 0, 0}, 0xc897f4b66e7000e3U, 0x6fb240d2459aa2f1U, 0xe17ba2bdaf48ee03U, 0xf11d28994155b68bU},
    G1Row{'D', irr::Reject::None, 0, {0, 0, 0}, {0, 0, 0}, 0x0000000000000000U, 0xaa9e94c0d5576f27U, 0x0000000000000000U, 0x71cfab8bd4f4d53eU},
    G1Row{'S', irr::Reject::None, 0, {0, 0, 0}, {0, 0, 0}, 0x0000000000000000U, 0x77c5a3f33ae52da9U, 0x0000000000000000U, 0x0c77464f18faff7aU},
}};

}  // namespace irrtest
