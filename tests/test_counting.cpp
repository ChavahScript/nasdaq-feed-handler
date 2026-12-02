// T2.36b: CountingConsumer, without sockets (Linux only, SPEC 6.6 and 12.5).
#include <gtest/gtest.h>

#include "irr/receiver.hpp"
#include "support/bytes.hpp"
#include "support/g1_table.hpp"

namespace irrtest {
namespace {

TEST(Counting, T2_36b_StreamHashOfG1) {
  const std::vector<Bytes> g1 = load_g1();
  irr::CountingConsumer c;
  EXPECT_EQ(hex16(c.reply_hash()), "cbf29ce484222325");
  for (std::size_t i = 0; i < g1.size(); ++i) {
    c.on_message(i + 1, g1[i]);
    EXPECT_EQ(hex16(c.reply_hash()), hex16(kG1.at(i).f)) << "message " << i + 1;
    EXPECT_EQ(c.messages(), i + 1);
  }
  EXPECT_EQ(c.reply_live(), 0U);
  EXPECT_EQ(c.rejects(), 0U);
}

// SPEC 6.6 for a message longer than 255 bytes: both length bytes are fed, high byte first. The
// expected value is FNV-1a over 01 2c and 300 bytes 0..299 mod 256, computed here.
TEST(Counting, T2_36b_LongMessage) {
  Bytes msg(300);
  for (std::size_t i = 0; i < msg.size(); ++i) msg[i] = static_cast<std::byte>(i & 0xffU);
  std::uint64_t f = 0xcbf29ce484222325U;
  const auto feed = [&f](std::uint64_t b) { f = (f ^ b) * 0x100000001b3U; };
  feed(0x01);
  feed(0x2c);
  for (const std::byte b : msg) feed(std::to_integer<std::uint64_t>(b));
  irr::CountingConsumer c;
  c.on_message(1, msg);
  EXPECT_EQ(hex16(c.reply_hash()), hex16(f));
  EXPECT_EQ(c.messages(), 1U);
}

}  // namespace
}  // namespace irrtest
