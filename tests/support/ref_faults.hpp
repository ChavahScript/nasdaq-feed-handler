// Seeded faults written a second time, from SPEC 14.4 only.
#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "support/ref_hash.hpp"

namespace irrtest {

struct RefFaultCfg {
  std::uint64_t seed = 42;
  std::array<std::uint32_t, 2> drop{}, dup{}, delay{};
  std::uint32_t max_delay = 0;
  bool disjoint = false;
};

struct RefFault {
  bool drop = false;
  bool dup = false;
  std::uint32_t delay = 0;
};

inline std::uint64_t ref_fault_r(std::uint64_t seed, std::uint32_t line, std::uint32_t kind, std::uint64_t i) {
  return ref_mix64(ref_mix64(ref_mix64(seed) ^ (std::uint64_t{line} * 256U + kind)) ^ i);
}
inline std::uint64_t ref_threshold(std::uint32_t ppm) { return (std::uint64_t{ppm} << 32U) / 1'000'000U; }

inline RefFault ref_fault(const RefFaultCfg& c, std::uint32_t line, std::uint64_t i) {
  const auto hit = [&](std::uint32_t l, std::uint32_t kind, std::uint32_t ppm) {
    return (ref_fault_r(c.seed, l, kind, i) >> 32U) < ref_threshold(ppm);
  };
  RefFault f;
  f.drop = hit(line, 1, c.drop[line]);
  if (c.disjoint && line == 1 && hit(0, 1, c.drop[0])) f.drop = false;
  if (f.drop) return f;
  f.dup = hit(line, 2, c.dup[line]);
  if (c.max_delay > 0 && hit(line, 3, c.delay[line])) {
    const std::uint64_t low = ref_fault_r(c.seed, line, 3, i) & 0xffffffffU;
    f.delay = 1 + static_cast<std::uint32_t>(low % c.max_delay);
  }
  return f;
}

// Every send of packets 0 to n-1 on one line, by keeping the held packets in a list. The plan functions
// under test keep no state, so this is a different way to the same answer. The last entry is the flush.
inline std::vector<std::vector<std::uint64_t>> ref_fault_sends(const RefFaultCfg& c, std::uint32_t line,
                                                               std::uint64_t n) {
  struct Held {
    std::uint64_t index, release;
    bool dup;
  };
  std::vector<Held> held;
  std::vector<std::vector<std::uint64_t>> out;
  for (std::uint64_t i = 0; i < n; ++i) {
    std::vector<std::uint64_t> now;
    const RefFault f = ref_fault(c, line, i);
    if (!f.drop && f.delay == 0) {
      now.push_back(i);
      if (f.dup) now.push_back(i);
    }
    std::vector<Held> still;
    for (const Held& h : held) {
      if (h.release != i) {
        still.push_back(h);
        continue;
      }
      now.push_back(h.index);
      if (h.dup) now.push_back(h.index);
    }
    held = still;
    if (!f.drop && f.delay > 0) held.push_back({i, i + f.delay, f.dup});
    out.push_back(now);
  }
  std::vector<std::uint64_t> flush;
  for (const Held& h : held) {
    flush.push_back(h.index);
    if (h.dup) flush.push_back(h.index);
  }
  out.push_back(flush);
  return out;
}

}  // namespace irrtest
