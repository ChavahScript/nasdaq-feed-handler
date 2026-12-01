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
