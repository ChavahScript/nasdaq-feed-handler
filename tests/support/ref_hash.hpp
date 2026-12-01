// Hashes written a second time, from SPEC 6 only. Used as the test oracle.
#pragma once

#include <array>
#include <cstdint>
#include <string>

#include "support/bytes.hpp"

namespace irrtest {

inline constexpr std::uint64_t kFnvStart = 0xcbf29ce484222325U;

inline std::uint64_t ref_mix64(std::uint64_t x) {
  std::uint64_t z = x + 0x9E3779B97F4A7C15U;
  z = (z ^ (z >> 30U)) * 0xBF58476D1CE4E5B9U;
  z = (z ^ (z >> 27U)) * 0x94D049BB133111EBU;
  return z ^ (z >> 31U);
}

inline std::uint64_t ref_order(std::uint64_t ref, std::uint32_t price, std::uint32_t shares, std::uint16_t locate,
                               char side) {
  const std::uint64_t w2 = std::uint64_t{price} * 0x100000000U + shares;
  const std::uint64_t w3 = std::uint64_t{locate} * 256U + static_cast<unsigned char>(side);
  return ref_mix64(ref_mix64(ref_mix64(ref) ^ w2) ^ w3);
}

inline std::uint64_t ref_level(std::uint16_t locate, char side, std::uint32_t price, std::uint64_t shares,
                               std::uint64_t orders) {
  const std::uint64_t w4 = (std::uint64_t{locate} << 40U) +
                           (std::uint64_t{static_cast<unsigned char>(side)} << 32U) + price;
  return ref_mix64(ref_mix64(ref_mix64(w4) ^ shares) ^ orders);
}

inline std::uint64_t fnv1a(View bytes, std::uint64_t h = kFnvStart) {
  for (const std::byte b : bytes) {
    h ^= std::to_integer<std::uint64_t>(b);
    h *= 0x100000001b3U;
  }
  return h;
}
inline std::uint64_t fnv1a_message(View msg, std::uint64_t h) {
  const std::array<std::byte, 2> len{static_cast<std::byte>(msg.size() >> 8U),
                                     static_cast<std::byte>(msg.size() & 0xffU)};
  return fnv1a(msg, fnv1a(len, h));
}

// SHA-256 (FIPS 180-4), for the file digests of TESTING 5.4.
inline std::string sha256_hex(View data) {
  static constexpr std::array<std::uint32_t, 64> k{
      0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
      0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
      0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
      0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
      0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
      0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
      0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
      0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
  std::array<std::uint32_t, 8> h{0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                                 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
  const auto rotr = [](std::uint32_t x, unsigned n) { return (x >> n) | (x << (32U - n)); };
  Bytes m(data.begin(), data.end());
  m.push_back(std::byte{0x80});
  while (m.size() % 64 != 56) m.push_back(std::byte{0});
  const Bytes tail = Writer().uint(std::uint64_t{data.size()} * 8U, 8).take();
  m.insert(m.end(), tail.begin(), tail.end());
  for (std::size_t off = 0; off < m.size(); off += 64) {
    std::array<std::uint32_t, 64> w{};
    for (std::size_t i = 0; i < 16; ++i) w[i] = static_cast<std::uint32_t>(read_uint(m, off + 4 * i, 4));
    for (std::size_t i = 16; i < 64; ++i) {
      const std::uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3U);
      const std::uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10U);
      w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    std::array<std::uint32_t, 8> v = h;
    for (std::size_t i = 0; i < 64; ++i) {
      const std::uint32_t s1 = rotr(v[4], 6) ^ rotr(v[4], 11) ^ rotr(v[4], 25);
      const std::uint32_t t1 = v[7] + s1 + ((v[4] & v[5]) ^ (~v[4] & v[6])) + k[i] + w[i];
      const std::uint32_t s0 = rotr(v[0], 2) ^ rotr(v[0], 13) ^ rotr(v[0], 22);
      const std::uint32_t t2 = s0 + ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
      v = {t1 + t2, v[0], v[1], v[2], v[3] + t1, v[4], v[5], v[6]};
    }
    for (std::size_t i = 0; i < 8; ++i) h[i] += v[i];
  }
  std::string out;
  for (const std::uint32_t x : h) out += hex16(x).substr(8);
  return out;
}

}  // namespace irrtest
