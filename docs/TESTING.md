# Testing

What is tested, with which inputs, and what must come out. Rules are in [SPEC.md](SPEC.md). Milestones are in [PLAN.md](PLAN.md). Numbers and wording are in [MEASUREMENT.md](MEASUREMENT.md).

Tests are written from this file and SPEC.md **only**, before the code is seen or without reading it. Expected values come from here and are never taken from a run of the code under test.

## 1. How tests are organised

| Directory | Tool | Covers |
|---|---|---|
| `tests/` | GoogleTest v1.18.0 (needs C++17 or later; fetched by CMake with a pinned SHA-256) | parser, decoder, arbiter, queue, book, the C replay core through `extern "C"`, and the receiver over loopback multicast (Linux only) |
| `java/test/` | JUnit 5, console launcher 1.14.5 | Java book |
| `fuzz/` | libFuzzer, Clang only (Homebrew LLVM on the Mac, Ubuntu clang elsewhere; Apple clang cannot link it) | `fuzz_itch`, `fuzz_mold`, `fuzz_arbiter`, `fuzz_book` |
| `tests/data/` | constructed vectors from this file | never a byte from the Nasdaq file |
| `scripts/e2e_netns.sh` | Linux, sudo | real multicast between two network namespaces |

Module switch: CMake adds a test target only when the module's header exists. Tests may therefore be in the tree before the module: CI stays green without it and turns red as soon as a half-finished module is committed. A module is merged into `main` only when its tests are green, without squashing.

Labels: `unit`, `threads` (built with TSan too), `e2e`, `local` (needs the data file; never runs in CI), `board` (needs hardware; none is built).

Commands:

```sh
# Mac, Apple clang (no libFuzzer)
cmake --preset mac-debug && cmake --build --preset mac-debug && ctest --preset mac-debug
cmake --preset mac-asan  && cmake --build --preset mac-asan  && ctest --preset mac-asan
cmake --preset mac-tsan  && cmake --build --preset mac-tsan  && ctest --preset mac-tsan -L threads
# Mac, fuzzing with Homebrew LLVM (/opt/homebrew/opt/llvm/bin/clang++)
cmake --preset mac-fuzz && cmake --build --preset mac-fuzz
mkdir -p fuzz/corpus/itch       # git-ignored, so a fresh clone lacks it, and libFuzzer exits with 1 if it is missing
build/mac-fuzz/fuzz/fuzz_itch -max_total_time=1800 -print_final_stats=1 fuzz/corpus/itch fuzz/seeds/itch
# Linux
cmake --preset linux-gcc && cmake --build --preset linux-gcc && ctest --preset linux-gcc
sudo scripts/e2e_netns.sh --mode disjoint --seed 42
# Java
scripts/java_build.sh && scripts/java_test.sh
```

Presets (`CMakePresets.json`): `mac-debug`, `mac-release`, `mac-asan` (ASan and UBSan), `mac-tsan`, `mac-fuzz`, `linux-gcc`, `linux-clang`, `linux-asan`, `linux-tsan`, `linux-fuzz`, `linux-release`. Warnings in all of them: `-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow -Werror`. Sanitizer presets add `-fno-sanitize-recover=all`.

## 2. CI

GitHub Actions on a pinned image, `ubuntu-26.04` (on Nov 30, 2026 it holds GCC 15.2, Clang 20.1.8, 21.1.8 and 22.1.2, CMake 4.5.1, Ninja 1.13.2, Java 21.0.13: [image list](https://github.com/actions/runner-images/blob/main/images/ubuntu/Ubuntu2604-Readme.md)). `ubuntu-latest` is not used, because it moves. Action versions are pinned by commit hash; on Nov 30, 2026 the current majors were `actions/checkout@v7`, `actions/setup-java@v6`, `actions/cache@v6`, `actions/upload-artifact@v7` (`CHECK:` at scaffold time).

| Job | Compiler | Runs | From |
|---|---|---|---|
| `gcc` | GCC 15 | build, all `unit` tests | M0 |
| `clang` | Clang 22 | build, all `unit` tests | M0 |
| `asan-ubsan` | Clang 22 | all `unit` tests | M1 |
| `fuzz-smoke` | Clang 22 | each fuzz target 60 s on the committed seeds; upload any crash | M1 |
| `tsan` | Clang 22 | `threads` tests, and the planted race T2.28 | M2 |
| `tsan-arm` | Clang on `ubuntu-26.04-arm` | `threads` tests on a weakly ordered CPU | M2 |
| `replay-c` | GCC and Clang, C11 | C tests, ASan and UBSan | M2 |
| `e2e` | GCC 15 | T2.40, then T3.36 (passwordless sudo is available on the runner) | M2 |
| `java` | JDK 21 | `javac -Xlint:all -Werror`, JUnit | M3 |
| `rust` | rustc 1.100.0 | `cargo build`, `cargo test`, `cargo clippy -D warnings`, `cargo fmt --check` on `rust/` | after M3 |
| `differential` | both | T3.28 to T3.30 | M3 |
| `firmware` | `gcc-arm-none-eabi` from Ubuntu | cross-compile, print sizes | M4, designed, not built |

Rules: a red job on `main` is fixed or reverted the same day. No `continue-on-error`, no skipped test without an issue that says why. The data file is never downloaded in CI.

## 3. M1: parser

Inputs are the vectors of [SPEC.md](SPEC.md) 5.4. "Status" is the `ParseStatus`.

| Test | Input | Expected |
|---|---|---|
| T1.01 to T1.12 | the vectors for `S` `R` `A` `F` `E` `C` `X` `D` `U` `P` `Q` `B`, in that order | `Ok`, every field as listed |
| T1.13 | the 11 header-only types by the rule in 5.4 | `Ok`, `Other`, locate 258, tracking 772, timestamp 5523445909770, the type byte |
| T1.14 | for each of the 23 types: the right length minus 1 and plus 1 | `BadLength` (46 cases) |
| T1.15 | zero bytes | `Empty` |
| T1.16 | each of the 233 other type bytes, at lengths 1, 12 and 36 | `UnknownType` (699 cases) |
| T1.17 | the `A` and `F` vectors with side byte 00, 20, 62 (`b`), 73 (`s`), ff | `BadField` |
| T1.18 | the `C` vector with printable byte 00, 79 (`y`), 6e (`n`), ff | `BadField` |
| T1.19 | the all-ones Add; the high-bits Add | both `Ok`. All ones: locate 65535, reference 18446744073709551615, shares and price 4294967295. High bits: locate 65534, reference 9223372036854775809, shares 2147483649, price 2000000000 |
| T1.20 | T1.01 to T1.12 with the message at offsets 1 to 7 of a buffer | same results; UBSan silent |
| T1.21 | every vector, and every shorter prefix of it, in a heap block of exactly that size, under ASan | full vector `Ok`; no prefix is `Ok`; ASan silent |
| T1.22 | 100,000 random events for each of the 12 decoded types (SPEC 4.3): encode with the test helper, parse | equal fields. And for every failing status `out` is unchanged |
| T1.23 | `fuzz_itch`, 60 s | no finding |
| T1.24 `local` | `fuzz_itch`, 30 minutes (M1), 4 hours in total by stop line 3 | no finding; executions, coverage and corpus size logged |
| T1.25 `local` | first 1,000,000 messages: `irr_count` and `tools/count_types.py` (`--limit 1000000`) | identical lines, the `status` line aside |
| T1.26 `local` | the whole day | identical; `Empty`, `UnknownType`, `BadLength`, `BadField` all 0, or explained |

Property behind T1.23: for any bytes, `parse` returns one of five statuses; `Ok` implies the size equals `message_length(type)`; parsing twice gives the same result; parsing a copy at another alignment gives the same result.

## 4. M2: packets, arbiter, queue, C core, end to end

### 4.1 Decoder

| Test | Input | Expected |
|---|---|---|
| T2.01 | heartbeat vector (SPEC 9.4) | `Ok`, Heartbeat, sequence 23, count 0, no blocks |
| T2.02 | end-of-session vector | `Ok`, EndOfSession, sequence 23, no blocks |
| T2.03 | data vector | `Ok`, Data, session `IRRTEST001`, sequence 19, count 2, 42 block bytes; first block 19 bytes starting `44 ff fe` |
| T2.04 | 0 bytes; 19 bytes | `TooShort` |
| T2.05 | every prefix of the data vector from 20 to 61 bytes | `Truncated` |
| T2.06 | data vector plus one byte; count set to 1; count set to 3 | `Trailing`; `Trailing`; `Truncated` |
| T2.07 | heartbeat plus one byte; end of session plus one byte | `Trailing` |
| T2.08 | count 1, block `00 00` | `Ok`, one message of 0 bytes |
| T2.09 | sequence 2^64 - 1, count 1, one valid block | `Ok` |
| T2.10 | `fuzz_mold`, 60 s | no finding; `Ok` implies 20 + the sum of (2 + length) equals the datagram size |

### 4.2 Arbiter scenarios

Notation: `A(1,3)@0` is a data packet on line A with first sequence 1 and 3 messages, at 0 ms. `A hb 10` is a heartbeat, `A end 3` an end of session. Defaults: start 1, timeout 50 ms, 256 pending, session `S`. Counters not listed are 0 (`runs`, `messages`, `gaps` and `missing` aside).

| Test | Name | Input | Expected events, in order | Counters | `next` |
|---|---|---|---|---|---|
| T2.11 S1 | lossless | A(1,3)@0, B(1,3)@0, A(4,2)@1, B(4,2)@1 | run 1-3; run 4-5 | dup 2 | 6 |
| T2.12 S2 | A loses 4-5, B has it first | A(1,3), B(1,3), B(4,2), A(6,1), B(6,1) | run 1-3; run 4-5; run 6-6 | dup 2 | 7 |
| T2.13 S3 | A loses 4-5, B later | A(1,3)@0, A(6,1)@1, B(1,3)@2, B(4,2)@3, B(6,1)@4 | run 1-3; run 4-5; run 6-6 | dup 2 | 7 |
| T2.14 S4 | start 1001, late but in time | B(1005,16)@0, A(1011,5)@1, A(1001,4)@2 | run 1001-1004; run 1005-1020 | pending_superseded 1 | 1021 |
| T2.15 S5 | start 1001, timeout first | B(1005,16)@0, A(1011,5)@1, tick 49, tick 50, A(1001,4)@60 | gap 1001-1004; run 1005-1020 | pending_superseded 1, late 1 | 1021 |
| T2.16 S6 | partial overlap | A(1,3), B(2,4) | run 1-3; run 4-5 | partial 1 | 6 |
| T2.17 S7 | reorder on one line | A(1,2), A(5,2), A(3,2), B(1,6) | run 1-2; run 3-4; run 5-6 | dup 1 | 7 |
| T2.18 S8 | heartbeat shows tail loss | A(1,2)@0, A hb 10 @1, tick 30, tick 51 | run 1-2; gap 3-9 | heartbeats 1 | 10 |
| T2.19 S9 | end of session | A(1,2), A end 3, B(1,2), B end 3 | run 1-2; end 3 | after_end 2 | 3 |
| T2.20 S10 | end with a tail gap partly repaired | A(1,2)@0, A end 5 @1, B(3,1)@2, tick 52, tick 101 | run 1-2; run 3-3; gap 4-4; end 5 | | 5 |
| T2.21 S11 | pending overflow, max_pending 3 | A(1,1), A(3,1), A(4,1), A(5,1), A(6,1) | run 1-1; gap 2-2; run 3-3; run 4-4; run 5-5; run 6-6 | overflow 1 | 7 |
| T2.22 S12 | wrong session | A(1,2), B(1,2) session `T`, B(3,2) session `T`, A(3,2) | run 1-2; run 3-4 | wrong_session 2 | 5 |
| T2.23 S13 | late join repaired | A(5,2)@0, tick 49, B(1,4)@49 | run 1-4; run 5-6 | | 7 |
| T2.24 S14 | two gaps, the timer restarts | A(1,1)@0, A(3,1)@1, A(5,1)@2, B(2,1)@40, tick 60, tick 90 | run 1-1; run 2-2; run 3-3; gap 4-4; run 5-5 | | 6 |
| T2.25 S15 | data after the end | A(1,2), A end 3, B(3,1) | run 1-2; end 3 | after_end 1 | 3 |
| T2.26 S16 | impossible end number | A(1,5), A end 3, A end 6 | run 1-5; end 6 | eos_conflict 1 | 6 |
| T2.27 S17 | same start, longer packet wins | A(3,2), B(3,4), A(1,2) | run 1-2; run 3-6 | | 7 |
| T2.27b S18 | end number below a pending packet | A(1,2)@0, A(10,2)@0, A end 5 @0, tick 50, A end 12 @60 | run 1-2; gap 3-9; run 10-11; end 12 | eos_conflict 1 | 12 |
| T2.27c S19 | data beyond the end number | A(1,2)@0, A end 5 @0, A(7,2)@1, tick 50 | run 1-2; gap 3-4; end 5 | eos_conflict 1 | 5 |

The table was checked against two throwaway models outside this folder, written separately from each other. The second one found that an earlier version of R2 and R4 could leave the stream unable to end; S18 and S19 come from that.

### 4.3 The rest of M2

| Test | Input | Expected |
|---|---|---|
| T2.28 `threads` | `race_canary`: two threads increment one plain integer, run with `TSAN_OPTIONS=abort_on_error=0` | **TSan reports "data race", exit code 66, and the test expects that.** Proves the TSan job can fail. (Without the option the program aborts on macOS, code 134 here, and CTest counts an aborted test as failed even with `WILL_FAIL`) |
| T2.29 | 10,000 random schedules: 1 to 500 messages, packets of 1 to 5 messages, the two lines cut into packets differently, loss 0, 1 or 10 percent, copies, delays up to 8 packets, random ticks | the invariants of SPEC 10.5; every delivered byte equals the source |
| T2.30 | 1,000 seeds in disjoint mode, same packets on both lines, delay up to 4, 1 µs per packet; loss drawn by the test's own `std::mt19937_64`, not by `replay/` | no gap; everything delivered |
| T2.31 | 1,000 seeds in independent mode, same setting | the set of missing sequence numbers equals the messages of the packets dropped on both lines, exactly (sets, not event counts: SPEC 14.4) |
| T2.32 | `fuzz_arbiter`, 60 s (bytes are decoded into a list of packets and ticks) | no finding; same invariants |
| T2.33 | queue, one thread: push 1 to capacity, pop all | order kept; `high_water` equals capacity |
| T2.34 `threads` | 1,000,000 items through capacities 1, 2 and 1,024 | order and sum correct; `high_water` <= capacity; TSan silent |
| T2.35 `threads` | push 3, close, close again, pop 4 times, push | three items, then nullopt; push returns false |
| T2.36 `threads` | a producer blocked on a full queue and a consumer blocked on an empty one, then close | both return within 1 s; TSan silent; repeated 1,000 times |
| T2.36b | Linux only (`CountingConsumer` is in `receiver.cpp`), no sockets: before any message; after each G1 message; one message of 300 bytes | `cbf29ce484222325`; the F column of 5.3 and the message count; FNV-1a over `01 2c` and the 300 bytes (added Dec 1, 2026: no G1 message is longer than 255 bytes, so the high length byte was always 0) |
| T2.37 | `irr_mix64` vectors; thresholds; the r values and the drop, copy and delay lists of SPEC 14.4; max_delay 0 with a delay rate; the plan table, the two send counts and the two digests of 14.4 | exact; no delay; exact |
| T2.38 | record vector; every shorter prefix of it; body length 1,381; count 0; count 65,535 with a non-empty body (the last three with the body missing too) | decoded fields; 0 (need more); malformed; malformed; malformed |
| T2.39 | packet build from the record vector; heartbeat; end record; capacity one byte short | the 62-byte data vector; the heartbeat vector; the end vector; 0 |
| T2.40 `e2e` | a synthetic stream of 50,000 messages with valid types and lengths (no order logic), two namespaces: lossless; disjoint; independent (seed 42, 1 percent) | F equals F of the file (`tools/count_types.py --stream-hash`) in the first two, with zero gaps; in the third the set of missing sequence numbers equals the prediction, and F is not compared; exit codes 0, 0, 5 from both programs; TSan build included. In a fourth run, short, trailing and oversize datagrams are mixed in and counted, with F unchanged. In a fifth, SIGINT in the middle: exit within 1 s with code 7, JSON counters printed |
| T2.41 to T2.54 | `test_receiver`, Linux only: `run_receiver` with the test's own consumer, on two groups and a port of each test's own on the loopback interface, sent with TTL 0 (nothing leaves the machine); the consumer's hash and live count follow rules of the test file, so every reply field is predicted without the receiver. Written on Dec 1, 2026, after `receiver.cpp` had been read, so not separated from the code ([AGENT-WORKFLOW](AGENT-WORKFLOW.md) 3) | below |
| T2.41 | data 1-2, data 3-5, end 6 on line A | replies (flags, count, last): (0, 2, 2), (0, 3, 5), (2, 0, 5), each with the consumer's hash and live count after its last message; report: ended, next 6, 5 messages, 2 runs, 3 replies, the bytes of the line, both threads started; no file descriptor left open |
| T2.42 | A 1-2, B 1-2, B 2-3, end 4 | replies for 1-2 and for 3 only, then the end; `dup` 1, `partial` 1 (SPEC 13: nothing new, no reply) |
| T2.43 | A 1, A 3-4, B 2, end 5 | runs 1, 2, 3-4; no gap |
| T2.44 | A 1, A 4, A 5, end 6 on B, gap timeout 30 ms | replies (0, 1, 1), (1, 1, 4), (1, 1, 5), (3, 0, 5); missing [2, 3] |
| T2.45 | message 2 is a reject of the test consumer | flag bit 2 from that reply on, also on the end reply |
| T2.46 | datagrams of 1,472, 1,473 and 3,000 bytes on A; 19-byte, truncated, trailing and empty ones on B | the first is delivered, the next two counted `oversize`; `too_short` 2, `truncated` 1, `trailing` 1 on B; bytes are the datagram sizes |
| T2.47 | queue 1, book thread held at message 1, 20,000 datagrams of 1,022 bytes on A, then 5 heartbeats and the end (each carries the drop total) | kernel drops > 0; datagrams + kernel drops = datagrams sent; messages + missing = 20,000; missing = kernel drops; `late` 0; the session ends |
| T2.48 | reader waiting on a full queue while end 4 and 100 more datagrams arrive on A and 10 datagrams on B | 104 counted on line A, 10 on line B, 110 as `after_end` (SPEC 12.4) |
| T2.49 | `two_threads` false | the same replies; queue never used; only the reader thread starts |
| T2.50 | stop requested after one run | returns within 1 s, not ended, no end reply |
| T2.51 | unicast group; wildcard interface; an interface address no interface has; a bad reply address | `error` names the check or the call (`IP_ADD_MEMBERSHIP`); no thread starts; the sockets opened before the failure are closed |
| T2.52 | `spin_us` 3,000 | the inside time of the reply is at least 3 ms |
| T2.53 | queue 1, gap timeout 100 ms, book thread held 300 ms; B sends 1, 2, 5, 3, 100 heartbeats, 4; then the same on A | replies for 1 to 5 without the gap flag; no gap, `late` 0 (SPEC 12.2: a tick waits for empty sockets). Failed before that rule: gap 4-4 declared and packet 4 counted `late` |
| T2.54 | the reply port has no socket; 10 data packets, then the end | the session ends with all 10 messages; replies sent + send errors = 11; at least one send error (SPEC 12.7: count and go on) |

## 5. Golden script G1

Twenty-two constructed messages. It contains every book-affecting type, a non-book type, high bits, and one message for each book-level reject reason. No byte comes from the Nasdaq file. Stored as `tests/data/g1.hex` (one message per line).

### 5.1 Bytes

| n | type | length | bytes (hex) |
|---|---|---|---|
| 1 | `S` | 12 | `53 00 00 00 00 09 d2 92 29 e0 00 4f` |
| 2 | `R` | 39 | `52 00 07 00 00 09 d2 92 29 e3 e8 49 52 52 41 20 20 20 20 4e 20 00 00 00 64 4e 43 5a 20 50 4e 20 31 4e 00 00 00 00 4e` |
| 3 | `A` | 36 | `41 00 07 00 00 1f 1a ce d9 f0 01 00 00 00 00 00 00 03 e9 42 00 00 01 f4 49 52 52 41 20 20 20 20 00 01 86 a0` |
| 4 | `A` | 36 | `41 00 07 00 00 1f 1a ce d9 f0 02 00 00 00 00 00 00 03 ea 42 00 00 01 2c 49 52 52 41 20 20 20 20 00 01 86 a0` |
| 5 | `F` | 40 | `46 00 07 00 00 1f 1a ce d9 f0 03 00 00 00 00 00 00 03 eb 53 00 00 00 c8 49 52 52 41 20 20 20 20 00 01 88 94 54 45 53 54` |
| 6 | `A` | 36 | `41 ff fe 00 01 1f 1a ce d9 f0 04 80 00 00 00 00 00 00 01 53 80 00 00 01 49 52 52 42 20 20 20 20 77 35 94 00` |
| 7 | `E` | 31 | `45 00 07 00 02 1f 1a ce d9 f0 05 00 00 00 00 00 00 03 e9 00 00 00 c8 00 00 00 00 00 00 13 89` |
| 8 | `C` | 36 | `43 00 07 00 02 1f 1a ce d9 f0 06 00 00 00 00 00 00 03 eb 00 00 00 32 00 00 00 00 00 00 13 8a 59 00 01 88 30` |
| 9 | `X` | 23 | `58 00 07 00 00 1f 1a ce d9 f0 07 00 00 00 00 00 00 03 ea 00 00 00 64` |
| 10 | `U` | 35 | `55 00 07 00 00 1f 1a ce d9 f0 08 00 00 00 00 00 00 03 ea 00 00 00 00 00 00 03 ed 00 00 01 90 00 01 87 04` |
| 11 | `P` | 44 | `50 00 07 00 02 1f 1a ce d9 f0 09 00 00 00 00 00 00 00 00 42 00 00 00 19 49 52 52 41 20 20 20 20 00 01 87 cc 00 00 00 00 00 00 13 8b` |
| 12 | `E` | 31 | `45 00 07 00 02 1f 1a ce d9 f0 0a 00 00 00 00 00 00 03 e9 00 00 01 2c 00 00 00 00 00 00 13 8c` |
| 13 | `E` | 31 | `45 00 07 00 02 1f 1a ce d9 f0 0b 00 00 00 00 00 00 27 0f 00 00 00 0a 00 00 00 00 00 00 13 8d` |
| 14 | `X` | 23 | `58 00 07 00 00 1f 1a ce d9 f0 0c 00 00 00 00 00 00 03 ed 00 00 01 f4` |
| 15 | `A` | 36 | `41 00 07 00 00 1f 1a ce d9 f0 0d 00 00 00 00 00 00 03 ed 42 00 00 00 64 49 52 52 41 20 20 20 20 00 01 86 a0` |
| 16 | `D` | 19 | `44 00 09 00 00 1f 1a ce d9 f0 0e 00 00 00 00 00 00 03 ed` |
| 17 | `U` | 35 | `55 00 07 00 00 1f 1a ce d9 f0 0f 00 00 00 00 00 00 03 ed 00 00 00 00 00 00 03 eb 00 00 00 64 00 01 87 68` |
| 18 | `A` | 36 | `41 00 07 00 00 1f 1a ce d9 f0 10 00 00 00 00 00 00 03 ee 42 00 00 00 00 49 52 52 41 20 20 20 20 00 01 86 a0` |
| 19 | `D` | 19 | `44 ff fe 00 01 1f 1a ce d9 f0 11 80 00 00 00 00 00 00 01` |
| 20 | `D` | 19 | `44 00 07 00 00 1f 1a ce d9 f0 12 00 00 00 00 00 00 03 eb` |
| 21 | `D` | 19 | `44 00 07 00 00 1f 1a ce d9 f0 13 00 00 00 00 00 00 03 ed` |
| 22 | `S` | 12 | `53 00 00 00 00 41 7b ce 6c 80 00 43` |

### 5.2 Expected state after each message

Prices are shown as decimals with the total shares and, in brackets, the number of orders at that level. Message 6 belongs to locate 65534, so it does not show in the two price columns.

| n | type | result | live | best bid, locate 7 | best ask, locate 7 | H after n | K after n |
|---|---|---|---|---|---|---|---|
| 1 | `S` | ok | 0 | none | none | `0000000000000000` | `e220a8397b1dcdaf` |
| 2 | `R` | ok | 0 | none | none | `0000000000000000` | `a706dd2f4d197e6f` |
| 3 | `A` | ok | 1 | 10.0000 x 500 (1) | none | `25198a2c82ce2046` | `849969f89a523481` |
| 4 | `A` | ok | 2 | 10.0000 x 800 (2) | none | `e10f53c8083d44fe` | `151c6526e1b71307` |
| 5 | `F` | ok | 3 | 10.0000 x 800 (2) | 10.0500 x 200 (1) | `41d07cbb8d44df42` | `2524d35aede498d5` |
| 6 | `A` | ok | 4 | 10.0000 x 800 (2) | 10.0500 x 200 (1) | `90e2f917d7a41360` | `a8527f6e5b66bae1` |
| 7 | `E` | ok | 4 | 10.0000 x 600 (2) | 10.0500 x 200 (1) | `f98116e0689ac449` | `2788d06fe75e41a0` |
| 8 | `C` | ok | 4 | 10.0000 x 600 (2) | 10.0500 x 150 (1) | `2e907e2416d26772` | `131984ca18381dab` |
| 9 | `X` | ok | 4 | 10.0000 x 500 (2) | 10.0500 x 150 (1) | `9cba7663c684c805` | `321930d9a14f6c37` |
| 10 | `U` | ok | 4 | 10.0100 x 400 (1) | 10.0500 x 150 (1) | `3b32a93effd3439d` | `d550bf7067f0a8e3` |
| 11 | `P` | ok | 4 | 10.0100 x 400 (1) | 10.0500 x 150 (1) | `3b32a93effd3439d` | `e863c6f5515227c5` |
| 12 | `E` | ok | 3 | 10.0100 x 400 (1) | 10.0500 x 150 (1) | `ad7b0149ec0e726e` | `9fb3aa38234918a0` |
| 13 | `E` | unknown_ref | 3 | 10.0100 x 400 (1) | 10.0500 x 150 (1) | `ad7b0149ec0e726e` | `951aa85c5718714e` |
| 14 | `X` | over_reduce | 3 | 10.0100 x 400 (1) | 10.0500 x 150 (1) | `ad7b0149ec0e726e` | `ff6f14052d38dbfe` |
| 15 | `A` | dup_ref | 3 | 10.0100 x 400 (1) | 10.0500 x 150 (1) | `ad7b0149ec0e726e` | `e6ff3d13907ee746` |
| 16 | `D` | locate_mismatch | 3 | 10.0100 x 400 (1) | 10.0500 x 150 (1) | `ad7b0149ec0e726e` | `697a984db8a67c9a` |
| 17 | `U` | dup_ref | 3 | 10.0100 x 400 (1) | 10.0500 x 150 (1) | `ad7b0149ec0e726e` | `8882adcc97d52308` |
| 18 | `A` | zero_shares | 3 | 10.0100 x 400 (1) | 10.0500 x 150 (1) | `ad7b0149ec0e726e` | `998b6b9ad0fc5ee0` |
| 19 | `D` | ok | 2 | 10.0100 x 400 (1) | 10.0500 x 150 (1) | `5e6884eda1af3e50` | `77f96eca51cff706` |
| 20 | `D` | ok | 1 | 10.0100 x 400 (1) | none | `c897f4b66e7000e3` | `6fb240d2459aa2f1` |
| 21 | `D` | ok | 0 | none | none | `0000000000000000` | `aa9e94c0d5576f27` |
| 22 | `S` | ok | 0 | none | none | `0000000000000000` | `77c5a3f33ae52da9` |

Points to note: message 12 removes order 1001 by execution, with no delete. Message 11 changes nothing but K moves. Messages 13 to 18 are all rejected, for five different reasons, and H does not move. After message 21 the book is empty and H is 0; a program that ignores every message also ends at H = 0, but not at that K.

### 5.3 Level hash and stream hash

| n | V after n | F after n |
|---|---|---|
| 1 | `0000000000000000` | `fa159e1c5c8e37f1` |
| 2 | `0000000000000000` | `c7258d11edf44322` |
| 3 | `dfbc62ccdb2cdf6b` | `8fefd4d74ac9a421` |
| 4 | `76ddc5d68954f1fc` | `1db51c07655fec1a` |
| 5 | `df8336e421abc7e6` | `4bcc69835158a6ee` |
| 6 | `26d5f06ef678aaa6` | `c1adceb18709b719` |
| 7 | `3a331474fcfab11b` | `f916056ae1920aa3` |
| 8 | `6468fd1de9c87131` | `07e2fe7c29c91330` |
| 9 | `32fa38eb79e25f17` | `a8769b7c3f399efa` |
| 10 | `fc8c0368f77657f6` | `e4713ed67714be87` |
| 11 | `fc8c0368f77657f6` | `ecfa0e2802d25da2` |
| 12 | `bba9b5ff093a66c3` | `e1611b8055d5f291` |
| 13 | `bba9b5ff093a66c3` | `f0650849345f8181` |
| 14 | `bba9b5ff093a66c3` | `76890e3315bc2540` |
| 15 | `bba9b5ff093a66c3` | `193dc3be40d14c6e` |
| 16 | `bba9b5ff093a66c3` | `f610aec08d242550` |
| 17 | `bba9b5ff093a66c3` | `fb6291ffff096912` |
| 18 | `bba9b5ff093a66c3` | `27de27506f16690e` |
| 19 | `7456fc74346d8403` | `56698c798012e8ef` |
| 20 | `e17ba2bdaf48ee03` | `f11d28994155b68b` |
| 21 | `0000000000000000` | `71cfab8bd4f4d53e` |
| 22 | `0000000000000000` | `0c77464f18faff7a` |

### 5.4 Files made from G1

| File | Bytes | SHA-256 |
|---|---|---|
| BinaryFILE, no end record | 692 | `cfc32cc8663ca8a0ce96e5ddc42530e568a094c53adfa1e311a34325cfc221f9` |
| BinaryFILE with the empty end record | 694 | `b64fcbe8daa01477ea492195a25ce7b29f59ac981c702641034fa18e50c35528` |
| hash log (22 × 8 bytes) | 176 | `f6351de4759c90eef0f0ed3ad543ba79cfcef554ecd8711e6af004438e89b245` |

## 6. M3: two books

| Test | Input | Expected |
|---|---|---|
| T3.01, T3.02 | mix64 vectors, C++ and Java | exact |
| T3.03, T3.04 | the six contribution rows of SPEC 6.2, C++ and Java | exact |
| T3.05 | 50 orders inserted in 100 random orders | the same H each time |
| T3.06, T3.20 | G1 in C++, in Java | all 22 rows of 5.2: result, live, best bid, best ask, H, K |
| T3.07, T3.21 | G1 | V in all 22 rows of 5.3 (F is tested in T2.36b) |
| T3.08, T3.22 | G1 as a BinaryFILE without the end record | the four lines of SPEC 7.7, exactly (C++ also prints the referee line given there); exit code 2 |
| T3.09, T3.23 | one minimal script for each reject reason | that reason, and nothing else, counted once |
| T3.10, T3.24 | the order-of-checks table below | the reason in the table |
| T3.11 | order 1 then order 2 at one price; replace order 1 by order 3 at the same price | `queue()` is 2, 3; side and locate kept |
| T3.12 | orders 1 and 2 at one price; execute part of 1 | `queue()` is 1, 2 |
| T3.13 | execute the last share of the only order at the best price | level gone; best moves to the next price |
| T3.14, T3.25 | the all-ones Add | contribution `64e803a8b032db75`; live 1 |
| T3.15 | 200 random flows of 2,000 messages drawn without tracking what is live: 40 references, 3 locates, 10 prices, shares 0 to 200, all seven book types (so a large part is rejected) | `check_invariants()` (SPEC 7.5) after every message |
| T3.16, T3.26 | no end; empty end record; cut inside a length; cut inside a message; byte after the end record | `end=eof`, `end=marker`, `end=truncated` twice, error; exit codes 0, 0, 4, 4, 3 (G1 also has rejects: the precedence in SPEC section 15 applies, so use a script without rejects) |
| T3.17, T3.27 | `--limit 10 --checkpoint 5` on G1 | checkpoint lines at 5 and 10 with H, K and V of 5.2 and 5.3 |
| T3.18 | hash log of G1 from C++ and from Java | both have the SHA-256 in 5.4 |
| T3.19 | unsigned traps in Java: messages 6 and 19 of G1 alone | H `4f127c5c4a5f341e` after the first, 0 after the second |
| T3.28 | 1,000 valid random flows, 5,000 messages each (`tools/synth_flow.py`, seeds 1 to 1000) | `cmp` of hash logs and `diff` of printed lines: nothing |
| T3.29 | 1,000 hostile flows: 10 percent of messages broken, covering every reject reason | same |
| T3.30 | the planted bugs of section 8 | the comparison fails at the listed message |
| T3.31 | `fuzz_book`, 60 s: bytes cut into messages | no finding; invariants hold; H equals H from scratch |
| T3.32 | schedule vectors of SPEC 14.5 | exact |
| T3.33 | reply vector; wrong magic; version 2; 39 and 41 bytes | decoded fields; malformed for the other four |
| T3.34 | tracker script below, capacity 4 | counters as listed |
| T3.35 | histogram vectors of SPEC 14.6; one value of 5,000 | exact; overflow 1, maximum 5,000, p100 "over 4095" |
| T3.36 `e2e` | a valid synthetic flow of 50,000 messages over two namespaces, disjoint loss, `BookConsumer` | hash log identical to Java's from the file |
| T3.37 `local` | the whole day offline, C++ and Java | `cmp` and `diff` print nothing |
| T3.38 `local` | the whole day over UDP, window 64, disjoint loss, seed 42 | hash log identical to Java's; zero gaps |
| T3.39 `local` | the same, independent loss | the missing sequence numbers equal the prediction; flag bit 0 in every reply after the first gap; no hash compared after it by the sender; exit code 5 from both programs; the receiver's hash log and reject count equal those of the Java book that reads the file without the messages predicted missing (`tools/predict_faults.py --survivors`) |
| T3.40 `local` | the outside checks O2 and O3 of section 9 (O4 comes after the release) | numbers recorded; differences explained |

The Rust book (SPEC 8.1) has its own tests in `rust/irr-core/tests/spec_vectors.rs` and `rust/irr-book/tests/cli.rs`, run by `scripts/rust_check.sh`. Expected values are the ones printed in SPEC 5.4, 6 and 7.7 and in sections 5 and 6 of this file; the G1 rows are transcribed into `rust/irr-core/tests/data/g1_data.rs`. They cover the cases of T3.01 to T3.05, T3.06 to T3.10, T3.13 to T3.17 (without queue order) and T3.19, and `hashcmp`. The whole day against both other books is `scripts/rust_book.sh`; one-edit mutants of the Rust book on the first 3,000,000 messages are `scripts/rust_mutants.sh`.

Order-of-checks cases (T3.10, T3.24). Live orders before the message are in brackets; all have locate 7 and 100 shares. These were run through both scratch books.

| Message | Live before | Expected |
|---|---|---|
| `X` reference 5, 0 shares | none | ZeroShares |
| `E` reference 2, 10 shares, locate 9 | [1] | UnknownRef |
| `E` reference 1, 500 shares, locate 9 | [1] | LocateMismatch |
| `U` 5 to 6, 0 shares | none | ZeroShares |
| `U` 5 to 1, 10 shares | [1] | UnknownRef |
| `U` 1 to 2, 10 shares, locate 9 | [1, 2] | LocateMismatch |
| `U` 1 to 1, 10 shares | [1] | DupRef |
| `A` reference 1, 0 shares | [1] | ZeroShares |
| `D` reference 1, locate 9 | [1] | LocateMismatch |
| `A` reference 1, side `b` | none | BadField |
| `D` with 18 bytes | [1] | BadLength |

Tracker script (T3.34), capacity 4. Send times and reply times in µs.

| Step | Action | Result |
|---|---|---|
| 1 | sent 10 (expected H `aa`), 12 (`bb`), 15 (`cc`) at 100, 200, 300 | sent 3 |
| 2 | reply 10, H `aa`, at 160 | matched 1, hash_ok 1, T = 60 |
| 3 | reply 15, H `cd`, at 390 | matched 2, hash_bad 1, T = 90; 12 becomes no_reply 1 |
| 4 | reply 12, H `bb`, at 400 | unknown_reply 1 |
| 5 | sent 20, 21, 22, 23, 24 | the ring holds 4; 20 becomes no_reply 2 |
| 6 | reply 24 with no valid expected hash | matched 3, hash_skipped 1; hash_ok and hash_bad unchanged; 21, 22, 23 become no_reply 5 |
| 7 | sent 30 (expected H `dd`, valid); reply 30 with flag bit 0 (gap) and H `ee` | matched 4, hash_skipped 2; hash_bad still 1 |

## 7. Fuzzing

| Target | Input is | Checks beyond crashes |
|---|---|---|
| `fuzz_itch` | one message | properties in section 3 |
| `fuzz_mold` | one datagram | size identity; walking the blocks stays inside |
| `fuzz_arbiter` | a list of (line, kind, sequence, count, time step) | SPEC 10.5 |
| `fuzz_book` | a list of (length byte, message bytes), with the type byte biased to the seven book types | SPEC 7.5 |

Rules:

- Built with `-fsanitize=fuzzer,address,undefined`. Deterministic, no files, no threads, no global state between inputs.
- Seeds in `fuzz/seeds/` are made from the vectors in SPEC.md and this file. **Never seed from the Nasdaq file**: a corpus grown from it would contain its bytes. `fuzz/corpus/` and crash files are git-ignored.
- A finding is kept: minimise it (`-minimize_crash=1`), add it as a unit test with an explicit byte vector, fix the code, log the cause.
- Report hours, executions, coverage and findings as they are. "No crash in [X] hours" is the claim; "bug-free" is not.

## 8. Planted bugs

A comparison that has never failed proves nothing. Each bug is planted in a **copy** of the C++ book (a patch file in `tests/planted/`, applied in a temporary directory, never in place). The Java book or the G1 table must catch it. The "first difference" column was computed with a scratch model.

Each patch changes a few characters and must apply to the committed book; a patch that no longer applies fails the run.

| # | Planted bug | First difference in G1 |
|---|---|---|
| P1 | ignore `C` | H at message 8 |
| P2 | treat `X` as `D` | H at 9 |
| P3 | keep an order that has reached zero shares | H at 12 |
| P4 | clamp an over-large reduction to zero and remove the order | H at 14 |
| P5 | let a duplicate reference overwrite the live order | H at 15 |
| P6 | ignore the locate check on `D` | H at 16 |
| P7 | `U` keeps the old price | H at 10 |
| P8 | `U` keeps the old reference | H at 10 |
| P9 | `U` keeps the old shares | H at 10 |
| P10 | `U` onto a live reference overwrites it | H at 17 |
| P11 | shares sign-extended when w2 is built | H at 6 |
| P12 | side left out of the hash | H at 3 |
| P13 | locate left out of the hash | H at 3 |
| P14 | arithmetic shift in mix64 | K at 1, H at 3 |
| P15 | accept an add with zero shares | H at 18 |

One more, for the arbiter: after a gap, forget to set `next` (S5 must fail). One for the queue: let `close` forget to wake a producer that waits on a full queue (T2.36 must run into its time limit; a scratch queue with this bug failed at once).

The checker of SPEC 7.5 gets seven bugs of its own, I1 to I7, which break one invariant each (a level total, an empty level, the incremental H, a stale queue entry, an order of zero shares, the wrong level, the wrong place). `irr_book --check-every 1` must stop at the listed message of G1, which follows from the table in 5.2: 7, 12, 10, 10, 12, 3 and 4. Without them nothing shows that `check_invariants()` can return false. (Added Dec 1, 2026, after a mutation sweep in which every `return false` of the checker could be turned into `return true` without a test noticing.)

The referee counters of SPEC 7.6 get the same treatment, locally, because they need the data: `scripts/referee_controls.sh` runs the recorded day through books with a planted bug (`tests/planted/referee.tsv`) and fails if a listed counter does not move. R1, R2 and R4 change only the order inside a level, which H, K and V cannot see (SPEC 6.9).

| # | Planted bug | Counter that must move |
|---|---|---|
| R1 | a new order goes to the front of its level | `exec_front` |
| R2 | a replacement at the same price keeps its place | `exec_front` |
| R3 | best bid and best ask are taken from the wrong end | `exec_best_price` (not `crossed`: the lowest bid and the highest ask cross less often, not more) |
| R4 | a partly reduced order goes to the back of its level | `exec_front` |
| P7 | `U` keeps the old price | `exec_best_price`, `exec_front`, `crossed` |
| P10 | `U` onto a live reference overwrites it | none: shows that the day holds no such message, so it says nothing about the rejects |

Planted bugs are chosen; mutants are not. `tools/mutants.py` changes one operator, one number or one statement at a time in the parser, decoder, arbiter, book, queue, replay core and the record reader, builds the module's unit tests with ASan and UBSan and runs them. A mutant that survives is either a missing test or is listed with a reason in `tests/mutants_accepted.tsv`; the tool fails otherwise. It is run locally (about half an hour), not in CI. The receiver is covered on Linux only, where it is built (`--preset linux-asan` in the Linux image); the sender and the Java book are not covered.

Do not use "`if` instead of a loop around the wait" as the planted queue bug. In a scratch test it passed T2.36 1,000 times out of 1,000, with and without TSan: one producer and one consumer expose it only on a spurious wake-up. It is wrong all the same; a test that happens to pass does not show that it is right.

## 9. Checks from outside

Both books follow one specification, so agreement cannot show a shared misreading. O2 to O4 come from elsewhere; O1 is listed to show what it cannot do. O2 to O4 are not in CI, because they need the data file. O2 and O3 are done before the release, O4 after it.

| # | Check | Can catch | Cannot catch |
|---|---|---|---|
| O1 | the Java book | slips in either program | a shared misreading |
| O2 | the exchange as referee (SPEC 7.6): unknown references, over-reductions, locate mismatches all 0; executions hit the best price and the front of the queue; the book is almost never crossed | wrong offset, side, price, reference or queue rule | errors with no effect on matching |
| O3 | Cboe's published volume for the day | missed or double-counted executions, wrong tape or test-symbol handling | book errors that do not touch executions |
| O4 | an unrelated open-source ITCH book, run locally after both books are public ([CppTrader](https://github.com/chronoxor/CppTrader), MIT; [itch-order-book](https://github.com/charles-cooper/itch-order-book), BSD-3-Clause) | a shared misreading | whatever it also gets wrong |

O3 in detail (`tools/tape_volume.py`, reads fields only, keeps no book):

- Shares = sum of executed shares of `E`, of `C` with printable `Y`, shares of `P`, shares of `Q`, minus the executions named by `B`.
- Leave out locates whose `R` message has authenticity `T`.
- Tape A is market category `N`; tape B is `A`, `P`, `Z`, `V`; tape C is `Q`, `G`, `S`.
- Trades = number of those messages.
- Dollars (added Dec 1, 2026, after shares and trades had been found equal) = shares times price: for `E` the price of the resting order, which is the one of its `A` or `F` or of the last `U`; for `C` the execution price; for `P` and `Q` their own. This is the only check from outside that sees prices.
- Published figures for NASDAQ BX (B) on 2019-12-30, from the [2019 file](https://cdn.cboe.com/resources/us/equities/market-statistics/historical-market-volume/market_history_2019.csv) of Cboe Exchange, Inc.:

| | Tape A | Tape B | Tape C | Total |
|---|---|---|---|---|
| Shares, Cboe | 35,311,644 | 20,353,274 | 18,855,694 | 74,520,612 |
| Shares, this file | 35,311,644 | 20,353,274 | 18,855,694 | 74,520,612 |
| Trades, Cboe | 337,985 | 144,234 | 233,678 | 715,897 |
| Trades, this file | 337,985 | 144,234 | 233,678 | 715,897 |
| Dollars, Cboe | 1,125,624,290.2335 | 1,014,224,829.0690 | 1,041,684,676.5978 | 3,181,533,795.9003 |
| Dollars, this file | 1,125,624,290.2335 | 1,014,224,829.0690 | 1,041,684,676.5978 | 3,181,533,795.9003 |

Expected: equal, or a difference with a named cause. Result (Dec 1, 2026, `gzip -dc data/20191230.BX_ITCH_50.gz | tools/tape_volume.py`, in [results/day-offline.json](../results/day-offline.json)): equal in all twelve figures. 13 executions of test issues are left out; the day holds no `Q`, no `B` and no non-printable `C`, so those three rules were not exercised by it. The published figures were read again from Cboe's file on the same day (659,899 bytes, the SHA-256 of DATA 3).

The source of O4 is not opened before both books are public.

## 10. End-to-end runs

`scripts/e2e_netns.sh` creates two network namespaces joined by a veth pair, `10.77.0.1/24` (receiver) and `10.77.0.2/24` (sender), adds a multicast route, runs `irr_recv` and `irr_send`, checks the result and removes everything, also on failure.

| Argument | Values |
|---|---|
| `--mode` | `lossless`, `disjoint`, `independent` |
| `--seed` | integer; 42 in CI |
| `--drop-ppm`, `--dup-ppm`, `--delay-ppm`, `--max-delay` | defaults 10000, 5000, 5000, 4 |
| `--input` | a replay file; default is the synthetic one |
| `--queue` | capacity of the queue in batches, default 1024; 1 makes the reader wait for the book thread |
| `--build` | preset directory; CI runs it with the TSan build too |

The script compares the set of missing sequence numbers with `tools/predict_faults.py`, not the number of gap events (SPEC 14.4). With `--book`, after losses on both lines, it also compares the receiver's hash log and reject count with the Java book's on the predicted survivors: the book is stale there, but it must be stale in exactly the predicted way.

Prediction to compare with, seed 42, 10,000 ppm, first 100,000 packets: line A drops 1,036, line B drops 988, both drop packets 21884, 26904, 40307, 54072, 59716, 77439, 84320, 97873 and 98409. (Computed in C and in Python by scratch programs, identical.)

If a capture is needed for debugging real-data runs, it stays in `data/` (git-ignored): a capture of the replay contains the data.

## 11. M4: board (designed, not built)

No row marked "board" has been run and none can be: there is no board and no firmware. The rows stay as the design's acceptance tests. T4.03 needs no board; it runs on the host with the M2 tests.

| Test | Where | Input | Expected |
|---|---|---|---|
| T4.01 | CI, not built | cross-compile | no warnings |
| T4.02 | CI, not built | size report | static RAM <= 230 KB, flash <= 1 MB; `nm` on the object files of `board/src/` and `replay/` shows no undefined `malloc`, `calloc`, `realloc`, `free` or `pvPortMalloc` (the SDK may link its own; our code must not call it) |
| T4.03 | host, with the M2 tests | digest of fault decisions on the host: FNV-1a over one byte (0 or 1) per decision, seed 42, 50,000 ppm, i = 0 to 99,999, line A then line B | `979587e9c23d928c`; A drops 5,038, B 4,867, both 234 |
| T4.04 | board | power on | LED blinks, banner over USB with firmware version and reset cause |
| T4.05 | board | read VERSIONR (0x0039) | 0x04 |
| T4.06 | board | cable in | PHY link, 100 Mbit/s full duplex, printed |
| T4.07 | board | send the data vector to group A | `tcpdump` on the laptop shows destination MAC `01:00:5e:40:4d:01`, `239.192.77.1:30777`, and the 62 payload bytes |
| T4.08 | board | `irr_echo` answers | reply decoded; flag bit 3 set |
| T4.09 | board | 10,000 records over USB, not sent | FNV-1a over all record bytes equals the host's; [X] KB/s |
| T4.10 | board | 10,000 packets at 1,000 a second | none early; send error p50 [X], p99.9 [X], max [X] µs |
| T4.11 | board | T4.03 on the board | same digest |
| T4.12 | board | stamp error (SPEC 16.8, 1) | p50 [X], p99.9 [X], max [X] µs; under full USB and SPI load |
| T4.13 | board | bare echo, 100,000 packets | T histogram; unstamped share [X] |
| T4.14 | board | `--spin-us` 0, 50, 100, 200 | the median moves by 50, 100, 200, within the p99 of the stamp error |
| T4.15 | board | echo against timed records with valid expected H | hash_bad equals matched (warm-up records left out: H is 0 before the first order, and so is the echo's hash) |
| T4.16 | board | a task blocked on purpose | watchdog resets within [X] s; reset cause printed |

## 12. When something fails

1. Write down the seed, the command and the last good line in [../LOG.md](../LOG.md).
2. Make it smaller: `tools/first_diff.py` finds the first message where two hash logs differ; rerun with `--limit`.
3. Turn the smallest case into a test with explicit bytes. See it fail.
4. Fix the code. See it pass. See everything else pass.
5. Log the cause in one sentence, and what would have caught it sooner.

Never change an expected value to make a test pass. If an expected value in this file is wrong, show why from the specification, change it in its own commit, and say so in the log.
