// Seeded random numbers with the same sequence on every standard library.
#pragma once

#include <cstdint>
#include <cstdlib>
#include <random>
#include <string>

namespace irrtest {

class Rng {
 public:
  explicit Rng(std::uint64_t seed) : engine_(seed) {}
  std::uint64_t next() { return engine_(); }
  std::uint64_t below(std::uint64_t n) { return engine_() % n; }  // the bias does not matter here
  std::uint64_t between(std::uint64_t lo, std::uint64_t hi) { return lo + below(hi - lo + 1); }
  bool chance(std::uint64_t ppm) { return below(1'000'000) < ppm; }

 private:
  std::mt19937_64 engine_;
};

// Held-out seeds: IRR_SEED_BASE moves every seeded test to another range of seeds.
inline std::uint64_t seed_base() {
  const char* text = std::getenv("IRR_SEED_BASE");
  return text == nullptr ? 0 : std::stoull(text);
}

}  // namespace irrtest
