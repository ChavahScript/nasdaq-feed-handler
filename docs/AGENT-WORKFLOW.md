# Engineering workflow

This repository is built by AI coding agents (Claude Code sessions) under written rules. The repository's owner specified the work, decides what is merged and answers for the code. Commits made by an agent session carry a `Co-Authored-By` line, which is never removed.

The problem this workflow addresses: an agent can produce code, tests and a convincing report that are all wrong in the same way. So no session is asked to confirm its own work, and every claim has to rest on a command that anybody can run.

**State on Dec 1, 2026.** Done: the specification, its check, and the documents. Planned: everything that needs code. Each part below says which.

## 1. Roles

A role is a separate session with its own brief. A brief names the sections to implement, the paths it owns and the paths it must not read.

| Role | Reads | Writes | Must not read | State |
|---|---|---|---|---|
| Specification | primary sources | `docs/` | | done, first version |
| Specification check | `docs/`, primary sources | corrections, scratch programs | | done once |
| Implementation, C++ and C | SPEC | `core/`, `replay/`, `apps/` | as the brief says | planned |
| Acceptance tests | SPEC, TESTING, published interfaces | `tests/`, `java/test/`, `fuzz/` | the code under test | planned |
| Second book | SPEC, Nasdaq PDFs, Java API | `java/src/` | `core/`, all C++ | planned |
| Oracles | SPEC | `tools/predict_faults.py`, `tools/synth_flow.py` | `replay/`, `core/` | planned |
| Adversarial review | everything | findings, failing tests | | planned |
| Owner | everything | scope, rules, merge decisions | | continuous |

## 2. Rules that make a result mean something

| Rule | How it works here | State |
|---|---|---|
| Specification first | [SPEC.md](SPEC.md) has byte tables, check order, worked examples and vectors before any code. Code that disagrees with it is a finding; the fix goes to whichever is wrong, in one commit with the reason | specification done |
| Tests by a different session than the code | Expected values come from SPEC and TESTING, never from a run of the code. Changing one needs a derivation from the specification, in its own commit | planned |
| Independent second implementation | Two books in two languages from one text. The comparison is one 64-bit hash per message and a chain over all of them, so the two must agree at every step, not only at the end ([SPEC](SPEC.md#6-hashes)) | planned |
| Prediction instead of observation | Seeded faults are a pure function of seed, line and packet number. Which messages are lost is computed without the receiver, then compared with its report as a set | planned |
| Held-out sets | The specification was checked against the first 196,034 messages of the day only (one average in DATA.md comes from a larger sample); the whole-day comparison is the first run over the rest. Random-flow seeds outside the published ranges are chosen by the review session and run after a module is merged | data part true today; seeds planned |
| Mutation checks | Fifteen planted book bugs, one arbiter bug, one queue bug, one data race. Each has a predicted first failure ([TESTING](TESTING.md#8-planted-bugs)). A check that has never failed counts for nothing | predicted on scratch models; runs planned |
| Adversarial review | A session is asked to break a module: hostile inputs, stop conditions, undefined behaviour, overclaiming in documents. A finding is accepted only with an input that shows it | done once, on the specification |
| Evidence from outside | The exchange's own matching, Cboe's published volume, RFC vectors, an unrelated open-source book ([TESTING](TESTING.md#9-checks-from-outside)) | planned |
| Numbers from commands | A number stands next to the command that printed it. Unmeasured is `[X]`. Failed runs stay in [../LOG.md](../LOG.md) | in force |

## 3. How isolation works, and its limits

- A session starts with an empty context, and its brief lists forbidden paths. Where possible it works before those paths exist.
- Interfaces are published in the specification, so that tests and code can be written at the same time from the same text.
- A session that has read a forbidden path must say so in its result.

Limits, stated because they decide what may be claimed:

- Isolation is a rule in a brief and not a sandbox.
- The sessions use models of one family. Separate sessions can share a misreading, so agreement between them is called "separate", not "independent evidence". This is why section 2 asks for evidence from outside.
- One specification feeds everything. An error in it reaches both books. The outside checks and the review of the specification are the only defence.
- No person has read the specification line by line yet, and no human check is claimed anywhere in this repository.

## 4. What has been found so far

Examples from the check of the specification on Dec 1, 2026, before any code; the full list is in [../LOG.md](../LOG.md). The scratch programs behind it are not in the repository; the vectors they agreed on are, and the tests will recompute them.

| Finding | How it was found | What changed |
|---|---|---|
| Arbiter rules R2 and R4: one wrong end-of-session number left a stream that could never end | a second throwaway model of the rules, written separately | rules rewritten; S18 and S19 added |
| A planted queue bug that no test could see | run 1,000 times, with and without TSan: passed every time | replaced by one that fails at once; the reason is in TESTING 8 |
| Lost packets were compared as gap events | reading; a search then found neighbouring packets lost on both lines | compared as sets of sequence numbers, with examples in SPEC 14.4 |
| Hashes were still compared after a declared gap | reading | compared only while the gap flag is clear |
| A negative test that could not fail before the first order of the day | H of an empty book is 0, and so is the echo's hash | the test covers timed records only |

Recomputed with equal results: the golden script's H and K (Python, Java, C++), the other hash, packet, record, reply and fault vectors, the schedule and histogram vectors, and the message field tables against four revisions of Nasdaq's documents.

## 5. Evidence table

Filled only when the command has run on a named commit.

| Claim | Command | Commit | Result |
|---|---|---|---|
| Unit tests pass from a fresh clone | `ctest --preset linux-gcc` | [X] | [X] |
| Clean under ASan, UBSan, TSan | `ctest --preset linux-asan`, `ctest --preset linux-tsan -L threads` | [X] | [X] |
| The TSan job can fail | T2.28 | [X] | [X] |
| Fuzzing: executions, findings | TESTING 1, `fuzz_itch` command | [X] | [X] |
| Reported losses equal the prediction | `scripts/e2e_netns.sh --mode independent --seed 42` | [X] | [X] |
| Planted bugs caught at the predicted message | T3.30 | [X] | [X] of [X] |
| Two books agree after every message of the day | MEASUREMENT 3 | [X] | [X] messages, [X] mismatches |
| Held-out seeds | T3.28 and T3.29 with seeds from the review | [X] | [X] |
| Outside checks | MEASUREMENT 5 | [X] | [X] |
| Review findings: opened, fixed, rejected with reason | LOG.md | [X] | [X], [X], [X] |

## 6. The path of one module

The brief quotes the sections, the paths and the done-when list of [PLAN.md](PLAN.md). Two sessions write code and tests from the specification; they meet in CI. A failure is traced first to the sentence of the specification that decides it, and the code, the test or the sentence is fixed. Sanitizers, fuzzing and the planted bugs run. A review session tries to break the module, and each accepted finding becomes a test that fails first. The owner decides on the merge, and a command fills the row in section 5.
