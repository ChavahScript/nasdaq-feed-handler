// irr_count on constructed records (SPEC 3 and 15). The comparison with tools/count_types.py is in tools_test.py.
#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "support/bytes.hpp"
#include "support/run_program.hpp"

namespace irrtest {
namespace {

const std::string kProgram = IRR_COUNT_PROGRAM;

std::string without_status(const std::string& text) {
  std::string out;
  int status_lines = 0;
  for (const std::string& line : lines_of(text)) {
    if (line.starts_with("status ")) {
      ++status_lines;
    } else {
      out += line + "\n";
    }
  }
  EXPECT_EQ(status_lines, 1);
  return out;
}

TEST(CountProgram, GoldenScript) {
  const Outcome o = run(kProgram, "", binary_file(load_g1()));
  EXPECT_EQ(o.exit_code, 0);  // every message parses; book rejects are not parse rejects
  EXPECT_EQ(without_status(o.out),
            "end=eof\nmessages=22\n"
            "type A length 36 count 5\ntype C length 36 count 1\ntype D length 19 count 4\n"
            "type E length 31 count 3\ntype F length 40 count 1\ntype P length 44 count 1\n"
            "type R length 39 count 1\ntype S length 12 count 2\ntype U length 35 count 2\n"
            "type X length 23 count 2\n");
}

TEST(CountProgram, LengthComesFromTheFile) {
  const Outcome o = run(kProgram, "", binary_file({hex("44 00"), hex("44"), msg_delete({}, 1), hex("68 01 02")}));
  EXPECT_EQ(without_status(o.out),
            "end=eof\nmessages=4\ntype D length 1 count 1\ntype D length 2 count 1\ntype D length 19 count 1\n"
            "type h length 3 count 1\n");
}

TEST(CountProgram, LimitAndEnds) {
  EXPECT_TRUE(run(kProgram, "--limit 3", binary_file(load_g1())).out.find("messages=3\n") != std::string::npos);
  Bytes file = binary_file(load_g1());
  Bytes marker = file;
  append_block(marker, {});
  EXPECT_TRUE(run(kProgram, "", marker).out.starts_with("end=marker\n"));
  marker.push_back(std::byte{1});
  EXPECT_EQ(run(kProgram, "", marker).exit_code, 3);
  file.pop_back();
  const Outcome cut = run(kProgram, "", file);
  EXPECT_EQ(cut.exit_code, 4);
  EXPECT_TRUE(cut.out.starts_with("end=truncated\nmessages=21\n"));
  EXPECT_EQ(run(kProgram, "--what", {}).exit_code, 1);
}

}  // namespace
}  // namespace irrtest
