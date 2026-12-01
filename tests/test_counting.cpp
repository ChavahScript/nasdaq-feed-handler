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
  }
  EXPECT_EQ(c.reply_live(), 0U);
  EXPECT_EQ(c.rejects(), 0U);
}

}  // namespace
}  // namespace irrtest
