// The helpers of the tests, checked against vectors that do not come from this project's code:
// SPEC 6.1, 6.2, 6.6 and 14.4, TESTING 5.4, and the published SHA-256 value of "abc".
#include <gtest/gtest.h>

#include <algorithm>
#include <string>

#include "support/bytes.hpp"
#include "support/ref_faults.hpp"
#include "support/ref_hash.hpp"

namespace irrtest {
namespace {

Bytes ascii(std::string_view s) {
  Writer w;
  for (const char c : s) w.chr(c);
  return w.take();
}

TEST(Support, Sha256KnownValue) {
  EXPECT_EQ(sha256_hex(ascii("abc")), "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
  EXPECT_EQ(sha256_hex({}), "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
}

TEST(Support, MixAndContributionVectors) {  // SPEC 6.1, 6.2
  EXPECT_EQ(hex16(ref_mix64(0)), "e220a8397b1dcdaf");
  EXPECT_EQ(hex16(ref_mix64(1)), "910a2dec89025cc1");
  EXPECT_EQ(hex16(ref_mix64(0x8000000000000000U)), "481ec0a212a9f3db");
  EXPECT_EQ(hex16(ref_mix64(0xffffffffffffffffU)), "e4d971771b652c20");
  EXPECT_EQ(hex16(ref_order(1001, 100000, 500, 7, 'B')), "25198a2c82ce2046");
  EXPECT_EQ(hex16(ref_order(0x8000000000000001U, 2000000000U, 2147483649U, 65534, 'S')), "4f127c5c4a5f341e");
}

TEST(Support, Fnv1aRfcVectors) {  // SPEC 6.6
  EXPECT_EQ(hex16(fnv1a({})), "cbf29ce484222325");
  EXPECT_EQ(hex16(fnv1a(ascii("a"))), "af63dc4c8601ec8c");
  EXPECT_EQ(hex16(fnv1a(ascii("foobar"))), "85944171f73967e8");
}

TEST(Support, G1FilesHaveThePublishedDigests) {  // TESTING 5.4
  Bytes file = binary_file(load_g1());
  EXPECT_EQ(file.size(), 692U);
  EXPECT_EQ(sha256_hex(file), "cfc32cc8663ca8a0ce96e5ddc42530e568a094c53adfa1e311a34325cfc221f9");
  append_block(file, {});
  EXPECT_EQ(file.size(), 694U);
  EXPECT_EQ(sha256_hex(file), "b64fcbe8daa01477ea492195a25ce7b29f59ac981c702641034fa18e50c35528");
}

TEST(Support, EncodersRebuildG1) {  // TESTING 5.1 against the encoders of SPEC 4.4
  const std::vector<Bytes> g1 = load_g1();
  constexpr std::uint64_t t = 34'200'000'000'000U;
  EXPECT_EQ(msg_add({7, 0, t + 1}, 1001, 'B', 500, 100000), g1[2]);
  EXPECT_EQ(msg_add_mpid({7, 0, t + 3}, 1003, 'S', 200, 100500), g1[4]);
  EXPECT_EQ(msg_exec({7, 2, t + 5}, 1001, 200, 5001), g1[6]);
  EXPECT_EQ(msg_exec_price({7, 2, t + 6}, 1003, 50, 100400, 'Y', 5002), g1[7]);
  EXPECT_EQ(msg_cancel({7, 0, t + 7}, 1002, 100), g1[8]);
  EXPECT_EQ(msg_replace({7, 0, t + 8}, 1002, 1005, 400, 100100), g1[9]);
  EXPECT_EQ(msg_delete({7, 0, t + 18}, 1003), g1[19]);
  EXPECT_EQ(msg_system({0, 0, 10'800'000'000'000U}, 'O'), g1[0]);
}

TEST(Support, FaultRandomValues) {  // SPEC 14.4, the table of r values
  struct Row {
    std::uint32_t line, kind;
    std::uint64_t r0, r1, r2;
  };
  constexpr std::array<Row, 6> rows{{
      {0, 1, 0x93be8420bb55b94cU, 0x56f806fa1c91f122U, 0xf4269628263f4c12U},
      {0, 2, 0x0684a9e565657c2eU, 0xcb3f606839ee90d6U, 0x24238d209b85ec32U},
      {0, 3, 0x2ce02c4ee4d2ea09U, 0x5d396f908f79bb0bU, 0xeaa5c89fd05ab3eeU},
      {1, 1, 0xa66db9f524849d5aU, 0x79b817f95be2b6b5U, 0x2550534af116e4e6U},
      {1, 2, 0x545c1706c98626b7U, 0xf01e0793b85af1a5U, 0x738a2daacc39e92dU},
      {1, 3, 0xb1af92bb5f2db708U, 0x4953a98e8b7c9e00U, 0xd4bff9fea9bc48faU},
  }};
  for (const Row& row : rows) {
    EXPECT_EQ(hex16(ref_fault_r(42, row.line, row.kind, 0)), hex16(row.r0));
    EXPECT_EQ(hex16(ref_fault_r(42, row.line, row.kind, 1)), hex16(row.r1));
    EXPECT_EQ(hex16(ref_fault_r(42, row.line, row.kind, 2)), hex16(row.r2));
  }
  EXPECT_EQ(ref_threshold(0), 0U);
  EXPECT_EQ(ref_threshold(1'000), 4294967U);
  EXPECT_EQ(ref_threshold(10'000), 42949672U);
  EXPECT_EQ(ref_threshold(50'000), 214748364U);
  EXPECT_EQ(ref_threshold(100'000), 429496729U);
  EXPECT_EQ(ref_threshold(999'999), 4294963001U);
}

}  // namespace
}  // namespace irrtest
