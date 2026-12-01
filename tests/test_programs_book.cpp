// T3.08, T3.16 to T3.18 for irr_book: SPEC 3, 7.7 and 15, TESTING 5.4 and 6.
#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "support/bytes.hpp"
#include "support/g1_table.hpp"
#include "support/ref_hash.hpp"
#include "support/run_program.hpp"

namespace irrtest {
namespace {

const std::string kProgram = IRR_BOOK_PROGRAM;

const std::string kG1Lines =
    "messages=22 unknown_types=0 live=0 H=0000000000000000 K=77c5a3f33ae52da9 V=0000000000000000\n"
    "rejects empty=0 bad_length=0 bad_field=0 zero_shares=1 unknown_ref=1 locate_mismatch=1 dup_ref=2 "
    "over_reduce=1\n"
    "types A=5 C=1 D=4 E=3 F=1 P=1 R=1 S=2 U=2 X=2\n"
    "referee exec_total=2 exec_best_price=1 exec_front=1 crossed=0\n";

// Three messages that no book rejects.
std::vector<Bytes> clean() {
  return {msg_system({0, 0, 10'800'000'000'000U}, 'O'), msg_add({}, 1, 'B', 100, 100000), msg_delete({}, 1)};
}
std::string first_line(const std::string& text) { return text.substr(0, text.find('\n')); }

TEST(BookProgram, T3_08_GoldenScript) {
  const Outcome o = run(kProgram, "", binary_file(load_g1()));
  EXPECT_EQ(o.exit_code, 2);
  EXPECT_EQ(o.out, "end=eof\n" + kG1Lines);
}

TEST(BookProgram, T3_16_Ends) {
  const Bytes whole = binary_file(clean());
  const Outcome eof = run(kProgram, "", whole);
  EXPECT_EQ(eof.exit_code, 0);
  EXPECT_EQ(first_line(eof.out), "end=eof");

  Bytes marker = whole;
  append_block(marker, {});
  const Outcome marked = run(kProgram, "", marker);
  EXPECT_EQ(marked.exit_code, 0);
  EXPECT_EQ(first_line(marked.out), "end=marker");

  Bytes in_length = whole;
  in_length.push_back(std::byte{0});
  const Outcome cut_length = run(kProgram, "", in_length);
  EXPECT_EQ(cut_length.exit_code, 4);
  EXPECT_EQ(first_line(cut_length.out), "end=truncated");

  Bytes in_message = whole;
  in_message.pop_back();
  const Outcome cut_message = run(kProgram, "", in_message);
  EXPECT_EQ(cut_message.exit_code, 4);
  EXPECT_EQ(first_line(cut_message.out), "end=truncated");
  EXPECT_NE(cut_message.out.find("messages=2 "), std::string::npos);

  for (const std::byte extra : {std::byte{0}, std::byte{0x41}}) {
    Bytes after = marker;
    after.push_back(extra);
    EXPECT_EQ(run(kProgram, "", after).exit_code, 3);
  }
  // Only the length, the message missing whole.
  Bytes bare = whole;
  bare.push_back(std::byte{0});
  bare.push_back(std::byte{5});
  EXPECT_EQ(run(kProgram, "", bare).exit_code, 4);
}

TEST(BookProgram, T3_16_EmptyInputs) {
  const Outcome nothing = run(kProgram, "", {});
  EXPECT_EQ(nothing.exit_code, 0);
  const std::vector<std::string> lines = lines_of(nothing.out);
  ASSERT_EQ(lines.size(), 5U);
  EXPECT_EQ(lines[0], "end=eof");
  EXPECT_EQ(lines[1], "messages=0 unknown_types=0 live=0 H=0000000000000000 K=0000000000000000 V=0000000000000000");
  EXPECT_EQ(lines[3].substr(0, 5), "types");
  const Outcome marker = run(kProgram, "", hex("00 00"));
  EXPECT_EQ(marker.exit_code, 0);
  EXPECT_EQ(first_line(marker.out), "end=marker");
}

TEST(BookProgram, PrecedenceOfExitCodes) {  // SPEC 15: the first of 3, 4, 6, 5, 2, 7
  Bytes truncated = binary_file(load_g1());
  truncated.pop_back();
  EXPECT_EQ(run(kProgram, "", truncated).exit_code, 4);
  Bytes trailing = binary_file(load_g1());
  append_block(trailing, {});
  trailing.push_back(std::byte{0});
  EXPECT_EQ(run(kProgram, "", trailing).exit_code, 3);
  Bytes marked = binary_file(load_g1());
  append_block(marked, {});
  EXPECT_EQ(run(kProgram, "", marked).out, "end=marker\n" + kG1Lines);
}

TEST(BookProgram, T3_17_LimitAndCheckpoints) {
  const Outcome o = run(kProgram, "--limit 10 --checkpoint 5", binary_file(load_g1()));
  EXPECT_EQ(o.exit_code, 0);
  std::vector<std::string> checkpoints;
  std::string rest;
  for (const std::string& line : lines_of(o.out)) {
    if (line.starts_with("checkpoint")) {
      checkpoints.push_back(line);
    } else {
      rest += line + "\n";
    }
  }
  const auto expected = [](std::size_t n) {
    const G1Row& r = kG1.at(n - 1);
    return "checkpoint n=" + std::to_string(n) + " live=" + std::to_string(r.live) + " H=" + hex16(r.h) +
           " K=" + hex16(r.k) + " V=" + hex16(r.v);
  };
  EXPECT_EQ(checkpoints, (std::vector<std::string>{expected(5), expected(10)}));
  EXPECT_EQ(rest,
            "end=limit\n"
            "messages=10 unknown_types=0 live=4 H=3b32a93effd3439d K=d550bf7067f0a8e3 V=fc8c0368f77657f6\n"
            "rejects empty=0 bad_length=0 bad_field=0 zero_shares=0 unknown_ref=0 locate_mismatch=0 dup_ref=0 "
            "over_reduce=0\n"
            "types A=3 C=1 E=1 F=1 R=1 S=1 U=1 X=1\n"
            "referee exec_total=1 exec_best_price=1 exec_front=1 crossed=0\n");
}

TEST(BookProgram, T3_18_HashLog) {
  const TempDir dir;
  const std::string log = dir.file("g1.hashlog");
  const Outcome o = run(kProgram, "--hashlog '" + log + "' --check-every 1", binary_file(load_g1()));
  EXPECT_EQ(o.exit_code, 2);
  EXPECT_EQ(o.out, "end=eof\n" + kG1Lines);
  const Bytes got = read_bytes(log);
  ASSERT_EQ(got.size(), 176U);
  Writer want;
  for (const G1Row& r : kG1) want.uint(r.h, 8);
  EXPECT_EQ(got, want.take());
  EXPECT_EQ(sha256_hex(got), "f6351de4759c90eef0f0ed3ad543ba79cfcef554ecd8711e6af004438e89b245");
}

TEST(BookProgram, UnknownTypesAndRejectsAreCounted) {  // SPEC 7.7
  const Outcome o = run(kProgram, "", binary_file({hex("7a"), hex("44 00"), msg_add({}, 1, 'b', 1, 1)}));
  EXPECT_EQ(o.exit_code, 2);
  const std::vector<std::string> lines = lines_of(o.out);
  ASSERT_EQ(lines.size(), 5U);
  EXPECT_TRUE(lines[1].starts_with("messages=3 unknown_types=1 live=0 H=0000000000000000 "));
  EXPECT_EQ(lines[2],
            "rejects empty=0 bad_length=1 bad_field=1 zero_shares=0 unknown_ref=0 locate_mismatch=0 dup_ref=0 "
            "over_reduce=0");
  EXPECT_EQ(lines[3], "types A=1 D=1");
}

TEST(BookProgram, RecordsLongerThan255Bytes) {  // SPEC 3: there is no maximum length
  for (const std::size_t size : {255U, 256U, 257U, 300U, 65'280U, 65'535U}) {
    const Bytes big(size, std::byte{'A'});
    const Outcome o = run(kProgram, "", binary_file({clean()[0], big, clean()[1], big, clean()[2]}));
    EXPECT_EQ(o.exit_code, 2) << size;
    EXPECT_TRUE(o.out.starts_with("end=eof\nmessages=5 unknown_types=0 live=0 ")) << size << o.out;
    EXPECT_NE(o.out.find("bad_length=2 "), std::string::npos) << size << o.out;
  }
}

// Records cross every boundary of the reader's buffer: 2.6 MB, lengths 38 to 1,035 in no regular order.
TEST(BookProgram, InputsLargerThanTheBuffer) {  // SPEC 3
  Bytes file;
  std::uint64_t h = 0;
  std::uint64_t bad = 0;
  constexpr std::uint64_t kAdds = 40'000;
  for (std::uint64_t ref = 1; ref <= kAdds; ++ref) {
    const auto price = static_cast<std::uint32_t>(10'000 + ref % 97);
    const auto shares = static_cast<std::uint32_t>(1 + ref % 1'009);
    append_block(file, msg_add({}, ref, ref % 2 == 0 ? 'B' : 'S', shares, price));
    h += ref_order(ref, price, shares, Hdr{}.locate, ref % 2 == 0 ? 'B' : 'S');
    if (ref % 37 == 0) {
      append_block(file, Bytes(100 + ref % 929, std::byte{'D'}));
      ++bad;
    }
  }
  ASSERT_GT(file.size(), std::size_t{2} << 20);
  const Outcome o = run(kProgram, "", file);
  EXPECT_EQ(o.exit_code, 2);
  EXPECT_TRUE(o.out.starts_with("end=eof\nmessages=" + std::to_string(kAdds + bad) + " unknown_types=0 live=" +
                                std::to_string(kAdds) + " H=" + hex16(h) + " ")) << o.out;
  EXPECT_NE(o.out.find("bad_length=" + std::to_string(bad) + " "), std::string::npos) << o.out;
}

TEST(BookProgram, DefaultCheckpointInterval) {  // SPEC 1: every 1,000,000 messages
  Bytes file;
  std::uint64_t k = 0;
  std::uint64_t k_at_checkpoint = 0;
  for (int n = 1; n <= 1'000'001; ++n) {
    append_block(file, hex("7a"));  // an unknown type: H stays 0 and K moves
    k = ref_mix64(k);
    if (n == 1'000'000) k_at_checkpoint = k;
  }
  const Outcome o = run(kProgram, "", file);
  EXPECT_EQ(o.exit_code, 0);
  EXPECT_TRUE(o.out.starts_with("checkpoint n=1000000 live=0 H=0000000000000000 K=" + hex16(k_at_checkpoint) +
                                " V=0000000000000000\nend=eof\nmessages=1000001 unknown_types=1000001 live=0 "
                                "H=0000000000000000 K=" + hex16(k) + " ")) << o.out;
}

TEST(BookProgram, WrongUsage) {  // SPEC 15: exit code 1
  EXPECT_EQ(run(kProgram, "--no-such-option", binary_file(clean())).exit_code, 1);
  EXPECT_EQ(run(kProgram, "--limit", binary_file(clean())).exit_code, 1);
  EXPECT_EQ(run(kProgram, "--limit ten", binary_file(clean())).exit_code, 1);
  // Both books take the same numbers: digits only, at most 2^63 - 1, and an interval is at least 1.
  for (const char* wrong : {"--limit +5", "--limit -1", "--limit ''", "--limit ' 5'", "--limit 9223372036854775808",
                            "--limit 18446744073709551615", "--limit 99999999999999999999", "--checkpoint 0", "--checkpoint 9223372036854775808",
                            "--check-every 0"}) {
    const Outcome o = run(kProgram, wrong, binary_file(clean()));
    EXPECT_EQ(o.exit_code, 1) << wrong;
    EXPECT_EQ(o.out, "") << wrong;
  }
  EXPECT_EQ(run(kProgram, "--limit 9223372036854775807 --checkpoint 9223372036854775807 --check-every 007",
                binary_file(clean())).exit_code, 0);
  EXPECT_EQ(run(kProgram, "--hashlog /no/such/directory/x", binary_file(clean())).exit_code, 1);
}

}  // namespace
}  // namespace irrtest
