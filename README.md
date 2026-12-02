# Nasdaq Feed Handler & Order Book

Code name: ITCH Replay Rig. The build targets, the `irr_` names and the documents keep that name.

A C++20 order book that consumes one recorded Nasdaq BX day over UDP multicast on Linux, through two lossy lines, and agrees after every message with a second book written separately in Java 21 and a third in Rust.

**Status, Dec 1, 2026: built and run on one Mac and in a Linux container on it.** 29,156,757 messages, 0 mismatches, offline and over the network with loss. CI ([.github/workflows/ci.yml](.github/workflows/ci.yml), 14 jobs on GitHub's x86-64 and arm64 Linux runners) passed on commit `96d7039`, and again on `df741c2` after the receiver fixes of the final review ([results/ci.txt](results/ci.txt)); it never sees the recorded day. The `rust` job was added afterwards and has not run on GitHub yet. Nothing is timed. The state of each part is in [docs/PLAN.md](docs/PLAN.md); the engineering log is [LOG.md](LOG.md).

## Why it exists

An order book that runs on made-up orders inside one process and prints a speed does not show that the book is right. This project takes the questions in the other order:

1. **Right first.** Two books, two languages, one specification. One 64-bit hash over all live orders is compared after each of the 29,156,757 recorded messages.
2. **Then the network.** The same messages arrive over two lossy UDP lines. What one line loses the other repairs; what both lose is reported, and the report is compared with what the seed predicts.
3. **Then evidence from outside.** The exchange's own matching and Cboe's published volume check what two programs from one specification could both get wrong.

## What it does not claim

- No latency and no speed. Nothing is timed. The network part runs between two Linux network namespaces, in a container and in CI.
- Not real redundancy. Lines A and B are copies made by this project's sender, with simulated loss.
- Not recorded packets. Nasdaq's sample file holds messages with exchange timestamps. Packets, lines and losses are made here.
- Not a feed handler you could connect to an exchange: no re-request, no snapshot, no recovery after a declared gap.
- Not proof against overload. When the receiver falls behind (more packets on their way than its socket buffers hold, or a slow book thread), the kernel drops datagrams on both lines. They are counted (`kernel_drops`) and reported missing like seeded losses; nothing repairs them, and such a run fails its comparison with the prediction. `scripts/e2e_netns.sh --mode independent --book --seed 43 --queue 1 --pace window:1000`, 4 runs: every datagram received or counted as dropped; 20,307 to 20,603 of 50,000 messages missing where 5 were predicted ([LOG.md](LOG.md)).
- Not a proof. Two programs written from one specification can share a misreading. The checks from outside are in [docs/TESTING.md](docs/TESTING.md#9-checks-from-outside).
- No hardware. An Ethernet board as sender (SPEC 16, 17) and a faster book (SPEC 18) are designed, not built.

## How it works

```mermaid
flowchart LR
  G["recorded BX day<br/>(messages)"] --> J["Java 21 book"]
  J --> HL["hash log:<br/>one H per message"]
  G --> M["replay stream:<br/>packets + expected H"]
  HL --> M
  M --> S["sender in C<br/>seeded loss"]
  S -- "line A" --> R["reader thread:<br/>MoldUDP64, A/B arbiter"]
  S -- "line B" --> R
  R -- "bounded queue" --> B["book thread:<br/>ITCH parser, C++ book"]
  B -- "reply per packet:<br/>sequence number, H" --> S
  B --> CL["hash log"]
  CL --- C{"identical?"}
  HL --- C
```

- The file is read as a stream of length-prefixed ITCH 5.0 messages.
- A Python tool groups messages into MoldUDP64 packets and attaches the hash the Java book had after each packet.
- The sender writes every packet on two multicast groups and drops, copies or delays some, decided by a seed so that the outcome can be predicted.
- The receiver decodes, puts the stream back in order, fills gaps from the other line, declares what cannot be filled, and passes messages through a bounded queue to the book thread.
- The book thread applies each message, updates the hash, and answers each packet once with the sequence number and the hash.

Full rules, byte tables and worked examples: [docs/SPEC.md](docs/SPEC.md).

## Quick start

Needs: CMake 3.28 or newer, Ninja, a C++20 compiler, JDK 21, Python 3. Tried with GCC 15.2, Clang 21.1 and 22.1, Apple clang 21, CMake 4.2 and 4.5, OpenJDK 21.0.8 and 21.0.13, Python 3.13 and 3.14; older versions were not tried. The first configure fetches GoogleTest (1.1 MB) and the first Java test run the JUnit launcher (3.2 MB), both with a pinned SHA-256. Sockets are tested on Linux; on a Mac `scripts/linux.sh` runs a command in a pinned Linux image and needs Docker. Fuzzing needs LLVM's own clang (Homebrew `llvm` on the Mac); Apple's has no libFuzzer.

Unit and thread tests, macOS (on Linux use the `linux-` presets and skip brew):

```sh
brew install cmake ninja
cmake --preset mac-debug && cmake --build --preset mac-debug -j4 && ctest --preset mac-debug -j4
```

The Java book, both books on synthetic flows, and the planted bugs:

```sh
scripts/java_build.sh && scripts/java_test.sh
cmake --preset mac-release && cmake --build --preset mac-release -j4
tests/differential.sh --kind hostile --last 100 --build build/mac-release
scripts/planted.sh
```

The Rust book (tried with cargo 1.100.0 only): format, lint and tests, then the whole day against the C++ and Java books, then one-edit mutants of the Rust book. The third and fourth commands need the data file and the two builds above:

```sh
scripts/rust_check.sh --table results/rust-tests.txt
cargo build --release --manifest-path rust/Cargo.toml        # irr_book_rs and hashcmp in rust/target/release
scripts/rust_book.sh          # writes results/rust-book.json
scripts/rust_mutants.sh       # writes results/rust-mutants.json
```

Real multicast between two network namespaces, with loss (on Linux: `sudo scripts/e2e_netns.sh --suite --seed 42`):

```sh
scripts/linux.sh bash -c 'cmake --preset linux-gcc && cmake --build --preset linux-gcc -j4'
scripts/linux.sh --privileged scripts/e2e_netns.sh --suite --seed 42
```

The recorded day. The fetch script asks before it downloads 391 MB; see [docs/DATA.md](docs/DATA.md). The runs print what they compare and write `results/`:

```sh
python3 tools/fetch_data.py
scripts/whole_day.sh
scripts/linux.sh bash -c 'cmake --preset linux-release && cmake --build --preset linux-release -j4'
scripts/whole_day_net.sh
```

The same comparison without the script:

```sh
gzip -dc data/20191230.BX_ITCH_50.gz | build/mac-release/apps/irr_book --hashlog build/cpp.hashlog
gzip -dc data/20191230.BX_ITCH_50.gz | java -Xmx3g -cp build/java irr.Main --hashlog build/java.hashlog
cmp build/cpp.hashlog build/java.hashlog && echo SAME
```

Everything but the recorded day works without the data file. Every preset and test in one go: `scripts/check_all.sh`.

## Results

One historical Nasdaq BX day (Dec 30, 2019) from Nasdaq's public sample files; the network runs replay it with simulated loss. Filled only from files in [results/](results/), each written by the command next to the number; [docs/MEASUREMENT.md](docs/MEASUREMENT.md) says what each number does not mean. `[X]` is not measured.

| Result | Value | Command | File |
|---|---|---|---|
| Messages of the day parsed; unknown types; rejects | 29,156,757; 0; 0 | `scripts/whole_day.sh`: `irr_count`, and `tools/count_types.py` prints the same counts | [day-offline](results/day-offline.json) |
| Messages compared after each one with the Java book, offline; mismatches | 29,156,757; 0 | `scripts/whole_day.sh`: `cmp` of both hash logs | [day-offline](results/day-offline.json) |
| The same over UDP with loss on both lines (disjoint, seeds 42 and 43); mismatches | 29,156,757 and 29,156,757; 0 and 0 | `scripts/whole_day_net.sh` | [day-net](results/day-net.json) |
| Packets lost on one line and repaired from the other (same two runs) | 151,511 of 151,511; 151,548 of 151,548 | `scripts/whole_day_net.sh` | [day-net](results/day-net.json) |
| Messages lost on both lines, reported missing, and equal to the prediction as a set (independent; 1 percent, seeds 42 and 43; 5 percent, seed 43) | 2,636 of 2,636; 2,673 of 2,673; 72,677 of 72,677 | `scripts/whole_day_net.sh --long` | [day-net](results/day-net.json) |
| Messages compared, in those three runs, with the Java book that reads the file without the predicted losses; mismatches | 29,154,121; 29,154,084; 29,084,080; 0 | `scripts/whole_day_net.sh --long` | [day-net](results/day-net.json) |
| Messages compared after each one, Rust book against the Java book and against the C++ book, offline; mismatches in each; final K | 29,156,757 against each; 0 and 0; `81dd040c0e40e29c` | `scripts/rust_book.sh`: `rust/target/release/hashcmp` on the three hash logs, then `cmp` | [rust-book](results/rust-book.json) |
| One-edit mutants of the Rust book on the first 3,000,000 messages, caught by the hash log or the printed lines; survived | 16 of 16; 0 | `scripts/rust_mutants.sh` | [rust-mutants](results/rust-mutants.json) |
| Rust tests, passed; failed (`cargo fmt --check` and `cargo clippy -D warnings` clean) | 25; 0 | `scripts/rust_check.sh --table results/rust-tests.txt` | [rust-tests](results/rust-tests.txt) |
| Executions that hit the best price; that hit the front of the queue; crossed-book events | 578,839 of 578,839; 578,839 of 578,839; 0 | `scripts/whole_day.sh`: the referee line of `irr_book` | [day-offline](results/day-offline.json) |
| Executed shares, trades and dollars against Cboe's published figures, tapes A, B, C; difference | 74,520,612 shares; 715,897 trades; $3,181,533,795.9003; 0 in all twelve figures | `scripts/whole_day.sh`: `tools/tape_volume.py` | [day-offline](results/day-offline.json) |
| Planted bugs caught at the listed place; planted bugs that the referee counters notice | 24 of 24; 5 of 5 | `scripts/planted.sh`; `scripts/referee_controls.sh` | [planted](results/planted.txt), [referee](results/referee.txt) |
| One-edit mutants: killed, do not build, survive with a listed reason, survive without one. Mac (parser to record reader); receiver, in the Linux image | 718, 59, 33 (29 distinct edits), 0 of 810; 158, 28, 43 (41 distinct edits), 0 of 229 | `tools/mutants.py`; `scripts/linux.sh python3 tools/mutants.py --only core/src/receiver.cpp` | [mutants](results/mutants.json), [mutants-receiver](results/mutants-receiver.json) |
| Fuzzing under ASan and UBSan: `fuzz_itch` and `fuzz_book` 2 hours each (at `96d7039`, on top of 30 minutes each at `a662649`); `fuzz_mold` and `fuzz_arbiter` 30 minutes each (at `a662649`); executions; faults found | 4.0 target-hours, 3,050,652,617 executions (itch 2,866,553,851, book 184,098,766), 0; 1.0 target-hour, 1,189,334,983 executions, 0 | `scripts/fuzz.sh --seconds 7200 --targets itch,book`; the 30-minute runs: libFuzzer with the same flags, read by `scripts/fuzz.sh --parse-only` | [fuzz](results/fuzz.json); the 30-minute runs in [LOG.md](LOG.md) |
| Synthetic flows through both books, valid and hostile; differences | 3,000 flows of 5,000 messages; 0 | `scripts/check_all.sh --differential` | [tests-mac](results/tests-mac.txt) |
| Tests: 4 Mac presets, 5 Linux presets, Java; failed | 174, 174, 174, 175; 190, 190, 190, 190, 191; 89; 0 | `scripts/check_all.sh` | [tests-mac](results/tests-mac.txt), [tests-linux](results/tests-linux.txt) |
| End-to-end cases over two network namespaces, 4 builds, seeds 42 and 43; failed | 56; 0 | `scripts/e2e_netns.sh --suite` | [e2e-suites](results/e2e-suites.txt) |
| CI jobs on GitHub Actions; failed. Unit tests with GCC 15.2, Clang 22.1, Clang 22.1 with ASan and UBSan; Java; synthetic flows; planted bugs; end-to-end cases with GCC and TSan builds | 14; 0. 170, 170, 170; 89; 2,000; 24 of 24; 7 and 7 | `.github/workflows/ci.yml`, run 46784217553 on `96d7039` | [ci](results/ci.txt) |
| Latency of any kind | [X] | needs the board and a Linux machine with a wired port |  |

Machine: Apple M5, 10 cores, 16 GB, macOS 26.2 ([env-mac](results/env-mac.json)); the network runs in Ubuntu 26.04.1 LTS in a container on it, 6.12.76-linuxkit, GCC 15.2 ([env-linux](results/env-linux.json)); CI on GitHub's `ubuntu-26.04` and `ubuntu-26.04-arm` runners ([ci](results/ci.txt)). Commits: offline `22476d2`, network `e62bc9c`, fuzzing `96d7039` (itch, book) and `a662649` (mold, arbiter), mutants `94260fa` (the result files name the commit at the end of each run, `f62c6ac` and `c1f5dde`; no file of code or tests differs from `94260fa` to `f62c6ac`); `core/`, `replay/` and `java/src/` are the same files in the first two. The receiver changed after them (`1ead37f`: under overload a gap could time out while its packet waited in the other socket); the fault did not occur in the earlier network runs (`late` is 0 in every run of [day-net](results/day-net.json)). The eight runs without `--long` were repeated on `a645467` ([day-net-a645467](results/day-net-a645467.json)): every run passed, and losses, repairs, missing counts and book hashes are identical; only timing-dependent duplicate counts moved. The 5% `--long` run was not repeated.

## Repository map

| Path | What |
|---|---|
| `core/` | C++20: parser, MoldUDP64, arbiter, queue, receiver, book |
| `java/` | the second book and its tests |
| `rust/` | the third book (Cargo workspace): parser, book, hashes, record reader, program, hash log comparer, tests |
| `replay/` | C11: packets, seeded faults, schedule, reply tracker |
| `apps/` | command-line programs around the core |
| `tests/`, `fuzz/` | tests from the specification, planted bugs, fuzz targets and seeds |
| `tools/`, `scripts/`, `docker/` | data fetch, replay stream, prediction, mutants, test network, builds |
| `results/` | small result files and environment reports, written by commands |
| `docs/` | documents, below |
| [LOG.md](LOG.md), [CLAUDE.md](CLAUDE.md) | engineering log, rules for changes |

| Document | What |
|---|---|
| [SPEC](docs/SPEC.md) | what every part must do, with vectors |
| [TESTING](docs/TESTING.md) | what is tested, with which inputs, and what must come out |
| [MEASUREMENT](docs/MEASUREMENT.md) | how numbers are made and which words may be used |
| [DATA](docs/DATA.md) | sources, terms, checksums |
| [PLAN](docs/PLAN.md) | milestones, stop lines, what is not done |
| [Engineering workflow](docs/AGENT-WORKFLOW.md) | |

## Data and licences

- Data: one historical day, `20191230.BX_ITCH_50.gz`, from Nasdaq's public sample directory. The directory prints no terms, so the file is used locally and never redistributed. No message from it may be in this repository, its tests or its fuzz corpus. Checksums and aggregate counts only.
- Specifications by Nasdaq are linked, not copied.
- Code: [MIT](LICENSE).
- Third-party software and licences: [docs/DATA.md](docs/DATA.md#5-software-and-licences).
