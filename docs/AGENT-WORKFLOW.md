# Engineering workflow

The specification, the code, the tests and the documents of this repository were written by AI coding agents (Claude Code sessions) under written rules. The owner chose the project and its scope, set the rules, decides what is merged and answers for the code. Commit messages carry no co-author line (owner, 2026-12-02); this document is the record of how agents were used.

The problem this workflow addresses: an agent can produce code, tests and a convincing report that are all wrong in the same way. So no session is asked to confirm its own work, and every claim has to rest on a command that anybody can run.

**State on Dec 1, 2026.** The specification, the code up to stop line 3 and the tests exist, and every local check of [PLAN.md](PLAN.md) has been run, on one Mac and in a Linux container on it, except that `fuzz_itch` ran 2.5 hours and not 4. CI ran on GitHub Actions: green on `c0f24ad`, on `96d7039` and on `df741c2`, the last after the receiver fixes of the final review ([ci.txt](../results/ci.txt)). No person has read the code or the specification line by line. Each part below says what happened and what did not.

## 1. Roles

A role is a separate session with its own brief. A brief names the sections to implement, the paths it owns and the paths it must not read.

| Role | Reads | Writes | Must not read | What happened |
|---|---|---|---|---|
| Specification | primary sources | `docs/` | | done on Nov 30 |
| Specification check | `docs/`, primary sources | corrections, scratch programs | | done once, on Dec 1, before any code |
| Parser, book, build system | SPEC | `core/` (parser, book), `apps/irr_count`, `apps/irr_book`, `cmake/` | `tests/`, `java/` | one session. It reported that file *names* of `tests/` and `java/` appeared in `git status`; no content was read |
| Decoder, arbiter, queue, receiver | SPEC | `core/` (the rest), `apps/irr_recv`, `apps/irr_echo` | `tests/` | one session |
| Replay core, sender, replay tools, test network | SPEC | `replay/`, `apps/irr_send`, `tools/`, `scripts/e2e_netns.sh` | | one session. `tools/predict_faults.py` was committed before `replay/` existed |
| Second book | SPEC, Nasdaq PDFs, Java API | `java/` | `core/`, all C++ | one session for the book and its tests; the tests were committed five minutes before the book |
| Third book (Rust), after the stop line | SPEC, DATA, the vectors of TESTING; also, before the book was finished, `scripts/whole_day.sh`, the first lines of the Java book's output and `results/day-offline.json` (which holds the final K) | `rust/`, `scripts/rust_*.sh`, its tests | `core/src/irr_book.cpp` and its headers, `java/`, and the tests of both, until the Rust book had finished and its first whole-day comparison had run; none was opened afterwards either, because the comparison agreed | one session wrote the book and its tests (no separate test writer): the answer keys were the vectors printed in the documents and the committed results of the other two books. [LOG.md](../LOG.md) lists what the session read |
| Acceptance tests | SPEC, TESTING, published interfaces | `tests/`, `fuzz/`, CI | the code under test | one session, at the same time as the code. Because it could not read the code it could not write the patches of the book's planted bugs |
| Integration and adversarial review | everything | patches, tests, fixes, whole-day runs, documents | | one session, after the five above had finished. It is the first one that saw all sides |
| Final review: code | everything | tests that fail first, then fixes | | one session on the evening of Dec 1, after integration; its findings are in [LOG.md](../LOG.md) |
| Final review: claims, reproducibility, presentation | everything in the repository, CI logs | documents, [ci.txt](../results/ci.txt), [LOG.md](../LOG.md) | | one session on the evening of Dec 1, after integration. It reran what is cheap from a fresh clone and changed no code (section 4) |
| Owner | | scope, rules, merge decisions | | set the scope and the rules (those in force date from Dec 1, 2026); has not read the code or the specification line by line (to do in [PLAN.md](PLAN.md) section 9) |

## 2. Rules that make a result mean something

| Rule | How it works here | What happened |
|---|---|---|
| Specification first | [SPEC.md](SPEC.md) has byte tables, check order, worked examples and vectors before any code. Code that disagrees with it is a finding; the fix goes to whichever is wrong, in one commit with the reason | the specification is the first commit (`3fa9a22`) and every line of code was committed after it; it was drafted on Nov 30 and checked on Dec 1 before any code existed ([../LOG.md](../LOG.md)). Twelve places where it left something open were written back into it (section 4) |
| Tests by a different session than the code | Expected values come from SPEC and TESTING, never from a run of the code. Changing one needs a derivation from the specification, in its own commit | no expected value was changed. All unit tests passed at the first integration (162 or 163 in each Mac preset, 163 or 164 in each Linux preset, 84 in Java). Before that run the single-statement `if` around seven assertions was braced so that GCC's warnings, which are errors here, accept the tests (`93f155c`); nothing else in a test changed. For Java the rule is weaker: the same session wrote the tests first and then the book |
| Second implementation, written separately | Two books in two languages from one text. The comparison is one 64-bit hash per message and a chain over all of them, so the two must agree at every step, not only at the end ([SPEC](SPEC.md#6-hashes)) | the first whole-day run (commit `c0f24ad`) agreed after every message. No disagreement about the state of the book was ever seen, on the day or on 3,000 synthetic flows |
| Prediction instead of observation | Seeded faults are a pure function of seed, line and packet number. Which messages are lost is computed without the receiver, then compared with its report as a set | equal in all runs without kernel drops, on the whole day with three seeds and rates |
| Held-out sets | The specification was checked against the first 196,034 messages of the day only; the whole-day comparison is the first run over the other 28,960,723. Random-flow seeds outside the published ranges are chosen by the review session | the whole day: agreed at the first attempt. Seeds 900001 to 900500, valid and hostile: no difference. A flow grown by the fuzzer (36,713 messages): no difference |
| Mutation checks | Planted bugs with a predicted first failure ([TESTING](TESTING.md#8-planted-bugs)), and one-edit mutants that nobody chose (`tools/mutants.py`). A check that has never failed counts for nothing | section 5 |
| Adversarial review | A session is asked to break a module: hostile inputs, stop conditions, undefined behaviour, overclaiming in documents. A finding is accepted only with an input that shows it | once on the specification, once at integration (section 4) |
| Evidence from outside | The exchange's own matching, Cboe's published volume, RFC vectors, an unrelated open-source book ([TESTING](TESTING.md#9-checks-from-outside)) | all but the open-source book, which comes after the release |
| Numbers from commands | A number stands next to the command that printed it. Unmeasured is `[X]`. Failed runs stay in [../LOG.md](../LOG.md) | in force; [../results/](../results/) holds the files |

## 3. How isolation works, and its limits

- A session starts with an empty context, and its brief lists forbidden paths. Where possible it works before those paths exist.
- Interfaces are published in the specification, so that tests and code can be written at the same time from the same text.
- A session that has read a forbidden path must say so in its result.

Limits, stated because they decide what may be claimed:

- Isolation is a rule in a brief and not a sandbox. All five sessions worked in one directory and could see each other's file names.
- The sessions use models of one family. Separate sessions can share a misreading, so agreement between them is called "separate", not "independent evidence". This is why section 2 asks for evidence from outside.
- One specification feeds everything. An error in it reaches both books. The outside checks and the review of the specification are the only defence.
- The integration session wrote code and tests after reading everything. Its additions (section 4) are not separated from the code they test. The same holds for the review sessions.
- That a session did not read a forbidden path rests on its own report. Nothing records which files a session opened.
- Commit times show when finished work was committed, not when it was written. All 57 commits up to `96d7039` were made between 15:53 and 18:54 on Dec 1, so they show order (the specification before the code, `tools/predict_faults.py` before `replay/`, the Java tests before the Java book), not how long anything took.
- Cboe's share and trade figures were in the first commit, before any code. The dollar figures entered in the same commit as the code that compares them (`36d9e86`), so the history cannot show that they were read before the first run. The SHA-256 of the Cboe file they come from was committed before any code (`92bcad1`, [DATA.md](DATA.md) section 3), so anyone can fetch that file and check them.
- The mutants and planted bugs show that tests notice changes to the code. They say nothing about what the specification forgot.
- No person has read the specification or the code line by line yet, and no human check is claimed anywhere in this repository.

## 4. What has been found so far

Before any code, by the check of the specification on Dec 1, 2026; the full list is in [../LOG.md](../LOG.md):

| Finding | How it was found | What changed |
|---|---|---|
| Arbiter rules R2 and R4: one wrong end-of-session number left a stream that could never end | a second throwaway model of the rules, written separately | rules rewritten; S18 and S19 added |
| A planted queue bug that no test could see | run 1,000 times, with and without TSan: passed every time | replaced by one that fails at once; the reason is in TESTING 8 |
| Lost packets were compared as gap events | reading; a search then found neighbouring packets lost on both lines | compared as sets of sequence numbers, with examples in SPEC 14.4 |
| Hashes were still compared after a declared gap | reading | compared only while the gap flag is clear |
| A negative test that could not fail before the first order of the day | H of an empty book is 0, and so is the echo's hash | the test covers timed records only |

At integration, by the session that saw all sides:

| Finding | How it was found | What changed |
|---|---|---|
| The two books read the command line differently: `--checkpoint 0`, numbers of 2^63 and more, `+5`, and digits of other scripts | 375 combinations of input and arguments through both programs: 60 differed | a fault of the specification, which named no range; SPEC 15 now does, both programs follow it, tests on both sides failed first |
| The invariant checker of the book had never been seen to return false: each of its five `return false` could be turned into `return true` without a test noticing | one-edit mutants | seven planted bugs, I1 to I7, each with its message |
| No unit test used a sequence number above 255, a record above 255 bytes, an input larger than the reader's buffer, a draw at the exact loss threshold, or an output buffer that is too small | one-edit mutants | a test for each. The code was right in every case; the whole-day runs had covered some of it |
| The referee counters of SPEC 7.6 read 100 percent on the day, which a counter that cannot move would do as well | suspicion | `scripts/referee_controls.sh`: five planted bugs, each moves its counter. Three of them are invisible to H, K and V |
| A wrong prediction in that script's first version: swapping best bid and best ask was expected to raise `crossed` | the control ran and did not move it | derived again from the definition (the lowest bid and the highest ask cross less often); the list was corrected before it was committed and the reason is in TESTING 8 |
| After a gap nothing checked what the book did with the rest of the day | reading the results of the first lossy whole-day runs | the stale book's hash log and reject count are compared with the Java book that reads the file without the predicted messages |
| Nothing from outside saw prices | reading TESTING 9 | `tools/tape_volume.py` also compares dollars by tape; equal to the cent and beyond, at the first run |
| The specification left open: the start of `line_next`, the time of a tick-made run, the last sweep of the sockets, the fields of the report, defaults of `irr_recv`, the status line of `irr_count`, `--limit` at the end of the input, checkpoint lines before `end=`, a read error, a broken invariant, the MPID of an `A`, percentile 0 | notes of the implementing sessions, then comparison of both programs | written into SPEC 5, 7, 10, 12, 13, 14.6 and 15 |

Nothing that made a book, the arbiter or the receiver deliver a wrong result was found up to integration. Fuzzing found nothing (section 5). The code review of the final stage found a receiver fault under overload; its findings are in [../LOG.md](../LOG.md), each with the test that failed first.

At the code review of the final stage, by a session that had not seen the work being made. It read the specification and the code side by side, and each change came with a test that failed first; the details are in [../LOG.md](../LOG.md):

| Finding | How it was found | What changed |
|---|---|---|
| The receiver had no test of its own and no mutant: only the end-to-end runs reached it | reading TESTING 4.3 and `tools/mutants.py` | `test_receiver`, T2.41 to T2.54, on loopback multicast with TTL 0; the receiver joins the mutant runs on Linux, and its 41 surviving edits are listed with a reason |
| A reader that waited on a full queue could time out a gap whose packet already sat, unread, in a socket, and the book turned stale for a packet that had arrived | T2.53, written for it: failed 3 runs of 3 | a tick waits until both sockets are empty (SPEC 12.2, with the reason) |
| Two surviving mutants were accepted as harmless, but are an index one past a `std::array` inside an object, which ASan cannot see | reading `tests/mutants_accepted.tsv`; the decoder's mutant then stopped with SIGTRAP under libc++'s bounds checks | every sanitizer preset checks standard library bounds; both entries left the list |
| The review's own receiver tests used fixed groups and ports, so two test programs at once heard each other | a mutant worker's baseline failed; two copies side by side failed 3 of 3 | groups by process, ports from the kernel |
| Overload rested on one failed run, read as "the missing set was larger, as it must be" | the run repeated 4 times with the changed receiver and 3 times with the old one | SPEC 11, README and PLAN say what overload does: every datagram received or counted as dropped, about 41 percent of the messages missing, nothing repaired |

At the final review of claims, by a session that had not seen the work being made and started from a fresh clone:

| Finding | How it was found | What changed |
|---|---|---|
| README, PLAN and this file said that CI had not run and nothing had been pushed. Three runs existed: `a662649` (cancelled by the next push), `c0f24ad` and `96d7039` (both green) | `gh run list`, `gh run view --log` | [ci.txt](../results/ci.txt); the CI boxes of PLAN ticked with the run, the rest left open |
| A PLAN box asked for ASan and UBSan "on GCC and Clang"; no preset builds the C++ unit tests with GCC's sanitizers | reading the presets and the CI jobs | box left open, listed under "Not done" |
| README gave minimum versions (GCC 13, Clang 17, Python 3.12) that nothing had tried | the environment reports and the CI logs | replaced by the versions that were tried |
| `results/fuzz.json` names `scripts/fuzz.sh` at `a662649`, where the script did not exist yet | `git log -- scripts/fuzz.sh` | README says that the runs used its flags and that the script read their logs; LOG.md said so already |
| README reports 35 surviving mutants, `results/mutants.json` lists 31 | `tools/mutants.py --list` | not an error: 31 distinct edits, one of which (`return false; => return true;` in `check_invariants()`) survives at five places. README gives both |
| This file said the owner "reads everything", beside the statement that no person has read the code | reading | the owner's row says what happened |
| "The code began 5 minutes later" read as a statement about how long the writing took; commit times show only order | `git log --format=%ci` | reworded; section 3 says what commit times show |
| README: "a 64-bit hash of every live order" | reading against SPEC 6 | "one 64-bit hash over all live orders" |

Numbers checked again at that review and found equal: the whole fresh clone of section 5; DATA.md section 1 recounted by a separate scratch program (196,034 messages in the first 2 MB, the counts by type and market, 34 test issues, highest locate 8,906, the last timestamp, the six system events of the day, 2,709 replacements at the same price); 162 tests in mac-debug and 84 in Java at `a662649`; `tools/loc.py`; 810 mutants listed by `tools/mutants.py --list` at `96d7039`.

## 5. Evidence table

Filled only when the command has run on a named commit. All of it ran on the machines of [env-mac](../results/env-mac.json) and [env-linux](../results/env-linux.json), except the CI row, which ran on GitHub's runners.

| Claim | Command | Commit | Result |
|---|---|---|---|
| A fresh clone works with the commands of the README | `git clone`, then every block of the README's quick start except `brew install` (the tools were there) and the download (the file was copied in, `tools/fetch_data.py` checked it) | `4fc667e` | 174 of 174 tests on macOS; Java 89 of 89; 100 hostile flows, no difference; planted bugs 24 of 24; end-to-end suite 7 of 7; `whole_day.sh` and `whole_day_net.sh` exit code 0 |
| The same, again, at the final review | the same, but without `scripts/whole_day_net.sh` (another long run of this project was going on); then `scripts/referee_controls.sh` | `96d7039` | 174 of 174; Java 89 of 89; 100 hostile flows, no difference; 24 of 24; end-to-end suite 7 of 7 with the same hashes as [e2e-suites](../results/e2e-suites.txt); `whole_day.sh`: every count, K, both hash-log SHA-256, the referee line and all twelve volume figures equal to [day-offline](../results/day-offline.json); referee controls equal to [referee](../results/referee.txt) line by line |
| CI | GitHub Actions, 14 jobs ([ci.yml](../.github/workflows/ci.yml)) | `96d7039`, run 46784217553 | all green: 170 unit tests each with GCC 15.2, Clang 22.1, and Clang 22.1 with ASan and UBSan; `threads` tests under TSan on x86-64 and arm64, planted race reported; C tests 37 with GCC and with Clang, ASan and UBSan; end-to-end suite 7 of 7 with the GCC and the TSan build; Java 89; 2,000 flows, no difference; planted bugs 24 of 24; each fuzz target 61 s, no finding ([ci.txt](../results/ci.txt)) |
| Every preset and test | `scripts/check_all.sh`, also through `scripts/linux.sh` | `22476d2`, `22476d2` | mac-debug 174; mac-release 174; mac-asan 174; mac-tsan 175; linux-gcc 175; linux-clang 175; linux-release 175; linux-asan 175; linux-tsan 176; Java 89; 0 failed |
| The same after the code review | `scripts/check_all.sh --differential`, and through `scripts/linux.sh` | `92ff1fa`, `ce93ad7` (no code differs) | mac-debug 174; mac-release 174; mac-asan 174; mac-tsan 175; linux-gcc 190; linux-clang 190; linux-release 190; linux-asan 190; linux-tsan 191; Java 89; 3,000 flows without a difference; 0 failed |
| Clean under ASan, UBSan, TSan | the `-asan` and `-tsan` presets of the same run; end-to-end suites with both builds | same | clean |
| The TSan job can fail | T2.28 in the `-tsan` presets | same, and `96d7039` in CI | the planted race is reported on arm64 macOS and Linux, and in CI on x86-64 and arm64 |
| Fuzzing: executions, findings | libFuzzer with the flags of `scripts/fuzz.sh`, run before the script existed; `scripts/fuzz.sh --parse-only` read the logs | `a662649` | itch 709,197,755 in 1,801 s, book 24,787,446 in 1,801 s, mold 1,168,238,989 in 1,801 s, arbiter 21,095,994 in 1,801 s; 0 findings. The edges covered by `fuzz_itch` (172) and `fuzz_mold` (42) stopped growing within seconds |
| The same for two targets, at the code review | `scripts/fuzz.sh --seconds 7200 --targets itch,book`, two at a time, from the seeds and the corpora of the run above, in a worktree held at one commit | `96d7039` | itch 2,866,553,851 in 7,201 s, 172 edges; book 184,098,766 in 7,201 s, 574 edges; 0 findings ([fuzz.json](../results/fuzz.json)) |
| Reported losses equal the prediction | `scripts/whole_day_net.sh --long` | `e62bc9c` | 2,636, 2,673 and 72,677 messages, equal as sets |
| Planted bugs caught at the predicted place | `scripts/planted.sh` | `22476d2` | 24 of 24 (15 in the book, 1 arbiter, 1 queue, 7 for the invariant checker) |
| The referee counters can fail | `scripts/referee_controls.sh` | `e62bc9c` | 5 of 5 planted bugs move the listed counter; one control shows what the day cannot test |
| One-edit mutants | `tools/mutants.py` | `584c18e` | 810: 716 killed (17 of them by the time limit), 59 do not build, 35 survive with a listed reason (31 distinct edits), 0 without |
| The same after the code review (standard library bounds checked, two wrongly accepted survivors removed) | `tools/mutants.py` | `94260fa` | 810: 718 killed (17 by the time limit), 59 do not build, 33 survive with a listed reason (29 distinct edits), 0 without |
| Mutants of the receiver | `scripts/linux.sh python3 tools/mutants.py --only core/src/receiver.cpp` | `94260fa` | 229: 158 killed (1 by the time limit), 28 do not build, 43 survive with a listed reason (41 distinct edits), 0 without |
| Two books agree after every message of the day | `scripts/whole_day.sh` | first at `c0f24ad`, recorded at `22476d2` | 29,156,757 messages, 0 mismatches; first run, first attempt |
| The same over UDP with loss | `scripts/whole_day_net.sh` | `e62bc9c` | seeds 42 and 43, disjoint: 29,156,757 messages each, 0 mismatches |
| Held-out seeds | `scripts/check_all.sh --differential` | `22476d2` | seeds 900001 to 900500, valid and hostile, 1,000 flows of 5,000 messages: no difference |
| Outside checks | `scripts/whole_day.sh` | `22476d2` | executions at the front of the queue 578,839 of 578,839; crossed 0; shares, trades and dollars of three tapes equal to Cboe's published figures |
| Review findings at integration: opened, fixed, rejected with reason | section 4; LOG.md |  | 8, 8, 0; plus 35 surviving mutants listed with a reason |

The two failed runs that are kept: the mutation sweep before the new tests (849 mutants, 76 survivors, 18 time limits) and the overloaded network run (`--queue 1 --pace window:1000`, 45,977 kernel drops), both in [../LOG.md](../LOG.md).

## 6. The path of one module

The brief quotes the sections, the paths and the done-when list of [PLAN.md](PLAN.md). Two sessions write code and tests from the specification; they meet at integration and in CI. A failure is traced first to the sentence of the specification that decides it, and the code, the test or the sentence is fixed. Sanitizers, fuzzing, the planted bugs and the mutants run. A review session tries to break the module, and each accepted finding becomes a test that fails first. The owner decides on the merge, and a command fills the row in section 5. Up to Dec 1, 2026 there were no pull requests and no merge commits: every commit went to `main` directly, and no merge was reviewed by a person.

## 7. Reproducing a number

Every number above has a file in [../results/](../results/) and a command that writes the file again:

| File | Command | Needs |
|---|---|---|
| `tests-mac.txt` | `scripts/check_all.sh --differential --out results/tests-mac.txt` | macOS, JDK 21, Homebrew LLVM |
| `tests-linux.txt` | `scripts/linux.sh scripts/check_all.sh --out results/tests-linux.txt` | Docker |
| `e2e-suites.txt` | `scripts/linux.sh --privileged scripts/e2e_netns.sh --suite --seed 42 --build linux-gcc` and the other seven rows in the file | Docker |
| `env-mac.json`, `env-linux.json` | `scripts/env_report.sh`, also through `scripts/linux.sh` | |
| `planted.txt` | `scripts/planted.sh --table results/planted.txt` (also passes in the Linux image) | |
| `mutants.json` | `tools/mutants.py --out results/mutants.json` | about half an hour |
| `mutants-receiver.json` | `scripts/linux.sh bash -c 'git config --global --add safe.directory /src && python3 tools/mutants.py --only core/src/receiver.cpp --out results/mutants-receiver.json'` | Docker, about 15 minutes |
| `fuzz.json` | `scripts/fuzz.sh --seconds 7200 --targets itch,book` | two hours |
| `day-offline.json` | `scripts/whole_day.sh` | the data file |
| `rust-book.json` | `scripts/rust_book.sh` | the data file, the Java and mac-release builds, cargo |
| `rust-mutants.json` | `scripts/rust_mutants.sh` | the data file, the Java build, cargo |
| `rust-tests.txt` | `scripts/rust_check.sh --table results/rust-tests.txt` | cargo |
| `referee.txt` | `scripts/referee_controls.sh --table results/referee.txt` | the data file |
| `day-net.json` | `scripts/whole_day_net.sh --long` | the data file, Docker |
| `ci.txt` | `gh run view 46784217553 --json headSha,conclusion,event,jobs` and `gh run view 46784217553 --log` | read access to the repository's Actions |
