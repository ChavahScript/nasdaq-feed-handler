# Plan

Milestones, what makes each one done, and what is left out. What each part must do is in [SPEC.md](SPEC.md); test names such as T1.03 and S4 are in [TESTING.md](TESTING.md).

A box is ticked only when a command has shown it on the commit named in [../LOG.md](../LOG.md). CI ran on GitHub Actions and passed on commit `96d7039` (run 46784217553) and on `df741c2` (run 46789047091), both in [ci.txt](../results/ci.txt); a box that says "in CI" names the run, and the line under it says what passed where.

## 1. Order

| Milestone | What exists at the end | Stop line | State |
|---|---|---|---|
| M0 | toolchain checked, data fetched, empty repository with CI | | done, except the box for CI on an empty repository: CI first ran on the full code |
| M1 | C++20 parser, byte vectors, fuzzing in CI | 1 | built, shown locally and in CI; no tag (rule 1) |
| M2 | MoldUDP64, arbiter, queue, receiver threads on Linux, C replay core part 1 | 2 | built, shown locally and in CI; no tag (rule 1) |
| M3 | C++ book and Java 21 book compared after every message of one BX day, offline and over UDP with seeded loss | 3 | built, shown locally and in CI; no tag (rule 1); 1.5 more hours of `fuzz_itch` are open |
| M4 | an Ethernet board as sender | 4 | designed, not built |
| M5 | fast book | | designed, not built |

Rules:

1. A stop line is a tag (`stop-1`, `stop-2`, `stop-3`) on a public commit with green CI and every box of its list ticked. Stop lines are tagged in order. The repository is private on Dec 1, 2026, and only the owner makes it public, so no stop line is tagged yet.
2. If work stops, it stops at the last stop line, and the documents say what is true there. A smaller true thing beats a larger half-built one.
3. M4 and M5 do not start before stop line 3.

## 2. M0: machine and repository

- [x] `cmake --version`, `ninja --version` and `java -version` print the versions recorded in [DATA.md](DATA.md) section 6.
- [x] LLVM's own clang links a trivial target with `-fsanitize=fuzzer`.
- [x] `data/20191230.BX_ITCH_50.gz` is 390,561,039 bytes, `gzip -t` passes, and its SHA-256 is written in DATA.md.
- [ ] CI is green on an empty repository (configure and zero tests).
  Not done in this order: the first CI run was on the full code (run 46748324831 on `a662649`, cancelled by the next push while `differential` ran; the other 13 jobs passed). Run 46749907615 on `c0f24ad` passed.
- [x] Two network namespaces joined by a veth pair pass one multicast datagram, in a Linux container and in CI.
  Container: yes (`scripts/linux.sh --privileged scripts/e2e_netns.sh --suite`). CI: job `e2e`, 7 of 7 cases with the GCC build and 7 of 7 with the TSan build (run 46784217553).

## 3. M1: parser (stop line 1)

Tasks: `message_length` and `parse` (SPEC 5); test vectors; fuzz target and seeds; sanitizer presets and CI jobs; `irr_count` and `tools/count_types.py`.

- [ ] T1.01 to T1.23 pass in Debug and under ASan and UBSan, on GCC and Clang in CI.
  Local: pass with Apple clang 21, GCC 15.2 and Clang 21.1.8 ([tests-mac](../results/tests-mac.txt), [tests-linux](../results/tests-linux.txt)). CI (run 46784217553): Debug with GCC 15.2 and Clang 22.1, ASan and UBSan with Clang 22.1, 170 unit tests each. Open: ASan and UBSan with GCC; no preset builds the unit tests that way (job `replay-c` does it for the C tests only).
- [x] `fuzz_itch` ran 30 minutes locally and 60 seconds in CI; executions, coverage and findings are in LOG.md.
  Local: 1,801 s, 709,197,755 executions, no finding. CI: 61 s, 14,942,225 executions, no finding (run 46784217553, [ci.txt](../results/ci.txt)).
- [x] For the whole day, `irr_count` and `count_types.py` print the same counts by type, with 0 for every status other than `Ok` (or the difference is explained).

True at stop line 1: a C++20 parser for a real exchange format, tested from constructed byte vectors, fuzzed under two sanitizers in CI. Not true: order book, networking, threads.

## 4. M2: receiver and threads (stop line 2)

Tasks: MoldUDP64 decoder (SPEC 9); arbiter (10); bounded queue (11); receiver (12, 13); replay core part 1 in C (14.1 to 14.4); `irr_send`, network-namespace script, `predict_faults.py`, TSan and arm64 jobs.

- [x] T2.01 to T2.40 pass; `ctest -L threads` is clean under TSan on x86-64 and on arm64. T4.03 (host digest) passes.
  arm64: on macOS, in the Linux image and in CI (`tsan-arm`). x86-64: in CI (`tsan`, with the planted race T2.28 reported). T2.40: CI job `e2e`. All in run 46784217553.
  T2.41 to T2.54 (the receiver on loopback multicast, added by the code review on Dec 1): pass in the five Linux presets of the image ([tests-linux](../results/tests-linux.txt)); in CI, T2.41 to T2.54 as they were at `df741c2` passed in `gcc`, `clang`, `asan-ubsan`, `tsan` and `tsan-arm` (run 46789047091, [ci.txt](../results/ci.txt)).
- [x] Lossless run of 1,000,000 messages over multicast between two network namespaces: F equals F of the file prefix.
- [x] Disjoint loss (seed 42, 1 percent on each line, copies 0.5 percent, delays 0.5 percent up to 4): zero gaps, same F.
- [x] Independent loss (same seed and rates): the messages reported missing are exactly those of the packets `predict_faults.py` lists as dropped on both lines (compared as a set of sequence numbers).
- [x] SIGINT ends the program within 1 second, with counters printed, under TSan.

True at stop line 2: multithreaded C++20 on Linux, UDP multicast sockets, gap repair from a second simulated line, TSan clean; a C module with tests. Not true: order book, Java, physical network, latency.

## 5. M3: two books (stop line 3)

Tasks: C++ book with H, K, V and the referee counters (SPEC 6, 7); Java book, written without reading the C++ (8); differential harness and planted bugs; replay core part 2 in C (14.5, 14.6); whole day offline and over UDP; outside checks O2 and O3.

- [x] T3.01 to T3.36 pass in CI, C++ and Java. T3.37 to T3.40 are done locally and logged.
  All of them locally. CI (run 46784217553): the unit tests, Java 89, T3.28 and T3.29 with 1,000 flows each, T3.30 with 24 of 24 planted bugs, T3.36 in `e2e`.
- [x] Every planted bug in TESTING section 8 makes the comparison fail at the message listed there.
- [x] Whole day offline: `cmp build/cpp.hashlog build/java.hashlog` prints nothing; both programs print the same lines; 29,156,757 messages, 0 mismatches.
- [x] Whole day over UDP with disjoint loss: the receiver's hash log is identical to Java's.
- [x] Whole day with independent loss: the missing sequence numbers equal the prediction; the sticky flag is set; no claim of agreement after the first gap.
- [x] Volume by tape compared with Cboe's published figures, difference explained.
- [ ] `fuzz_itch` 4 hours in total, `fuzz_mold`, `fuzz_arbiter` and `fuzz_book` as TESTING section 7 says, all logged.
  30 minutes each at `a662649` (LOG.md); then `fuzz_itch` and `fuzz_book` 2 hours more each at `96d7039` ([fuzz.json](../results/fuzz.json)), 0 findings, so `fuzz_itch` has 2.5 of its 4 hours. Its coverage (172 edges) did not grow in either run, so the rest was cut first, as section 7 allows.
- [x] The results table in the README is filled by commands.

True at stop line 3: the first sentence of the README. Not true: embedded, firmware, latency, performance.

After the release: the third-party book (O4), one line in the results.

Added after the stop line: a third book in Rust, written from the specification (SPEC 8.1), compared with both others over the whole day (`scripts/rust_book.sh`, [rust-book](../results/rust-book.json)).

## 6. M4 and M5: designed, not built

| Part | Design | What would make it done |
|---|---|---|
| M4, Ethernet board as sender (stop line 4) | SPEC 16, with an alternative in 17 | T4.01 to T4.16; the five rig checks of SPEC 16.8 with their numbers; MEASUREMENT section 6 filled |
| M5, fast book | SPEC 18 | every book test, the same whole-day hash log, counters before and after each change on one named machine |

No board is ordered, no firmware exists, and no latency is measured.

## 7. What to cut first

1. Copies and delays in the fault model (loss stays).
2. The `--threads 1` mode.
3. The third-party book run (O4).
4. Fuzzing time (not the targets).

Never cut: byte vectors from the specification, the arbiter under seeded loss, the Java book compared after every message for a whole day, ASan, UBSan and TSan, the planted bugs.

## 8. Risks

| Risk | Sign | Guard |
|---|---|---|
| The two books share a misreading | they agree and both are wrong | referee counters, Cboe volume, third-party book; never "proved correct" |
| Tests repeat the code's mistake | a planted bug passes | tests come from the specification only; planted bugs; held-out seeds |
| Data terms | the sample pages print none | code and checksums only; no message bytes in the repository, corpus or captures |
| The sample file disappears | download fails | PSX or another BX day are fallbacks ([DATA.md](DATA.md)) |
| Multicast refuses to work in a container | routes and joins | two namespaces and `tcpdump` first; SPEC 12.1 lists the options that matter; CI as the second place |
| TSan reports nothing because the test does not race | green but worthless | T2.28 plants a race and must be caught |
| Disk fills up | less than 8 GiB free | stream the data; delete hash logs after recording their SHA-256 |
| Overclaiming | "low latency", "wire-to-book", "redundant feeds" | the word list in [MEASUREMENT.md](MEASUREMENT.md) section 9 |

## 9. Not done

| What | Why | Where it is described |
|---|---|---|
| Ethernet board, firmware, FreeRTOS tasks | designed, not built; needs hardware | SPEC 16, TESTING 11 |
| Ethernet driver route | designed, not built | SPEC 17 |
| Fast book, hardware counters | designed, not built | SPEC 18 |
| Every latency number (Q4 to Q6) | needs the board and a Linux machine with a wired port; runs in containers are functional only | MEASUREMENT 6 |
| A separate Linux machine for the network part | optional; namespaces in a container and in CI replace it | SPEC 2 |
| Reading Nasdaq's and Cboe's general terms | needs a person | DATA 1 and 3 |
| What a replacement does to queue priority on BX | the rulebook refused a script; needs a person with a browser | SPEC 7.4 |
| A line-by-line reading of the specification and the code by a person | to do | |
| ASan and UBSan with GCC for the C++ unit tests | no preset builds them that way; ASan and UBSan with Clang run on the Mac, in the Linux image and in CI | TESTING 2 |
| `fuzz_itch` for 4 hours in total | 2.5 hours were run (30 minutes, then 2 hours); its coverage stopped growing within seconds | TESTING 7 |
| The third-party book (O4) | after the release | TESTING 9 |
| An open-loop or overloaded whole-day run | the runs are closed loop (window 64), so the queue never held more than 64 of its 1,024 batches and the kernel dropped nothing. The full queue was exercised with `--queue 1` on 50,000 synthetic messages. With `--queue 1 --pace window:1000` the kernel dropped 45,977 datagrams and the missing set was larger than the prediction, as it must be; this is kept in LOG.md. Repeated 4 times with the receiver of `1ead37f` (and 3 times with that of `96d7039`): every datagram of both lines was received or counted as a kernel drop, `late` was 0, and 20,307 to 20,603 of the 50,000 messages were reported missing where 5 were predicted. Overload is described in SPEC 11 and the README; nothing repairs it | TESTING 10 |
| The rules for rejects, `Q`, `B`, non-printable `C` and header-only types that the day does not hold | constructed inputs only: the recorded day has none | TESTING 5, 6 |
| Mutants of the sender and the Java book | not covered by `tools/mutants.py`; the end-to-end runs and the differential runs stand in. The receiver is covered in the Linux image since Dec 1, 2026 ([mutants-receiver](../results/mutants-receiver.json)) | TESTING 8 |
| Pinning (`--cpu-reader`, `--cpu-book`) and `--spin-us` | parsed, not measured; they serve timing runs | SPEC 15 |

## 10. Definition of done for the project

A fresh clone passes every test that needs no data with the commands of the README; the data is fetched with one command, two programs run and `cmp` prints nothing; one table gives the machine, the numbers and the command behind each.
