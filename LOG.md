# Engineering log

Newest entry at the bottom. Only what is true. Numbers come with the command that printed them. Failed runs stay. No personal details, serial numbers, MAC addresses, user names or network names.

## Form

```text
### YYYY-MM-DD  topic (milestone)
Changed:
Ran (command -> last line of output):
Numbers (value, command):
Found and fixed:
Not checked:
Open questions:
```

A fault found by fuzzing or by comparison:

```text
FAULT  YYYY-MM-DD  found by (target, seed, command)  smallest input  cause  fixed in  test added
```

## Entries

### 2026-12-01  specification drafted and checked (before M0)

Changed: the specification, test plan, data notes and measurement rules were drafted on Nov 30, 2026 and checked on Dec 1, 2026 against the primary sources; what can be computed was recomputed separately. On Dec 1 the plan became milestones with done-when lists, and the board (SPEC 16, 17) and the fast book (SPEC 18) were marked designed, not built. No code exists.

Recomputed and equal, by scratch programs that are not in this repository:

| What | Languages |
|---|---|
| H and K of G1 | Python, Java, C++ |
| contributions, V, F, SHA-256 of the G1 files, packet, record, reply and fault vectors, first differences of the planted bugs, order of checks | Python, against the draft's C++ and Java values |
| fault plan table, send counts and digests | C and Python |
| schedule, tracker and histogram vectors | C |
| field tables of SPEC 4.4 | against four Nasdaq PDFs |
| counts of the first 196,034 messages (first 2 MB of the file) | Python |

Found and fixed: arbiter rules R2 and R4 (one wrong end number and the stream never ended; S18 and S19 added); lost packets were compared as events instead of sequence numbers; hashes were compared after a gap; the echo test covered the time before the first order; a planted queue bug that no test catches was replaced (0 caught in 1,000 runs); the fuzz command failed on a fresh clone; the signal handling used a call that is not async-signal-safe; `.gitignore` hid `*.bin` seeds. T2.36b and `irr_fault_plan` with vectors were added.

Machine: macOS 26.2 on Apple M5, 16 GB; Apple clang 21.0.0; Homebrew clang 23.1.5 (links libFuzzer, Apple's does not); OpenJDK 21.0.8; uv 0.13.8; Docker CLI 29.4.0; cmake and ninja were not installed on Nov 30.

Not checked: the terms of the data; what a replacement does to queue priority on BX; whether the file ends with the empty record; anything that needs the whole file (only its first 2 MB and last 8 bytes were read); everything in SPEC 16 to 18 that needs hardware, and prices and stock there; whether the namespace script works in Docker Desktop's virtual machine; action versions for CI; every row marked `CHECK:`.

Open questions: SPEC section 20, rows 1 to 4, are answered by the first whole-day run.

### 2026-12-01  code, tests, integration and the whole day (M0 to M3)

Changed: parser, book, decoder, arbiter, queue, receiver, replay core, sender, the Java book, tests, fuzz targets, tools, scripts and CI were written from the specification (commits `ba3a558` to `a662649`). Then all of it was brought together, run over the recorded day, and the documents were filled.

First integration (commit `a662649`, before anything was changed): `ctest` in mac-debug, mac-release and mac-asan 162 of 162, mac-tsan 163 of 163; in the Linux image linux-gcc, linux-clang, linux-release and linux-asan 163 of 163, linux-tsan 164 of 164; Java 84 of 84; linux-fuzz and mac-fuzz build. No test failed, so no test was changed to make it pass.

First whole-day run (commit `c0f24ad`): `cmp build/cpp.hashlog build/java.hashlog` and `diff` of the printed lines printed nothing. 29,156,757 messages, K `81dd040c0e40e29c`, SHA-256 of both hash logs `bfc044915d324c734ea1bf2038b61fb357d4b9a6beafce5677f1e34c032ba077`. There was never a first difference to look for.

Ran (the final runs; each wrote its file in `results/`):

| Command | Commit | Result |
|---|---|---|
| `scripts/check_all.sh --differential` (Mac) | `22476d2` | mac-debug 174 of 174; mac-release 174 of 174; mac-asan 174 of 174; mac-tsan 175 of 175; Java 89; 3,000 synthetic flows, no difference |
| `scripts/linux.sh scripts/check_all.sh` | `22476d2` | linux-gcc 175 of 175; linux-clang 175 of 175; linux-release 175 of 175; linux-asan 175 of 175; linux-tsan 176 of 176 |
| `scripts/e2e_netns.sh --suite`, 4 builds, seeds 42 and 43 | `22476d2` | 56 cases passed, 0 failed |
| `scripts/planted.sh` | `22476d2` | 24 of 24 caught at the listed place |
| `scripts/referee_controls.sh` | `e62bc9c` | 5 of 5 bugs move their counter |
| `tools/mutants.py` | `584c18e` | 810 mutants: 716 killed, 59 do not build, 35 survive with a listed reason |
| `scripts/fuzz.sh` (two at a time) | `a662649` | itch 709,197,755 in 1,801 s, 172 edges; book 24,787,446 in 1,801 s, 574 edges; mold 1,168,238,989 in 1,801 s, 42 edges; arbiter 21,095,994 in 1,801 s, 315 edges; 0 findings. `core/` and `fuzz/` did not change after that commit. Run with the same flags before the script existed; the script then read the logs (`--parse-only`) |
| `scripts/whole_day.sh` | `22476d2` | 29,156,757 messages, 0 mismatches, 0 rejects, all twelve Cboe figures equal |
| `scripts/whole_day_net.sh --long` | `e62bc9c` | 9 runs, all passed; 0 kernel drops |

A fresh clone of commit `4fc667e`, following the quick start of the README block by block (without `brew install`, and with the data file copied in instead of downloaded again): 174 of 174 tests, Java 89 of 89, 100 hostile flows without a difference, 24 of 24 planted bugs, 7 of 7 end-to-end cases, `scripts/whole_day.sh` and `scripts/whole_day_net.sh` (8 runs) with exit code 0.

Numbers that are not in `results/`:

| What | Value | Command |
|---|---|---|
| Invariants of SPEC 7.5 under ASan and UBSan, every 100,000 messages of the day | none broken, same K, exit code 0 | `gzip -dc data/20191230.BX_ITCH_50.gz \| build/mac-asan/apps/irr_book --check-every 100000` |
| Both programs on 15 inputs times 25 argument lists | 60 of 375 differed before the fix below, 0 after it | scratch script |
| A flow made of the fuzzer's own corpus for the book, 36,713 messages with every reject reason but `empty` | hash logs and lines identical | scratch script, `fuzz/corpus/book` |
| `--queue 1` and `--queue 2`, 50,000 synthetic messages, disjoint and independent, also TSan | pass; up to 46,543 pushes had to wait | `scripts/e2e_netns.sh --book --queue 1 --mode independent --seed 43` |
| `--threads 1`, disjoint and independent | pass | `scripts/e2e_netns.sh --book --threads 1 --mode independent --seed 42` |
| Replacements that keep the price | 2,709 of 1,741,672 | scratch script |

Found and fixed:

```text
FAULT  2026-12-01  found by 375 combinations of input and arguments through both programs  smallest input: any file with --checkpoint 0
       cause: SPEC 15 named neither a range for N nor a meaning for 0; irr_book took 0 as "never" and any 64-bit number, irr.Main refused 0,
       took a sign and digits of other scripts, and refused 2^63 and more  fixed in e91ad6f (SPEC 15, both programs)
       tests added: BookProgram.WrongUsage, MainTest.wrongUsage, MainTest.largestNumbers
FAULT  2026-12-01  found by one-edit mutants, not by a failing run: tests that were missing. Code unchanged.
       cause: vectors with small numbers only. Sequence numbers above 255 (packet build, heartbeat), records above 255 bytes, inputs above 1 MiB,
       the exact loss threshold, a too small output buffer, a schedule cap of 1 ns, a gap timeout of 0, invisible type bytes and the exit code of irr_count
       tests added in 3e40a4d and b3c1f9a
FAULT  2026-12-01  found by one-edit mutants: check_invariants() had never been seen to return false
       fixed in 697ec40: seven planted bugs I1 to I7, each with its message in G1
```

Runs that failed, kept:

- One-edit mutants before the new tests (an earlier form of `tools/mutants.py`, without sanitizers): 849 mutants, 669 killed, 86 did not build, 18 ran into the time limit, 76 survived. The survivors are the source of the two entries above; the rest are listed with a reason in `tests/mutants_accepted.tsv`.
- `scripts/e2e_netns.sh --mode independent --book --seed 43 --queue 1 --pace window:1000`: FAIL. With 1,000 packets on their way and a queue of one batch the receiver's socket buffers (425,984 bytes, the cap of the container) overflowed: 45,977 kernel drops, 19,788 messages reported missing where 5 were predicted. Delivered and missing messages add up to 50,000, so nothing went uncounted. This is what MEASUREMENT 4 says about kernel drops; it is not a supported setting.
- `scripts/referee_controls.sh`, first version: R3 expected `crossed` to rise. It did not and cannot (the lowest bid and the highest ask cross less often). The expectation was wrong, the control now names only `exec_best_price`.
- The first two forms of the mutant runner ended a test that hung but not the program that the test had started: nine `irr_book` mutants in endless loops ran for up to 67 minutes next to everything else and were found only when the machine was cleaned up. Fixed in `tools/mutants.py` (the whole process group is ended); the sweep was run again and gave the same four numbers.
- Because of that and of other work on the same Mac the load was above 30 during most runs; no timing is reported from any of them.

Not checked: CI (nothing was pushed, so nothing ran on x86-64 or on GitHub's arm64 runners); `fuzz_itch` for more than 30 minutes; anything above window 64 at full length; the third-party book (O4); Nasdaq's and Cboe's terms; every row of [docs/PLAN.md](docs/PLAN.md) section 9.

Open questions: none in SPEC section 20, rows 1 to 4; they are answered there.

### 2026-12-01  review of the code for correctness and safety (after M3)

Changed: the receiver got its first tests without network namespaces, `test_receiver` (T2.41 to T2.53, Linux only, loopback multicast with TTL 0), written after `receiver.cpp` had been read. Each finding below has a test that failed before the change.

Found and fixed:

```text
FAULT  2026-12-01  found by test_receiver T2.53 (written for it; failed 3 runs of 3 before the change)  smallest input: queue 1, book thread
       held 300 ms > gap timeout 100 ms; line B sends 1, 2, 5, 3, 100 heartbeats, 4
       cause: SPEC 12.2 ticked the arbiter after every turn. The gap timeout runs on the reader's clock; a reader that waits on a full
       queue, or stops a turn at its cap of 64, can time out a gap whose packet is already waiting, unread, in a socket. Gap 4-4 was
       declared, packet 4 counted `late`, and the book turned stale for a packet that had arrived
       fixed in the commit that adds T2.53: tick only when a poll with timeout 0 finds both sockets empty (SPEC 12.2 changed, reason there)
       test added: T2.53
FAULT  2026-12-01  found by reading tests/mutants_accepted.tsv  smallest input: the mutant `i <= out.session.size()` in mold.cpp
       cause: two surviving mutants were accepted as harmless ("the extra byte lands in the next field"; "reads the first reject
       counter") but are an index one past a std::array inside a larger object: undefined behaviour that ASan cannot see, because
       the byte is still addressable. test_mold with that mutant passed under ASan and UBSan and stopped with SIGTRAP (exit 133)
       once libc++ checked its bounds (`-D_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_FAST`); without the mutant it passed
       fixed: every sanitizer preset also defines `_GLIBCXX_ASSERTIONS` and that hardening mode (cmake/IrrSanitizers.cmake);
       mac-asan 174 of 174 and linux-asan 188 of 188 pass with them; both entries left the accepted list
FAULT  2026-12-01  found by tools/mutants.py with 2 workers on the receiver (one worker stopped: test_receiver failed without a mutant)
       cause: in this review's own tests. Every test used a fixed group and port, so two test programs running at once on one machine
       heard each other: two copies of the committed tests run side by side failed 3 times of 3 (T2.41, T2.42, T2.46, T2.47, T2.48)
       fixed: groups derived from the process id and a port chosen by the kernel; three programs side by side pass 3 times of 3.
       The kills of that mutant run are not used; it was run again
```

Ran (command -> result):

| Command | Commit | Result |
|---|---|---|
| `ctest -R '^test_receiver/'` in linux-gcc, linux-clang, linux-asan, linux-tsan (image of `scripts/linux.sh`) | `1ead37f` | 13 of 13 each; 15 repetitions under TSan and ASan, 0 failed |
| `tools/mutants.py --only core/src/receiver.cpp --workers 2` in the image, first run | `1ead37f` | discarded: one worker stopped at its baseline (the fault of the fixed ports below), so its kills say nothing |
| the same, after the fixes of this review | copies of `94260fa`; the file names `c1f5dde`, the HEAD at the end | 229 mutants: 157 killed, 1 by the time limit, 28 do not build, 43 survive (41 distinct edits), each listed with a reason in `tests/mutants_accepted.tsv`; exit code 0 ([mutants-receiver](results/mutants-receiver.json)) |
| `uv run --no-project --python 3.13 tools/mutants.py --workers 2` (Mac) | copies of `c1f5dde`; the file names `f62c6ac` | 810 mutants: 701 killed, 17 by the time limit, 59 do not build, 33 survive (29 distinct edits), 0 without a reason; exit code 0 ([mutants](results/mutants.json)). Before: 716, 59, 35 at `584c18e` |
| mac-asan with libc++ bounds checks, all tests (scratch build directory) | `1ead37f` | 174 of 174 |
| `scripts/linux.sh scripts/check_all.sh --jobs 3 --out ...` | `ce93ad7` (no code differs from `92ff1fa`) | linux-gcc, linux-clang, linux-release, linux-asan 190 of 190 each; linux-tsan 191 of 191; linux-fuzz built without a warning; Java 89 ([tests-linux](results/tests-linux.txt)) |
| `scripts/check_all.sh --differential --out ...` | `92ff1fa` | mac-debug, mac-release, mac-asan 174 of 174; mac-tsan 175 of 175; mac-fuzz built without a warning; Java 89; 3,000 synthetic flows, no difference ([tests-mac](results/tests-mac.txt)) |
| `scripts/fuzz.sh --seconds 7200 --targets itch,book --logs build/fuzz-logs-2h` in a worktree held at `96d7039` (commits landed in the repository during the run), from the committed seeds and the corpora of the 30-minute runs; then `scripts/fuzz.sh --parse-only --logs ... --targets itch,book --out results/fuzz.json` | `96d7039` | `fuzz_itch` 2,866,553,851 executions in 7,201 s, 172 edges, 179 features; `fuzz_book` 184,098,766 in 7,201 s, 574 edges, 3,604 features; 0 findings, exit code 0 ([fuzz](results/fuzz.json)). The parser, the book and `fuzz/` are unchanged since; the bounds checks of `cmake/IrrSanitizers.cmake` came later and were not in these builds |
| `scripts/linux.sh --privileged scripts/e2e_netns.sh --suite --seed 42` and `43`, builds linux-gcc, linux-release, linux-asan, linux-tsan | `92ff1fa` | 56 of 56 cases pass; every line of output equal to the run at `22476d2` but the commit ([e2e-suites](results/e2e-suites.txt)) |

Overload, measured (the run kept as failed in the entry above, repeated; `build/` holds the JSON lines):

| Command | Receiver of | Runs | Result |
|---|---|---|---|
| `scripts/linux.sh --privileged scripts/e2e_netns.sh --mode independent --book --seed 43 --queue 1 --pace window:1000 --build linux-release` | `1ead37f` | 4 | FAIL each, as expected: kernel drops 46,678 to 47,202; on both lines datagrams received + kernel drops = datagrams sent (heartbeats and end packets included); `late` 0; 154 to 177 gaps declared by pending overflow; missing 20,307 to 20,603 of 50,000 where 5 were predicted; the session ended |
| the same, in a worktree of `96d7039` | `96d7039` | 3 | the same picture: missing 20,900 to 21,544, `late` 0 |
| `scripts/linux.sh --privileged scripts/e2e_netns.sh --suite --seed 42 --build linux-gcc` | `1ead37f` | 7 cases | pass |

In these runs the time-out path of T2.53 did not occur (`late` 0 with both receivers): with 1,000 packets on their way the socket buffers overflowed (425,984 bytes each in the container), and the pending limit of 256 declared the gaps first.

Not checked: the whole day over the network since the receiver changed (`scripts/whole_day_net.sh`, a long run; the end-to-end suites above and CI did run); the receiver's mutants on x86-64; `irr_echo`, which has no test (it serves timing runs only); the Java book line by line (the differential and whole-day comparisons stand in).

Open, found and not changed (no test could show them failing in a run of this project, or the change belongs to the owner):

- `scripts/fuzz.sh` and `tools/mutants.py` write `git rev-parse HEAD` after the run, not the commit that was built. While commits land during a run the file names a later commit: both mutant files of this review do. The fuzz runs of this review were made in a separate worktree held at one commit for that reason.
- `tools/mutants.py`: a worker whose copy fails its baseline stops without a message (`SystemExit` in a thread), and the run then prints "only 229 of 229 were run".
- `irr_recv --start-seq 0` with an end of session at 0 makes the end reply's last sequence 2^64 - 1 (next - 1 wraps). SPEC 1 starts sequence numbers at 1, SPEC 15 lets the option take 0.
- `irr_schedule_due` multiplies acc / num by den before it can know that the product fits; with num 1, den above 213,503 and a whole day of uncapped gaps (86,400 s) the due time wraps. SPEC 14.2 gives den no upper limit; the runs use 1/1.
- Under a flood that never lets a socket empty, gaps are declared only by pending overflow (SPEC 12.2, as changed here); with a hostile sender and no pending data a gap stays open until the flood stops.

### 2026-12-01  review of claims, reproducibility and presentation (after M3)

Changed: documents only, and `results/ci.txt`. No code. The session had not seen the work being made; it read the repository and the CI logs, cloned commit `96d7039` into an empty folder and followed the README from there.

Ran (command -> last line of output), in the fresh clone of `96d7039` on the Mac of [env-mac](results/env-mac.json):

| Command | Result |
|---|---|
| `cmake --preset mac-debug && cmake --build --preset mac-debug -j4 && ctest --preset mac-debug -j4` | 100% tests passed out of 174, no warning |
| `scripts/java_build.sh && scripts/java_test.sh` | 89 tests successful, 0 failed |
| `tests/differential.sh --kind hostile --last 100 --build build/mac-release` | 100 flows of 5000 messages, seeds 1 to 100: no difference |
| `scripts/planted.sh` | all 24/24 caught at the listed place |
| `scripts/linux.sh --privileged scripts/e2e_netns.sh --suite --seed 42` (after the linux-gcc build in the image) | 7 cases pass; every packet count, loss count and hash equal to the first block of `results/e2e-suites.txt` |
| `python3 tools/fetch_data.py --check-only` (the data file copied in) | size, gzip CRC, SHA-256, uncompressed bytes and first record ok |
| `scripts/whole_day.sh` | exit 0; `results/day-offline.json` differs from the committed one only in the commit and the seconds of each step |
| `scripts/referee_controls.sh --table <scratch file>` | exit 0; equal to `results/referee.txt` line by line |
| mac-debug `ctest` and `scripts/java_test.sh` at `a662649` | 162 of 162 and 84 of 84, as the entry above says |
| `uv run --no-project --python 3.13 tools/mutants.py --list` | 810 mutants; the 31 survivor texts of `results/mutants.json` occur 35 times |
| `uv run --no-project --python 3.13 python tools/loc.py` | the counts of SPEC 1 |

Numbers recounted by scratch programs that are not in this repository, against DATA.md section 1: 196,034 whole messages in the first 2,097,152 compressed bytes; the counts by type and by market category; 34 test issues; highest locate 8,906; last timestamp 09:20:16.681325010; no timestamp going backwards; the six system events of the day; 2,709 of 1,741,672 replacements at the same price. All equal. A search of the day for every 16-byte piece of the fuzz seeds and of `tests/data/g1.hex` found two, both inside G1's `R` message after its stock name (spaces, market `N`, round lot 100, `N`, `C`, `Z `, `P`, `N`): common field values, not a copied message; the first 16 bytes of that message are not in the day.

CI: three runs had already happened, although the entry above says nothing was pushed: 46748324831 on `a662649` (cancelled by the next push while `differential` ran; the other 13 jobs passed), 46749907615 on `c0f24ad` (14 of 14 green) and 46784217553 on `96d7039` (14 of 14 green). Summary in `results/ci.txt`. This review pushed twice to see CI: run 46789047091 on `df741c2` and run 46790706836 on `c1f5dde`, both 14 of 14 green, with the receiver tests of the code review (T2.41 to T2.54) under TSan on x86-64 and arm64.

Found and fixed (documents): the README, PLAN and AGENT-WORKFLOW said that CI had not run; the README gave minimum compiler and Python versions that nothing had tried; `results/fuzz.json` names `scripts/fuzz.sh` at a commit before the script existed (the README now says that the runs used its flags and that the script read their logs); 35 surviving mutants in the README against 31 in `results/mutants.json` (31 distinct edits, one of them at five places; both are now given); AGENT-WORKFLOW gave the owner "reads everything" next to "no person has read the code", and read commit times as writing times; the README described H as "a hash of every live order". PLAN keeps the box for ASan and UBSan with GCC open: no preset builds the unit tests that way.

Not checked: `scripts/whole_day_net.sh` in the fresh clone (another long run of this project was going on; at `96d7039` the code it runs is the same as at `4fc667e`, where the earlier fresh clone ran it; the receiver changed afterwards, in `1ead37f`, and the whole day has not run over the network since); `tools/mutants.py` and `scripts/fuzz.sh` (long runs); Cboe's file (not downloaded, so the twelve published figures were not read again); GCC 13, Clang 17 or Python 3.12.

Open questions: none.

### 2026-12-02  network runs repeated after the receiver change (after M3)
Changed: results/day-net-a645467.json added; README results note updated. No code changed.
Ran (command -> last line of output): `scripts/whole_day_net.sh --out results/day-net-a645467.json` at `a645467` -> `pass independent, book, seed 43` (8 of 8 runs passed, exit 0).
Numbers (value, command): seed 42 at 1% loss per line: 150,727 packets repaired from the other line (76,076 + 76,219 lost, 784 on both), 2,636 missing messages predicted and 2,636 reported, book hash f0bbadbd1f07fad6, as in results/day-net.json. Compared field by field with results/day-net.json (e62bc9c): losses, repairs, gap events, missing counts, book hashes and pass flags are identical in all 8 runs; only `arbiter.dup` (duplicates seen, timing-dependent) and run 4's datagram counts (by 1) differ.
Found and fixed: nothing.
Not checked: the 5% `--long` run (run 9 of results/day-net.json) was not repeated.
Open questions: none.

### 2026-12-01  third book in Rust (after M3)
Changed: `rust/` (Cargo workspace: `irr-core` with mix, parser, book; `irr-book` with the record reader, the program `irr_book_rs` and `hashcmp`), `scripts/rust_check.sh`, `scripts/rust_book.sh`, `scripts/rust_mutants.sh` with `scripts/rust_mutants.list`, a `rust` job in `.github/workflows/ci.yml`, SPEC 8.1, TESTING (CI table and a paragraph), PLAN, AGENT-WORKFLOW, CLAUDE.md commands, README. Base commit `04bfaa2`.
Who wrote what: one session wrote the book and its tests; there is no separate test writer. The answer keys are the vectors printed in SPEC and TESTING (the 22 rows of G1 are transcribed into `rust/irr-core/tests/data/g1_data.rs`) and, for the whole day, the committed results of the C++ and Java books.
Read before the book was finished: `docs/SPEC.md` (sections 1 to 8 and 15), `docs/DATA.md`, `docs/TESTING.md` (sections 2, 5, 6, 9), `CLAUDE.md`, README, PLAN, AGENT-WORKFLOW, the end of this log, `scripts/whole_day.sh` (to see how the other two books are run and what they write), the first lines of `build/java.txt` (the checkpoint line format) and `results/day-offline.json`. Not opened at any time: `core/`, `apps/`, `java/`, `tests/` and `fuzz/`. The first comparison of the whole day agreed, so there was no difference to explain and nothing from those paths was read afterwards.
Ran (command -> last line of output): `scripts/rust_check.sh --table results/rust-tests.txt` -> `tests passed: 25`; `scripts/rust_book.sh` at `26bfb85` -> `everything_agreed: true`; `scripts/rust_mutants.sh` at `26bfb85` -> `{"mutants": 16, "caught": 16, "survived": [], "crashed": [], "did_not_build": []}`; `scripts/rust_check.sh` in a fresh clone of `2cbd52d` -> 7 and 18 tests passed, no warning.
Numbers (value, command): 29,156,757 messages compared against the Java hash log and against the C++ hash log, 0 mismatches in each, `lengths_equal` true, the printed lines equal to those of both books, final H 0, K `81dd040c0e40e29c`, V 0, `end=eof`, all rejects 0, 29 checkpoint lines (`scripts/rust_book.sh`, [results/rust-book.json](results/rust-book.json)); K is the one in `results/day-offline.json`. The first run of the script, on the uncommitted tree, gave the same counts and K. 16 of 16 one-edit mutants caught on the first 3,000,000 messages (`scripts/rust_mutants.sh`, [results/rust-mutants.json](results/rust-mutants.json)).
Found and fixed: (1) the first `cargo test` did not finish in two minutes: `check_invariants` walked all 131,072 level slots after each of 400,000 test messages; levels are now a sparse map keyed by (locate, side) (the book never ran slowly on the day). (2) `hashcmp` ignored a trailing piece shorter than 8 bytes when both files had the same length; it now reports `lengths=differ`. (3) the first run of `rust_mutants.sh` stopped at once because `gzip` was killed by SIGPIPE when the Java book reached its limit under `pipefail`; fixed, and a mutant that exits with a code other than 0 or 2 is now counted as `crashed`, not `caught`. No difference between the Rust book and the other two was ever seen.
Not checked: the `rust` CI job has not run on GitHub; Linux and cargo versions other than 1.100.0; the Rust book over UDP (it reads the file only); queue order inside a level and the referee counters of 7.6 (not built in Rust); the rules for rejects, `Q`, `B` and header-only types are tested with constructed inputs only, as for the other two books (the day holds none of them).
Open questions: none.

### 2026-12-02  commit messages edited (after M3)
Changed: commit messages were edited on 2026-12-02 (message text only: every tree, date and author is unchanged), so every commit id changed. Commit ids cited before that date, in this log, docs/ and results files, map to their new ids in [docs/commit-map.csv](docs/commit-map.csv) (old,new; full ids). CLAUDE.md and docs/AGENT-WORKFLOW.md now say commit messages carry no co-author line.
Ran (command -> last line of output): `git filter-repo --message-callback` (message text only) -> HEAD tree identical before and after.
Numbers (value, command): 92 commits mapped (docs/commit-map.csv).
Found and fixed: nothing.
Not checked: nothing else changed.
Open questions: none.

### 2026-12-22  data terms read (after M3)
Changed: docs/DATA.md, the two `CHECK:` cells (section 1 "Terms", section 3 "Terms") now say what the terms say and where they are; docs/TESTING.md section 9 names Cboe Exchange, Inc. as the source, as Cboe's statistics page asks.
Ran (command -> last line of output): none; a documentation change. Read on 2026-12-22: nasdaqtrader.com "Copyright, Trademarks and Disclaimers"; the emi.nasdaq.com root and `/ITCH/` listings and `robots.txt` (404); cboe.com/terms (last updated 2022-11-16); the Cboe historical market volume page; `www.cboe.com/robots.txt`.
Numbers (value, command): 0 `CHECK:` left about the two data sources; 9 `CHECK:` markers remain in docs/ (`grep -rn 'CHECK:' docs`: DATA.md 108, 141, 142; TESTING.md 43; SPEC.md 11, which defines the marker, 591, 1268, 1372, 1377), all about toolchain sizes, the board's parts and a BX filing note, none about data terms.
Found and fixed: nothing in the code. The first version of this entry (19f0283) said 0 `CHECK:` left in docs/ and that TESTING 9 named Cboe Exchange, Inc.; neither was true at that commit. TESTING 9 names Cboe Exchange, Inc. since the commit after it, and the count above is the true one. The practice DATA.md records (one local copy of each file, never committed; aggregate figures quoted with the source) is within both sets of terms.
Not checked: nasdaq.com's general Legal page (no answer to automated requests) and cdn.cboe.com's robots.txt (403); Nasdaq's terms are those of nasdaqtrader.com, because emi.nasdaq.com prints none. `data/day.rpl`, the re-formatted copy of the day that `scripts/whole_day_net.sh` writes, is a per-run working file under the one-copy clause and is git-ignored with the rest of `data/`.
Open questions: none.
