# Measurement

What is measured, how, against what, how the numbers are reported, and which words may be used. Sections 3 to 5 were measured on Dec 1, 2026 (files in [../results/](../results/)); section 6 has not been. Every `[X]` is filled by a command that is printed next to it.

Definitions are in [SPEC.md](SPEC.md) (T and T net of wire in 16.6, histogram in 14.6). Tests are in [TESTING.md](TESTING.md).

## 1. The questions

| # | Question | Kind | Milestone |
|---|---|---|---|
| Q1 | Do the two books agree after every message of the day? | yes or no, with a count | M3 |
| Q2 | Does the receiver repair what can be repaired and report exactly the rest? | yes or no, with counts | M2, M3 |
| Q3 | Does evidence from outside this project agree with the books? | rates and differences | M3 |
| Q4 | How long does the program take to answer a packet, seen from outside? | distribution of T | M4, designed, not built |
| Q5 | How much of that is the program and how much is everything else? | difference from a bare echo, and the inside time in the reply | M4, designed, not built |
| Q6 | What does each setting change (second thread, busy polling, pinning, interrupt moderation)? | differences with intervals | M4, designed, not built |

Speed of the slow book is recorded as a fact (messages per second, offline) and never advertised.

## 2. Environment report

`scripts/env_report.sh` writes one JSON file per session, and every results file names it. A number without its report is not used.

| Group | Fields |
|---|---|
| Code | git commit, clean or dirty tree, compiler and version, build preset, flags |
| Machine | processor model, cores, kernel, distribution, memory; power source (must be mains); governor; C-state limits; turbo on or off; SMT on or off |
| Network | driver and firmware (`ethtool -i`), speed and duplex, coalescing (`ethtool -c`), EEE (`ethtool --show-eee`), interrupt affinity, `net.core.rmem_max`, `net.core.busy_poll` |
| Program | threads, pinning, queue size, spin, consumer |
| Sender | host or board firmware commit, SPI clock as set by the hardware, SDK and FreeRTOS versions, pace mode, grouping window and payload, locate rule, seed and fault settings |
| Data | SHA-256 of the data file, message range or locate set, number of packets |

Left out on purpose: serial numbers, MAC addresses, user names, Wi-Fi names.

## 3. Q1: agreement

1. `gzip -dc data/20191230.BX_ITCH_50.gz | build/mac-release/apps/irr_book --hashlog build/cpp.hashlog > build/cpp.txt`
2. `gzip -dc data/20191230.BX_ITCH_50.gz | java -Xmx3g -cp build/java irr.Main --hashlog build/java.hashlog > build/java.txt`
3. `cmp build/cpp.hashlog build/java.hashlog` prints nothing. `diff <(grep -v '^referee' build/cpp.txt) build/java.txt` prints nothing.
4. `shasum -a 256` of both logs and the final K go into the table; then the logs are deleted.

`scripts/whole_day.sh` does these steps and writes [day-offline.json](../results/day-offline.json); `scripts/whole_day_net.sh` does section 4 and writes [day-net.json](../results/day-net.json).

| Run | Messages | Mismatches | Rejects (all reasons) | Final live orders | Final K | Log SHA-256 equal | Commit |
|---|---|---|---|---|---|---|---|
| offline, whole day | 29,156,757 | 0 | 0 | 0 | `81dd040c0e40e29c` | yes, `bfc044915d324c73...` | `22476d2` |
| over UDP, disjoint loss, seed 42 | 29,156,757 | 0 | 0 | 0 | not printed by `irr_recv` | yes, compared byte by byte | `e62bc9c` |
| over UDP, disjoint loss, seed 43 | 29,156,757 | 0 | 0 | 0 | not printed by `irr_recv` | yes, compared byte by byte | `e62bc9c` |

"Mismatches" counts messages whose H differs. After the first difference later ones mean little, so report the first message number too.

## 4. Q2: loss

One row per run. "Predicted" comes from `tools/predict_faults.py`, which never sees the receiver. "Equal" compares two sets of sequence numbers: the messages of the packets predicted lost on both lines, and the messages the receiver reported missing. The number of gap events can be smaller than the number of lost packets, because neighbours lost together make one event (SPEC 14.4 has two examples at 50,000 ppm).

| Seed | Mode | Drop A, B (ppm) | Copy, delay (ppm) | Packets | Lost on A | Lost on B | Lost on both, predicted | Gap events | Messages missing: predicted, reported | Equal | Kernel drops |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 42 | disjoint | 10000, 10000 | 5000, 5000 | 7,628,503 | 76,076 | 75,435 | 0 | 0 | 0, 0 | yes | 0 |
| 43 | disjoint | 10000, 10000 | 5000, 5000 | 7,628,503 | 76,260 | 75,288 | 0 | 0 | 0, 0 | yes | 0 |
| 42 | independent | 10000, 10000 | 5000, 5000 | 7,628,503 | 76,076 | 76,219 | 784 | 784 | 2,636, 2,636 | yes | 0 |
| 43 | independent | 10000, 10000 | 5000, 5000 | 7,628,503 | 76,260 | 76,025 | 737 | 737 | 2,673, 2,673 | yes | 0 |
| 43 | independent | 50000, 50000 | 0, 0 | 7,628,503 | 381,776 | 380,849 | 19,176 | 19,127 | 72,677, 72,677 | yes | 0 |

If kernel drops are not zero the row is kept and marked: part of the loss was not ours, so "equal" is not expected. Lower the pace and run again; keep both rows.

All rows: whole day, 29,156,757 messages in 7,628,503 packets (grouping window 1 ms, payload 1,400), `window:64`, two threads, gap timeout 50 ms, `scripts/whole_day_net.sh --long`, commit `e62bc9c`. In the first independent run at 1 percent the sender compared 21,884 replies before the first gap and skipped 7,605,835 after it; the receiver's whole hash log (29,154,121 messages) equals the Java book's on the predicted survivors. The closed loop never filled the queue (most batches held: 64 of 1,024) and the kernel dropped nothing.

## 5. Q3: outside checks

| Check | Value | Expected | Explanation of the difference |
|---|---|---|---|
| Executions at the best price | 578,839 of 578,839 | near all | none |
| Executions at the front of the queue | 578,839 of 578,839 | near all | none. The counter can move: with new orders put at the front it reads 471,112 (`scripts/referee_controls.sh`, R1) |
| Crossed-book events, 09:30 to 16:00 | 0 | near 0 | none. With replacements that keep the old price it reads 183,143 (P7) |
| Shares against Cboe, tape A, B, C | 35,311,644; 20,353,274; 18,855,694 | equal or explained | 0; 0; 0 |
| Trades against Cboe, tape A, B, C | 337,985; 144,234; 233,678 | equal or explained | 0; 0; 0 |
| Dollars against Cboe, tape A, B, C | 1,125,624,290.2335; 1,014,224,829.0690; 1,041,684,676.5978 | equal or explained | 0; 0; 0 |
| Third-party book (name, commit), after the release | [X] | same best prices at [X] checkpoints | [X] |

## 6. Q4 and Q5: send to reply

Designed, not built. This section needs the board of SPEC section 16 and a Linux machine with a wired port. Neither is part of this repository today, so every value below stays `[X]`. Runs in network namespaces or in a container are functional tests: no latency number is reported from them.

### 6.1 Setting up

1. Laptop on mains, one Ethernet cable straight to the board, Wi-Fi off, nothing else running. Board fed over USB from the Mac. On the laptop, with the wired interface's name:

   ```sh
   IF=enp0s31f6          # replace
   sudo nmcli con add type ethernet ifname $IF con-name irr ip4 10.77.0.1/24 && sudo nmcli con up irr
   sudo sysctl -w net.core.rmem_max=16777216
   ip -br addr show $IF; sudo tcpdump -ni $IF -c 5 udp port 30777
   ```

2. Environment report.
3. The five rig checks of SPEC 16.8. If one fails, stop.
4. Fix the excerpt with the rules in SPEC section 20, rows 11 to 13, using echo runs only: whole symbols from the start of the day, warm-up until 09:30:00, then at least ten minutes at recorded gaps, speed 1, messages grouped into 500 µs windows. Line A only, no faults. Write the locate set, the window and the grouping down before the first rig run.
5. At least 100,000 timed packets. Reason: a percentile is reported only if at least 100 samples lie above it, so p99.9 needs 100,000.
6. Machine time: 30 runs of about 11 minutes are about 5.5 hours. They run unattended.
7. During the runs the Mac and the laptop have no network between them (one cable, Wi-Fi off). Both scripts read the same order file. `irr_recv` and `irr_echo` end by themselves at the end of session, so the laptop's script goes on to the next condition; the Mac's script waits 15 seconds between runs and then feeds the board again. Run k on the Mac and run k on the laptop belong together only if the message counts are equal and flag bit 3 (bare echo) agrees with the order file; otherwise both are invalid.

### 6.2 Design

- Conditions: `echo` (baseline), `rig-1` (one thread), `rig-2` (two threads).
- 10 runs of each condition, interleaved in a fixed shuffled order written down before the first run, so that slow drift hits all conditions alike.
- The sender is open loop: it sends at the due time whether or not replies come. A closed-loop sender waits for a slow receiver, so it stops asking exactly when the answer would be bad, and its p99.9 is too good. Window mode is therefore never used for T.
- Send error is recorded for every packet. If its p99.9 is above 100 µs, or the ring ever ran empty, the run is invalid and said so.
- Unstamped replies are left out of T and their share is printed. If it is above 1 percent in any condition, the grouping window is too small for this machine: apply SPEC section 20, row 11, and start again.

### 6.3 Statistics

- For each run: p50, p90, p99, p99.9, max of T and of T net of wire; the same for send error; the same for the inside time.
- For each condition: the median over 10 runs of each percentile, and the smallest and largest run. Percentiles are never averaged across runs, and runs are never pooled to make a tail look smoother.
- Baseline difference at the median, on T net of wire: median(rig) - median(echo), with a 95 percent interval from a bootstrap over **runs** (10,000 resamples, the run is the unit). It is a difference of medians, not the median of differences.
- No difference of tails is reported as a single number: subtracting two p99.9 values means nothing. Show both.
- Resolution is 1 µs (timer) plus the stamp error. Report it in the table. Do not print decimals finer than that.

### 6.4 Tables

Rig checks:

| Check | Result |
|---|---|
| Stamp error under load, µs: p50, p99.9, max | [X], [X], [X] |
| SPI clock set by the hardware | [X] MHz |
| Packet rate ceiling | [X] packets a second |
| USB feed rate | [X] KB/s |
| Known delay 50, 100, 200 µs: movement of the median | [X], [X], [X] |
| Wrong-hash test: hash_bad of matched timed replies | [X] of [X] |
| Fault parity digest | [X] |

Send to reply, µs, recorded gaps, 500 µs grouping (or [X]), [X] packets a run, 10 runs, median over runs (smallest to largest):

| Condition | T p50 | T p90 | T p99 | T p99.9 | T max | T net of wire p50 | T net of wire p99.9 | Unstamped | Send error p99.9 | hash_bad |
|---|---|---|---|---|---|---|---|---|---|---|
| echo | [X] | [X] | [X] | [X] | [X] | [X] | [X] | [X] | [X] | n/a |
| rig, 1 thread | [X] | [X] | [X] | [X] | [X] | [X] | [X] | [X] | [X] | [X] |
| rig, 2 threads | [X] | [X] | [X] | [X] | [X] | [X] | [X] | [X] | [X] | [X] |

Rig minus echo at the median of T net of wire: [X] µs (95 percent interval [X] to [X]).

Where the median goes, µs:

| Condition | T net of wire, median | Inside the program, median | The rest (difference of the two medians, indicative) |
|---|---|---|---|
| rig, 2 threads | [X] | [X] | [X] |

"The rest" is the W5500, the network card, interrupt moderation, the kernel, wake-ups and the RP2040.

Settings, one change at a time, only if time allows (Q6): default; pinned threads; `busy_poll`; coalescing off; performance governor. Include the settings that changed nothing.

### 6.5 What to expect

| Part | Rough size | Basis |
|---|---|---|
| Wire time for a small packet and its reply | about 16.5 µs | 8.96 + 7.52, arithmetic |
| Stamp error | a few µs | guess until measured |
| Kernel path on an old laptop | tens to a few hundred µs | guess until measured |
| The book update | around 1 percent of T (an earlier, unconfirmed estimate) | guess until measured |

So the book will probably not be visible in T. That is the result, not a failure.

## 7. Baselines

| Number | Baseline |
|---|---|
| Agreement | the same comparison with each planted bug (it must fail) |
| Gaps | the prediction from the seed |
| T, T net of wire | the bare echo on the same cable, interleaved |
| T under a setting | the same rig without the setting |
| Book speed (only M5) | the slow book on the same machine, same file, same counters |

## 8. Reporting a disappointing result

Publish it in the same table, with the cause if known. Sentences to adapt:

- "The books differ first at message [X], a `[X]` for locate [X]. The C++ book [X], the Java book [X]; the specification says [X]. Fixed in commit [X]; the test is T3.[X]."
- "[X] percent of executions did not hit the front of the queue. [X] percent of those are [X]. The rest are not explained."
- "Shares on tape [X] are [X] fewer than Cboe's figure. [X] and [X] were checked; the cause is unknown."
- "The rig is not distinguishable from a bare echo on this machine: the difference at the median is [X] µs, interval [X] to [X]. The kernel and the network card are nearly all of the time."
- "Two threads are slower than one at the median by [X] µs. The queue hand-off costs more than it saves at this rate."
- "The run is invalid: the feed ran empty [X] times. No latency is reported for it."

Never: drop the bad run, change the excerpt after seeing the result, report the best of several runs, call an unexplained difference noise, or leave `[X]` out of a sentence so that it reads as if it were measured.

## 9. Words

| Do not write | Because | Write instead |
|---|---|---|
| low latency, ultra-low latency, fast (before M5) | kernel sockets, and nothing is timed | the numbers, with "send to reply" |
| wire-to-book, tick-to-book, wire-to-wire, tick-to-trade | the book update never appears on the wire; there is no order | send to reply |
| recorded packets, live feed, real feed | the file holds messages; packets, lines and losses are ours | recorded messages, replayed with simulated loss |
| at recorded arrival times | the file has exchange timestamps | at the gaps between exchange timestamps |
| redundant lines, failover | one file, one cable | a second, simulated line |
| hardware-in-the-loop, HIL | the board tests a program, it does not simulate a plant | hardware test rig, and only once one exists |
| real time, hard real time, deterministic | no deadline is proved | paced by a hardware timer, send error [X] µs p99.9 |
| lock-free | the queue uses a mutex | bounded queue |
| device driver, embedded Linux | a user-space SPI driver on a microcontroller is neither | firmware in C under FreeRTOS |
| proved correct, bug-free, 100 percent | tests | "[X] mismatches in [X] messages" |
| independent (alone) | both books follow one specification and come from the same project | separate; "written from the specification, without reading the C++" |
| production, users, trading system | none | |
| hours of fuzzing, without the number and the findings | | "[X] h of fuzzing, [X] faults found and fixed" |
| STM32, Cortex-M4, RP2040, FreeRTOS, firmware | no board is built | "designed, not built" |
| zero-copy, kernel bypass, DPDK, FPGA | none here | |
| security | fuzzing one's own parser is testing | fuzzed under ASan and UBSan |

A sentence with a number names the machine, the data and the count in the same place: "[X]M messages of one Nasdaq BX day", "in two Linux network namespaces on [machine or CI image]".
