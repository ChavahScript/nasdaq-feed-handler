# ITCH Replay Rig

The goal: a C++20 order book that consumes one recorded Nasdaq BX day over UDP multicast on Linux, through two lossy lines, and agrees after every message with a second book written separately in Java 21.

**Status, Dec 1, 2026: specification and test plan only. Nothing is built, nothing is measured.** The state of each part is in [docs/PLAN.md](docs/PLAN.md); the engineering log is [LOG.md](LOG.md).

## Why it exists

An order book that runs on made-up orders inside one process and prints a speed does not show that the book is right. This project takes the questions in the other order:

1. **Right first.** Two books, two languages, one specification. A 64-bit hash of every live order is compared after each recorded message (about 29 million, an estimate; the count is [X]).
2. **Then the network.** The same messages arrive over two lossy UDP lines. What one line loses the other repairs; what both lose is reported, and the report is compared with what the seed predicts.
3. **Then evidence from outside.** The exchange's own matching and Cboe's published volume check what two programs from one specification could both get wrong.

## What it does not claim

- No latency and no speed. Nothing is timed. The network part runs between two Linux network namespaces, in a container and in CI.
- Not real redundancy. Lines A and B are copies made by our own sender, with simulated loss.
- Not recorded packets. Nasdaq's sample file holds messages with exchange timestamps. Packets, lines and losses are ours.
- Not a feed handler you could connect to an exchange: no re-request, no snapshot, no recovery after a declared gap.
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

The commands below are the target. **None of them works yet**; each block says from which stop line it works.

Stop line 1, not working yet (macOS; on Linux use the `linux-` presets and skip brew). The fetch script asks before it downloads 391 MB; see [docs/DATA.md](docs/DATA.md).

```sh
brew install cmake ninja
cmake --preset mac-debug && cmake --build --preset mac-debug && ctest --preset mac-debug
python3 tools/fetch_data.py
cmake --preset mac-release && cmake --build --preset mac-release
gzip -dc data/20191230.BX_ITCH_50.gz | build/mac-release/apps/irr_count
```

Stop line 2, not working yet (Linux, or a Linux container on macOS):

```sh
sudo scripts/e2e_netns.sh --mode disjoint --seed 42
```

Stop line 3, not working yet:

```sh
scripts/java_build.sh && scripts/java_test.sh
gzip -dc data/20191230.BX_ITCH_50.gz | build/mac-release/apps/irr_book --hashlog build/cpp.hashlog
gzip -dc data/20191230.BX_ITCH_50.gz | java -Xmx3g -cp build/java irr.Main --hashlog build/java.hashlog
cmp build/cpp.hashlog build/java.hashlog && echo SAME
```

Without the data file every unit test, the fuzz targets, the differential tests on synthetic flows and the end-to-end test in network namespaces are meant to run.

Needs: CMake 3.28 or newer, Ninja, a C++20 compiler (GCC 13+ or Clang 17+), JDK 21, Python 3. Sockets and threads are tested on Linux. Fuzzing needs LLVM's own clang; Apple's has no libFuzzer.

## Results

Filled only by commands; [docs/MEASUREMENT.md](docs/MEASUREMENT.md) says how, and what each number does not mean. `[X]` is not measured.

| Result | Value | Stop line |
|---|---|---|
| Messages parsed, rejects | [X], [X] | 1 |
| Fuzzing: hours, executions, faults found and fixed | [X], [X], [X] | 1 |
| Seeded losses on one line, repaired from the other | [X] of [X] | 2 |
| Messages lost on both lines, reported missing and equal to the prediction | [X] of [X] | 2 |
| Messages compared after each one, mismatches against the Java book | [X], [X] | 3 |
| The same over UDP with loss | [X], [X] | 3 |
| Planted bugs caught at the listed message | [X] of [X] | 3 |
| Executions that hit the front of the queue at the best price | [X] of [X] | 3 |
| Executed shares against Cboe's published volume, tape A / B / C | [X] / [X] / [X] | 3 |

Machine: [X]. Commit: [X].

## Repository map

Only the documents exist today; the other paths are where the specification puts them.

| Path | What |
|---|---|
| `core/` | C++20: parser, MoldUDP64, arbiter, queue, receiver, book |
| `java/` | the second book and its tests |
| `replay/` | C11: packets, seeded faults, schedule, reply tracker |
| `apps/` | command-line programs around the core |
| `tests/`, `fuzz/` | tests from the specification, planted bugs, fuzz targets and seeds |
| `tools/`, `scripts/`, `docker/` | data fetch, replay stream, prediction, test network, builds |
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
