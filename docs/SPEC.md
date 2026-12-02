# Specification

This file says what every part must do. Formulas, tables, interface declarations, worked examples and test vectors are here on purpose. Where code and this file disagree, one of them is wrong: find out which, and change this file in the same commit if it is this one.

Companion files: [PLAN.md](PLAN.md) (milestones), [TESTING.md](TESTING.md) (how it is checked), [DATA.md](DATA.md) (sources), [MEASUREMENT.md](MEASUREMENT.md) (numbers), [AGENT-WORKFLOW.md](AGENT-WORKFLOW.md) (engineering workflow).

Conventions:

- "Must" is a requirement with a test in [TESTING.md](TESTING.md). "Default" is a decision that may change in section 20, in writing, before anything is built on it.
- "Designed, not built" marks a section that is complete as a design and has no code in this repository.
- `CHECK:` marks a fact that was not confirmed from a primary source when this was written (Nov 30, 2026).
- `[X]` marks a value that must be measured. Never fill one by hand.
- All multi-byte integers on the wire, in files and in replies are big-endian and unsigned unless a line says otherwise. Offsets are in bytes from 0.

## Contents

1. [Fixed names and numbers](#1-fixed-names-and-numbers)
2. [System overview](#2-system-overview)
3. [Input file: BinaryFILE](#3-input-file-binaryfile)
4. [ITCH 5.0 messages](#4-itch-50-messages)
5. [Parser](#5-parser)
6. [Hashes](#6-hashes)
7. [Slow book in C++](#7-slow-book-in-c)
8. [Second book in Java 21](#8-second-book-in-java-21)
9. [MoldUDP64 packets and decoder](#9-moldudp64-packets-and-decoder)
10. [A/B arbiter](#10-ab-arbiter)
11. [Bounded queue](#11-bounded-queue)
12. [Receiver: sockets and threads](#12-receiver-sockets-and-threads)
13. [Reply datagram](#13-reply-datagram)
14. [Replay file and replay core in C](#14-replay-file-and-replay-core-in-c)
15. [Programs and exit codes](#15-programs-and-exit-codes)
16. [Board: W5500-EVB-Pico (designed, not built)](#16-board-w5500-evb-pico-designed-not-built)
17. [Board alternative: NUCLEO-F439ZI (designed, not built)](#17-board-alternative-nucleo-f439zi-designed-not-built)
18. [Fast book (designed, not built)](#18-fast-book-designed-not-built)
19. [Limits and non-goals](#19-limits-and-non-goals)
20. [Open questions and default decisions](#20-open-questions-and-default-decisions)

---

## 1. Fixed names and numbers

| Name | Value |
|---|---|
| Project folder | `itch-replay-rig` |
| C++ namespace | `irr` |
| Line A, line B | 0 and 1 |
| Multicast group A, B | `239.192.77.1`, `239.192.77.2` (inside 239.192.0.0/14, the IPv4 Organization Local Scope of [RFC 2365](https://www.rfc-editor.org/rfc/rfc2365.html)) |
| Data port (both groups) | 30777 |
| Reply port | 30778 |
| Receiver address | `10.77.0.1/24` |
| Sender or board address | `10.77.0.2/24` |
| Session, real runs | `IRRSESSION` (10 ASCII characters) |
| Session, test vectors | `IRRTEST001` |
| Largest UDP payload we send | 1,400 bytes, the 20-byte MoldUDP64 header included |
| Largest UDP payload we accept | 1,472 bytes (Ethernet MTU 1,500 minus 20 IP minus 8 UDP) |
| Gap timeout | 50 ms |
| Most packets held while waiting for a gap | 256 |
| Queue capacity | 1,024 batches |
| Receiver tick | 10 ms |
| Checkpoint interval in the books | every 1,000,000 messages |
| C++ standard | C++20. `std::byteswap` is C++23 and does not compile under `-std=c++20` (checked with Apple clang 21) |
| C standard | C11 |
| Java | 21 |

Words used with one meaning:

| Word | Meaning |
|---|---|
| message | one ITCH message, type byte first |
| block | 2-byte length followed by a message |
| packet | one MoldUDP64 downstream packet: 20-byte header, then blocks |
| line | one of the two simulated copies of the packet stream |
| run | consecutive messages handed on from one packet, after trimming what was already delivered |
| sequence number | position of a message in the session, starting at 1 |
| H | state hash over live orders after a message (section 6.3) |
| K | chain over every H so far (section 6.4) |
| V | level hash, computed at checkpoints (section 6.5) |
| F | stream hash over message bytes (section 6.6) |

Module map and line budgets. A line counts if it is not blank and not only a comment (`tools/loc.py`). The guides were written before the code, plus or minus 25 percent; more is not better. The last column is what `tools/loc.py` counted on Dec 1, 2026. Five modules are above their guide and were not cut to fit: checked sockets, the report and the error paths in the receiver; the interface, the checks of 7.5 and the referee counters in the book; explicit reading of unsigned fields in Java; the bounds the programs rely on in the replay core.

| Module | Path | Guide | Milestone | Built |
|---|---|---|---|---|
| ITCH parser | `core/include/irr/itch.hpp`, `core/src/itch.cpp` | 260 | M1 | 263 |
| MoldUDP64 decoder | `core/include/irr/mold.hpp`, `core/src/mold.cpp` | 90 | M2 | 77 |
| Arbiter | `core/include/irr/arbiter.hpp`, `core/src/arbiter.cpp` | 190 | M2 | 196 |
| Bounded queue | `core/include/irr/queue.hpp` | 80 | M2 | 73 |
| Receiver | `core/include/irr/receiver.hpp`, `core/src/receiver.cpp` | 180 | M2 | 449 |
| Slow book and hashes | `core/include/irr/book.hpp`, `core/src/book.cpp` | 200 | M3 | 367 |
| Java book | `java/src/irr/*.java` | 300 | M3 | 464 |
| Replay core, part 1 | `replay/irr_replay.h`, `replay/packet.c`, `replay/faults.c` | 125 | M2 | 180 |
| Replay core, part 2 | `replay/schedule.c`, `replay/reply.c` | 75 | M3 | 95 |
| Board tasks | `board/src/*.c` | 150 | M4, designed, not built | |
| **Total of what is built** | | **1,000 C++, 300 Java, 200 C** | | **1,425 C++, 464 Java, 275 C** |
| Programs, tools, scripts, CI, tests | `apps/`, `tools/`, `scripts/`, `tests/`, `fuzz/`, `java/test/`, `docker/`, `.github/` | not counted | M0 to M3 | |

## 2. System overview

```mermaid
flowchart LR
  subgraph file["recorded day (messages, not packets)"]
    G["20191230.BX_ITCH_50.gz"]
  end
  G -->|"gzip -dc"| J["Java 21 book<br/>reads the file"]
  G -->|"make_replay.py<br/>groups messages, adds expected H"| R["replay stream"]
  J -->|"hash log"| R
  R --> S["sender: replay core in C<br/>on Linux (M2); on the board in the M4 design<br/>seeded loss, copies, delay"]
  S -->|"line A, 239.192.77.1"| RX["reader thread<br/>decode, arbitrate"]
  S -->|"line B, 239.192.77.2"| RX
  RX -->|"bounded queue"| B["book thread<br/>parse, C++ book, H, K"]
  B -->|"one reply per packet:<br/>sequence number and H"| S
  B -->|"hash log"| C["cmp with the Java hash log"]
  J --> C
```

Two things are checked separately:

1. **Right answer.** The C++ book, fed over UDP with seeded loss, and the Java book, fed from the file, must write identical hash logs: one 8-byte H per message for the whole day.
2. **Time.** The sender records when it sent a packet and when the reply to that packet came back. What that time contains is in section 16.6. It is not the time of a book update.

Where things run:

| Part | Where | Why |
|---|---|---|
| Parser, book, arbiter, queue, replay core: unit tests | Mac and Linux | no sockets |
| Receiver, multicast, threads | Linux only: network namespaces in a container on the Mac and on GitHub Actions, for functional tests; any Linux machine will do | `core/src/receiver.cpp` is compiled only when CMake sees Linux, so the core holds no `#ifdef` |
| Timing | optional, and only on a Linux machine of its own with a wired port; until then every latency value is `[X]` | the Mac's user timer ticks at 24 MHz (41.7 ns), a container adds a virtual machine, and neither has the network card under test |

## 3. Input file: BinaryFILE

Source: [BinaryFILE 1.00](https://www.nasdaqtrader.com/content/technicalsupport/specifications/dataproducts/binaryfile.pdf) (2 pages, revised Mar 30, 2010).

- The file holds messages only: a 2-byte big-endian payload length, then that many payload bytes, repeated. There are no packets, no packet times, no session name and no sequence numbers. The first message is sequence number 1.
- A length of zero marks the end of the session. The document says a file that does not end with an empty message is incomplete.
- There is no maximum length in the document.

Reader rules, the same in C++ (`apps/`) and Java:

| Situation | What the reader does |
|---|---|
| Length n > 0 and n bytes follow | hand over the message |
| Length 0 | stop, report `end=marker`; any byte after it is an error (exit code 3) |
| End of input exactly between records | stop, report `end=eof` |
| End of input inside a length or a message | stop, report `end=truncated` (exit code 4) |

What was confirmed about the actual file, and how, is in [DATA.md](DATA.md). In short: it starts with a 12-byte System Event `O`, every length in the first 196,034 messages matches the table in 4.3, and the gzip trailer gives 862,946,629 uncompressed bytes. The whole file (Dec 1, 2026): 29,156,757 messages, `end=eof`. It does **not** end with the empty message, so by the document's own rule it is incomplete; its last message is nevertheless System Event `C` (end of messages), and all six system events are there in order.

## 4. ITCH 5.0 messages

### 4.1 Sources and revisions

| Document | Date | Where | Used for |
|---|---|---|---|
| Nasdaq **BX** TotalView-ITCH 5.0 | PDF created Dec 13, 2018; last log entry May 3, 2018 | [archived copy, Oct 29, 2020](http://web.archive.org/web/20201029014842id_/http://nasdaqtrader.com/content/technicalsupport/specifications/dataproducts/BXTVITCHSpecification.pdf) | the revision in force on Dec 30, 2019 for this file |
| Nasdaq BX TotalView-ITCH 5.0 | PDF created May 8, 2023; last log entry July 15, 2022 | [live](https://www.nasdaqtrader.com/content/technicalsupport/specifications/dataproducts/BXTVITCHSpecification.pdf) | comparison |
| Nasdaq TotalView-ITCH 5.0 | PDF created Feb 28, 2024; last log entry Apr 28, 2023 | [live](https://www.nasdaqtrader.com/content/technicalsupport/specifications/dataproducts/NQTVITCHSpecification.pdf) | the full current list of types |
| Nasdaq TotalView-ITCH 5.0 | PDF created Dec 13, 2018 | [archived copy, July 13, 2019](http://web.archive.org/web/20190713085337id_/https://www.nasdaqtrader.com/content/technicalsupport/specifications/dataproducts/NQTVITCHSpecification.pdf) | comparison |

The four documents were compared field by field (offset and width of every field) with a script. **Between Dec 2018 and today no offset or width of any existing message changed in either feed, and the types that both feeds have are laid out identically.** The Dec 2018 Nasdaq document has 22 types; the 23rd, `O`, came later. What else changed is in 4.5.

### 4.2 Data types

- Integers: big-endian, unsigned.
- Alpha: ASCII, left justified, padded on the right with spaces.
- Price (4): unsigned 32-bit integer with 4 implied decimals. 100,000 means 10.0000. The stated maximum is 200,000.0000, which is hex `77359400`. Price (8) is 64-bit with 8 implied decimals and appears only in `V`.
- Timestamp: 6 bytes, nanoseconds since midnight.
- Stock locate: 2 bytes, a per-day number for the instrument, starting at 1. 0 when the message is not about one instrument. It is at the same place in every message.
- The first 11 bytes are the same in every type:

| Offset | Width | Field |
|---|---|---|
| 0 | 1 | message type |
| 1 | 2 | stock locate |
| 3 | 2 | tracking number (Nasdaq internal) |
| 5 | 6 | timestamp |

### 4.3 All message types

23 types in the current Nasdaq specification. BX lists 21: it has no `K` and no `O`.

| Type | Length | Name | On BX | Changes the book | Parsed as |
|---|---|---|---|---|---|
| `S` | 12 | System Event | yes | no | full |
| `R` | 39 | Stock Directory | yes | no | 4 of its fields |
| `H` | 25 | Stock Trading Action | yes | no | header only |
| `Y` | 20 | Reg SHO Restriction | yes | no | header only |
| `L` | 26 | Market Participant Position | yes | no | header only |
| `V` | 35 | MWCB Decline Level | yes | no | header only |
| `W` | 12 | MWCB Status | yes | no | header only |
| `K` | 28 | Quoting Period Update | no | no | header only |
| `J` | 35 | LULD Auction Collar | listed, inactive | no | header only |
| `h` | 21 | Operational Halt | yes | no | header only |
| `A` | 36 | Add Order, no MPID | yes | **yes** | full |
| `F` | 40 | Add Order, with MPID | yes | **yes** | full |
| `E` | 31 | Order Executed | yes | **yes** | full |
| `C` | 36 | Order Executed With Price | yes | **yes** | full |
| `X` | 23 | Order Cancel (part of the order) | yes | **yes** | full |
| `D` | 19 | Order Delete | yes | **yes** | full |
| `U` | 35 | Order Replace | yes | **yes** | full |
| `P` | 44 | Trade (Non-Cross) | yes | no | full |
| `Q` | 40 | Cross Trade | yes | no | full |
| `B` | 19 | Broken Trade | yes | no | full |
| `I` | 50 | Net Order Imbalance Indicator | yes | no | header only |
| `N` | 20 | Retail (BX: Price) Improvement Indicator | yes | no | header only |
| `O` | 48 | Direct Listing with Capital Raise | no | no | header only |

"Full" means that every field after the header is stored. So 11 types are parsed in full, `R` in part (stock, market category, round lot size, authenticity), and 11 are header only. The first 12 are called the decoded types.

`H` and `h` are different types. `S` and `O` the message types are not the event codes `S` and `O`.

### 4.4 Fields after the common 11 bytes

Width in bytes. "a" is alpha, "i" is an unsigned integer, "p4" is Price (4), "p8" is Price (8).

| Type | Fields: offset/width kind name |
|---|---|
| `S` | 11/1 a event code: `O` start of messages, `S` start of system hours, `Q` start of market hours, `M` end of market hours, `E` end of system hours, `C` end of messages |
| `R` | 11/8 a stock; 19/1 a market category (`Q` `G` `S` Nasdaq tiers, `N` NYSE, `A` NYSE American, `P` NYSE Arca, `Z` BATS, `V` IEX, space unknown); 20/1 a financial status; 21/4 i round lot size; 25/1 a round lots only; 26/1 a issue classification; 27/2 a issue sub-type; 29/1 a authenticity (`P` live, `T` test); 30/1 a short sale threshold; 31/1 a IPO flag; 32/1 a LULD tier; 33/1 a ETP flag; 34/4 i ETP leverage factor; 38/1 a inverse indicator |
| `H` | 11/8 a stock; 19/1 a trading state (`H` `P` `Q` `T`); 20/1 a reserved; 21/4 a reason |
| `Y` | 11/8 a stock; 19/1 a Reg SHO action (`0` `1` `2`) |
| `L` | 11/4 a MPID; 15/8 a stock; 23/1 a primary market maker; 24/1 a market maker mode; 25/1 a participant state |
| `V` | 11/8 p8 level 1; 19/8 p8 level 2; 27/8 p8 level 3 |
| `W` | 11/1 a breached level |
| `K` | 11/8 a stock; 19/4 i release time, seconds since midnight; 23/1 a qualifier; 24/4 p4 IPO price |
| `J` | 11/8 a stock; 19/4 p4 reference price; 23/4 p4 upper collar; 27/4 p4 lower collar; 31/4 i extension |
| `h` | 11/8 a stock; 19/1 a market code (`Q` `B` `X`); 20/1 a action (`H` `T`) |
| `A` | 11/8 i order reference; 19/1 a side (`B` `S`); 20/4 i shares; 24/8 a stock; 32/4 p4 price |
| `F` | as `A`, then 36/4 a attribution (MPID) |
| `E` | 11/8 i order reference; 19/4 i executed shares; 23/8 i match number |
| `C` | as `E`, then 31/1 a printable (`Y` `N`); 32/4 p4 execution price |
| `X` | 11/8 i order reference; 19/4 i cancelled shares |
| `D` | 11/8 i order reference |
| `U` | 11/8 i original reference; 19/8 i new reference; 27/4 i shares; 31/4 p4 price |
| `P` | 11/8 i order reference (always 0 since Dec 6, 2010); 19/1 a side (always `B` since July 14, 2014); 20/4 i shares; 24/8 a stock; 32/4 p4 price; 36/8 i match number |
| `Q` | 11/8 i shares (8 bytes here, 4 elsewhere); 19/8 a stock; 27/4 p4 cross price; 31/8 i match number; 39/1 a cross type |
| `B` | 11/8 i match number of the broken execution |
| `I` | 11/8 i paired shares; 19/8 i imbalance shares; 27/1 a direction; 28/8 a stock; 36/4 p4 far price; 40/4 p4 near price; 44/4 p4 reference price; 48/1 a cross type; 49/1 a price variation |
| `N` | 11/8 a stock; 19/1 a interest flag (`B` `S` `A` `N`) |
| `O` | 11/8 a stock; 19/1 a eligibility; 20/4 p4 minimum price; 24/4 p4 maximum price; 28/4 p4 near price; 32/8 i near time; 40/4 p4 lower collar; 44/4 p4 upper collar |

What the book-affecting types mean (both feeds, section "Modify Order Messages"): executions and cancels are **deducted** from the shares of the order with that reference, cumulatively; when the displayed shares reach zero the order is dead and must leave the book. `D` removes all that is left. `U` removes the original order and adds a new one with a new reference, shares and price; side, stock and MPID carry over from the original. `C` differs from `E` only in the printed price, so its effect on the book is the same. `P`, `Q` and `B` do not affect the displayed book.

### 4.5 Differences between revisions that matter for a 2019 BX file

| Difference | Where | Consequence here |
|---|---|---|
| `O` (Direct Listing with Capital Raise) added Apr 28, 2023 | Nasdaq only | must not appear in this file; count it if it does |
| Imbalance direction `P` added Apr 28, 2023; NOII cross type `A` added Jan 7, 2022 | Nasdaq only | code values, no layout change |
| ETP leverage text changed July 2022 (rounded down) | both | meaning only |
| `h` Operational Halt added Mar 3, 2018 | both | may appear in a 2019 file |
| `J` LULD Auction Collar added Sept 6, 2017 on Nasdaq; on BX the Nov 13, 2017 log entry says there are no plans to send it | both | listed on BX, expect zero |
| `K` Quoting Period Update | Nasdaq only | not in the BX document at all |
| `N`: the Nasdaq program ended Dec 31, 2014; BX calls it the Price Improvement Indicator and added it July 2, 2014 | both | active on BX: 20,676 of the first 196,034 messages. A parser built from the Nasdaq history alone would expect none |
| Market category `V` (IEX) added Sept 12, 2017 | both | present (3 issues in the first part of the file) |
| `Q` cross type `I` (cross network) | in the Dec 2018 Nasdaq and both BX documents, gone from the current Nasdaq one | code value only |
| Version label went to 5.1 on Mar 3, 2018 and back to 5.0 on May 3, 2018 | both | a document that says 5.1 is not a different format |

Mistakes in the PDFs themselves: the BX tables label `E`, `C` and `F` "Add Order – No MPID Attribution Message" in the notes column; the BX IPO Flag text repeats the Round Lots Only text; the MWCB Status table is captioned "Decline Level"; the Nasdaq Cross Trade table is captioned "Trade Message (Non-Cross)". The offsets and widths are right.

### 4.6 Traps

| Trap | Why it bites |
|---|---|
| The timestamp is 6 bytes | a 64-bit load at offset 5 reads two bytes of the next field |
| `Q` shares are 8 bytes at offset 11, stock at 19; `L` has the MPID at 11 and the stock at 15; `I` has the stock at 28 | "stock is always at 11 or 24" is wrong |
| `C` carries the execution price, not a new display price | the order keeps its own price |
| `U` does not repeat side or stock | they come from the original order |
| `X` is a partial cancel | it does not remove the order unless it takes the last share |
| `E` can take the last share | the order is dead without any `D` |
| Reference numbers are 64-bit and need not grow | the statement that they increase was removed on Feb 3, 2009; do not use them as an index |
| Shares and price are unsigned 32-bit | in Java an `int` with the top bit set is negative |
| Locate codes are per day | never store them across days |
| Test issues exist (`R` authenticity `T`; 34 in the first part of the file) | they must be left out of the volume check in [TESTING.md](TESTING.md) |
| After event `E` (end of system hours) deletes and broken trades may still come | do not stop early; the last message is event `C` |

## 5. Parser

Bytes in, one event out. No allocation, no exceptions, no I/O, no state.

### 5.1 Interface

```cpp
namespace irr::itch {

enum class Side : std::uint8_t { Buy = 'B', Sell = 'S' };

struct Header { std::uint16_t locate; std::uint16_t tracking; std::uint64_t timestamp_ns; };

struct SystemEvent    { Header h; char code; };
struct StockDirectory { Header h; std::array<char, 8> stock; char market_category;
                        std::uint32_t round_lot; char authenticity; };
struct AddOrder       { Header h; std::uint64_t ref; Side side; std::uint32_t shares;
                        std::array<char, 8> stock; std::uint32_t price;
                        bool attributed; std::array<char, 4> mpid; };
struct OrderExecuted  { Header h; std::uint64_t ref; std::uint32_t shares; std::uint64_t match; };
struct OrderExecutedWithPrice { Header h; std::uint64_t ref; std::uint32_t shares;
                        std::uint64_t match; bool printable; std::uint32_t price; };
struct OrderCancel    { Header h; std::uint64_t ref; std::uint32_t shares; };
struct OrderDelete    { Header h; std::uint64_t ref; };
struct OrderReplace   { Header h; std::uint64_t old_ref; std::uint64_t new_ref;
                        std::uint32_t shares; std::uint32_t price; };
struct Trade          { Header h; std::uint64_t ref; char side; std::uint32_t shares;
                        std::array<char, 8> stock; std::uint32_t price; std::uint64_t match; };
struct CrossTrade     { Header h; std::uint64_t shares; std::array<char, 8> stock;
                        std::uint32_t price; std::uint64_t match; char cross_type; };
struct BrokenTrade    { Header h; std::uint64_t match; };
struct Other          { Header h; char type; };

using Event = std::variant<SystemEvent, StockDirectory, AddOrder, OrderExecuted,
                           OrderExecutedWithPrice, OrderCancel, OrderDelete, OrderReplace,
                           Trade, CrossTrade, BrokenTrade, Other>;

enum class ParseStatus : std::uint8_t { Ok, Empty, UnknownType, BadLength, BadField };

std::size_t message_length(char type) noexcept;                     // 0 for an unknown type
ParseStatus parse(std::span<const std::byte> msg, Event& out) noexcept;

}  // namespace irr::itch
```

### 5.2 Behaviour

Checks run in this order and the first that fails decides the status:

1. `msg` has zero bytes: `Empty`.
2. The type byte is not one of the 23: `UnknownType`.
3. The size is not exactly the length in 4.3: `BadLength`.
4. `A` or `F` whose side byte is not `B` or `S`, or `C` whose printable byte is not `Y` or `N`: `BadField`.
5. Otherwise `Ok`, and `out` holds the event.

When the status is not `Ok`, `out` is unchanged. The `mpid` of an `A` message is four zero bytes. Nothing else is validated: no timestamp range, no price range, no symbol check. The reason is that both books must agree on rejects, so the list of parse rejects is kept short.

### 5.3 Invariants

- Reads only bytes inside `msg`, for every input.
- Works at any address. No pointer is cast to a wider integer type; a misaligned load is undefined behaviour even where the CPU allows it.
- No signed shifts and no narrowing without a visible cast (`-Wconversion -Werror`).
- The result does not depend on whether plain `char` is signed. It is signed on x86-64 and on macOS and unsigned on Linux arm64 (checked with clang's predefined macros). A type byte of 128 or more must not become a negative index; T1.16 has 128 such bytes.
- Same input, same output.

### 5.4 Golden byte vectors

Made for this project. None of these bytes come from the Nasdaq file. They are messages of the golden script G1 ([TESTING.md](TESTING.md), section 5) plus three more.

One of them taken apart, T1.05 (`E`, 31 bytes):

| Bytes | Field | Value |
|---|---|---|
| `45` | type | `E` |
| `00 07` | locate | 7 |
| `00 02` | tracking | 2 |
| `1f 1a ce d9 f0 05` | timestamp, 6 bytes | 34,200,000,000,005 ns = 09:30:00.000000005 |
| `00 00 00 00 00 00 03 e9` | reference | 1001 |
| `00 00 00 c8` | executed shares | 200 |
| `00 00 00 00 00 00 13 89` | match number | 5001 |

| Test | Type | Length | Bytes (hex) | Expected, with status `Ok` |
|---|---|---|---|---|
| T1.01 | `S` (G1 message 1) | 12 | `53 00 00 00 00 09 d2 92 29 e0 00 4f` | SystemEvent: locate 0, tracking 0, timestamp 10800000000000 (03:00:00); code `O` |
| T1.02 | `R` (G1 message 2) | 39 | `52 00 07 00 00 09 d2 92 29 e3 e8 49 52 52 41 20 20 20 20 4e 20 00 00 00 64 4e 43 5a 20 50 4e 20 31 4e 00 00 00 00 4e` | StockDirectory: locate 7, tracking 0, timestamp 10800000001000 (03:00:00 plus 1000 ns); stock `IRRA    `, market category `N`, round lot 100, authenticity `P` |
| T1.03 | `A` (G1 message 3) | 36 | `41 00 07 00 00 1f 1a ce d9 f0 01 00 00 00 00 00 00 03 e9 42 00 00 01 f4 49 52 52 41 20 20 20 20 00 01 86 a0` | AddOrder: locate 7, tracking 0, timestamp 34200000000001 (09:30:00 plus 1 ns); reference 1001, side Buy, shares 500, stock `IRRA    `, price 100000 (10.0000), not attributed |
| T1.04 | `F` (G1 message 5) | 40 | `46 00 07 00 00 1f 1a ce d9 f0 03 00 00 00 00 00 00 03 eb 53 00 00 00 c8 49 52 52 41 20 20 20 20 00 01 88 94 54 45 53 54` | AddOrder: locate 7, tracking 0, timestamp 34200000000003 (09:30:00 plus 3 ns); reference 1003, side Sell, shares 200, stock `IRRA    `, price 100500 (10.0500), attributed, mpid `TEST` |
| T1.05 | `E` (G1 message 7) | 31 | `45 00 07 00 02 1f 1a ce d9 f0 05 00 00 00 00 00 00 03 e9 00 00 00 c8 00 00 00 00 00 00 13 89` | OrderExecuted: locate 7, tracking 2, timestamp 34200000000005 (09:30:00 plus 5 ns); reference 1001, shares 200, match 5001 |
| T1.06 | `C` (G1 message 8) | 36 | `43 00 07 00 02 1f 1a ce d9 f0 06 00 00 00 00 00 00 03 eb 00 00 00 32 00 00 00 00 00 00 13 8a 59 00 01 88 30` | OrderExecutedWithPrice: locate 7, tracking 2, timestamp 34200000000006 (09:30:00 plus 6 ns); reference 1003, shares 50, match 5002, printable true, price 100400 (10.0400) |
| T1.07 | `X` (G1 message 9) | 23 | `58 00 07 00 00 1f 1a ce d9 f0 07 00 00 00 00 00 00 03 ea 00 00 00 64` | OrderCancel: locate 7, tracking 0, timestamp 34200000000007 (09:30:00 plus 7 ns); reference 1002, shares 100 |
| T1.08 | `D` (G1 message 20) | 19 | `44 00 07 00 00 1f 1a ce d9 f0 12 00 00 00 00 00 00 03 eb` | OrderDelete: locate 7, tracking 0, timestamp 34200000000018 (09:30:00 plus 18 ns); reference 1003 |
| T1.09 | `U` (G1 message 10) | 35 | `55 00 07 00 00 1f 1a ce d9 f0 08 00 00 00 00 00 00 03 ea 00 00 00 00 00 00 03 ed 00 00 01 90 00 01 87 04` | OrderReplace: locate 7, tracking 0, timestamp 34200000000008 (09:30:00 plus 8 ns); old reference 1002, new reference 1005, shares 400, price 100100 (10.0100) |
| T1.10 | `P` (G1 message 11) | 44 | `50 00 07 00 02 1f 1a ce d9 f0 09 00 00 00 00 00 00 00 00 42 00 00 00 19 49 52 52 41 20 20 20 20 00 01 87 cc 00 00 00 00 00 00 13 8b` | Trade: locate 7, tracking 2, timestamp 34200000000009 (09:30:00 plus 9 ns); reference 0, side `B`, shares 25, stock `IRRA    `, price 100300 (10.0300), match 5003 |
| T1.11 | `Q` | 40 | `51 00 07 00 02 1f 1a ce d9 f0 14 00 00 00 01 2a 05 f2 00 49 52 52 41 20 20 20 20 00 01 87 cc 00 00 00 00 00 00 13 8e 43` | CrossTrade: locate 7, tracking 2, timestamp 34200000000020 (09:30:00 plus 20 ns); shares 5000000000 (more than 32 bits hold), stock `IRRA    `, price 100300 (10.0300), match 5006, cross type `C` |
| T1.12 | `B` | 19 | `42 00 07 00 02 1f 1a ce d9 f0 15 00 00 00 00 00 00 13 8a` | BrokenTrade: locate 7, tracking 2, timestamp 34200000000021 (09:30:00 plus 21 ns); match 5002 |
| T1.19 | `A`, high bits (G1 message 6) | 36 | `41 ff fe 00 01 1f 1a ce d9 f0 04 80 00 00 00 00 00 00 01 53 80 00 00 01 49 52 52 42 20 20 20 20 77 35 94 00` | AddOrder: locate 65534, tracking 1, timestamp 34200000000004 (09:30:00 plus 4 ns); reference 9223372036854775809, side Sell, shares 2147483649, stock `IRRB    `, price 2000000000 (200000.0000), not attributed |
| T1.19 | `A`, all ones | 36 | `41 ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff 42 ff ff ff ff 5a 5a 5a 5a 5a 5a 5a 5a ff ff ff ff` | AddOrder: locate 65535, tracking 65535, timestamp 281474976710655; reference 18446744073709551615, side Buy, shares 4294967295, stock `ZZZZZZZZ`, price 4294967295, not attributed |

Header-only types: build the vector from this rule. Byte 0 is the type, then `01 02`, `03 04`, `05 06 07 08 09 0a`, then spaces (`20`) up to the length. Expected: `Ok`, `Other`, locate 258, tracking 772, timestamp 5,523,445,909,770 (hex `05060708090a`).

### 5.5 What is deliberately missing

Parsing `H`, `Y`, `L`, `V`, `W`, `K`, `J`, `h`, `I`, `N`, `O` beyond the header, and the ten other fields of `R`. The book does not need them. Their length is still checked.

## 6. Hashes

Everything here works on unsigned 64-bit integers, modulo 2^64. Fields are first decoded from big-endian into integers, so no byte order is involved in H, K or V. When a hash is printed it is 16 lower-case hex digits. When it is written to a file or a reply it is 8 bytes, big-endian.

### 6.1 mix64

For a 64-bit x, all shifts logical (zeros enter from the left):

- z1 = x + `9E3779B97F4A7C15`
- z2 = (z1 xor (z1 >> 30)) × `BF58476D1CE4E5B9`
- z3 = (z2 xor (z2 >> 27)) × `94D049BB133111EB`
- mix64(x) = z3 xor (z3 >> 31)

This is the output step of SplitMix64. Constants checked against [Vigna's public-domain text](https://prng.di.unimi.it/splitmix64.c). It is a bijection: two different inputs never give the same output.

Step by step, x = 0:

| Step | Value |
|---|---|
| z1 | `9e3779b97f4a7c15` |
| z1 xor (z1 >> 30) | `9e3779bb07979af0` |
| z2 | `6f68261b57e7a770` |
| z2 xor (z2 >> 27) | `6f682616bae3641a` |
| z3 | `e220a838bf5c9dde` |
| mix64(0) | `e220a8397b1dcdaf` |

Vectors:

| x | mix64(x) |
|---|---|
| `0000000000000000` | `e220a8397b1dcdaf` |
| `0000000000000001` | `910a2dec89025cc1` |
| `8000000000000000` | `481ec0a212a9f3db` |
| `ffffffffffffffff` | `e4d971771b652c20` |

### 6.2 What one order contributes

For a live order with reference `ref` (64 bits), `price` (32), remaining `shares` (32), `locate` (16) and `side` (the ASCII byte, `B` = 66 = hex 42, `S` = 83 = hex 53):

- w2 = price × 2^32 + shares
- w3 = locate × 2^8 + side
- a = mix64(ref)
- b = mix64(a xor w2)
- contribution = mix64(b xor w3)

| case | ref | price | shares | locate | side | w2 | w3 | a | b | contribution |
|---|---|---|---|---|---|---|---|---|---|---|
| G1 message 3 | `00000000000003e9` | 100000 | 500 | 7 | `B` | `000186a0000001f4` | `0000000000000742` | `533e00f7f3c606d4` | `71f53cb0c5008b09` | `25198a2c82ce2046` |
| the same order after 200 shares trade | `00000000000003e9` | 100000 | 300 | 7 | `B` | `000186a00000012c` | `0000000000000742` | `533e00f7f3c606d4` | `5ab444923d7f9050` | `8db7a7f513c4d12f` |
| same order, sell side | `00000000000003e9` | 100000 | 500 | 7 | `S` | `000186a0000001f4` | `0000000000000753` | `533e00f7f3c606d4` | `71f53cb0c5008b09` | `2a3055e77a395bc3` |
| all zero | `0000000000000000` | 0 | 0 | 0 | `B` | `0000000000000000` | `0000000000000042` | `e220a8397b1dcdaf` | `a706dd2f4d197e6f` | `f90a6ba5e67f0787` |
| G1 message 6, high bits set | `8000000000000001` | 2000000000 | 2147483649 | 65534 | `S` | `7735940080000001` | `0000000000fffe53` | `dc29f439bcbdda2a` | `4ac79b8d1f83b71e` | `4f127c5c4a5f341e` |
| all ones | `ffffffffffffffff` | 4294967295 | 4294967295 | 65535 | `B` | `ffffffffffffffff` | `0000000000ffff42` | `e4d971771b652c20` | `6309143e67a47936` | `64e803a8b032db75` |

The vectors in this section and in [TESTING.md](TESTING.md) were computed by two scratch programs written separately in C++ and in Java, outside this folder and not kept in it. Their outputs were compared with `diff` and were identical.

### 6.3 State hash H

H is the sum, modulo 2^64, of the contributions of all live orders. The empty book has H = 0.

A sum is used, not xor, because inserting the same order twice by mistake cancels under xor and shows up in a sum.

How each message changes H:

| Message accepted | Change |
|---|---|
| `A`, `F` | add the contribution of the new order |
| `E`, `C`, `X` | subtract the contribution with the old shares; if shares remain, add the contribution with the new shares |
| `D` | subtract the contribution |
| `U` | subtract the contribution of the original; add the contribution of the replacement (new reference, same locate and side, new shares and price) |
| every other type, and every rejected message | none |

Worked example, G1 message 7 (200 of 500 shares of order 1001 trade):

| Quantity | Value |
|---|---|
| H after message 6 | `90e2f917d7a41360` |
| minus contribution with 500 shares | `25198a2c82ce2046` |
| gives | `6bc96eeb54d5f31a` |
| plus contribution with 300 shares | `8db7a7f513c4d12f` |
| H after message 7 | `f98116e0689ac449` |

### 6.4 Chain K

K0 = 0. After **every** message n, of any type, accepted or rejected: K(n) = mix64(K(n-1) xor H(n)).

K depends on every H and on their order and number. Two programs with the same K after n messages had the same H after each of them, up to the chance of a 64-bit collision. The final H alone proves little: in G1 the book ends empty, so H is 0 for a correct book and also for a program that does nothing. Their K values differ.

First seven messages of G1:

| n | type | live | H after n | K after n |
|---|---|---|---|---|
| 1 | `S` | 0 | `0000000000000000` | `e220a8397b1dcdaf` |
| 2 | `R` | 0 | `0000000000000000` | `a706dd2f4d197e6f` |
| 3 | `A` | 1 | `25198a2c82ce2046` | `849969f89a523481` |
| 4 | `A` | 2 | `e10f53c8083d44fe` | `151c6526e1b71307` |
| 5 | `F` | 3 | `41d07cbb8d44df42` | `2524d35aede498d5` |
| 6 | `A` | 4 | `90e2f917d7a41360` | `a8527f6e5b66bae1` |
| 7 | `E` | 4 | `f98116e0689ac449` | `2788d06fe75e41a0` |

### 6.5 Level hash V

V checks the price levels, which H does not see. It is computed from scratch (not incrementally) at each checkpoint and at the end.

For every non-empty level with `locate`, `side`, `price`, total shares T (64 bits) and order count N:

- w4 = locate × 2^40 + side × 2^32 + price
- level contribution = mix64(mix64(mix64(w4) xor T) xor N)

V is the sum modulo 2^64. No levels: V = 0.

### 6.6 Stream hash F

Used in M2, before the book exists, to prove that the delivered message bytes equal the file. 64-bit FNV-1a ([RFC 9923](https://www.rfc-editor.org/rfc/rfc9923.txt)): start with `cbf29ce484222325`; for each byte, xor it in, then multiply by `100000001b3`. For each delivered message, feed the two length bytes (big-endian) and then the message bytes. (For a whole file that is FNV-1a over the file's bytes up to the end record.)

Vectors from the RFC: empty input `cbf29ce484222325`; `a` gives `af63dc4c8601ec8c`; `foobar` gives `85944171f73967e8`. F after each message of G1 is in [TESTING.md](TESTING.md).

### 6.7 Hash log

A file of raw 8-byte big-endian H values, one per message, no header. Message n is at bytes 8(n-1) to 8n-1. `cmp` prints the first differing byte, counted from 1; that byte belongs to message (byte - 1) div 8 + 1. One BX day is about 29 million messages (estimate: 862,946,629 bytes at 29.6 bytes a message), so a log is about 233 MB.

### 6.8 Traps by language

| Language | Trap |
|---|---|
| Java | `>>` copies the sign bit; only `>>>` is logical. With the wrong shift K differs at message 1 and H at message 3 of G1 |
| Java | `byte` is signed: combine bytes only after masking with `0xFF` |
| Java | shares and price must become non-negative `long` values before w2 is built |
| Java | `long` addition and multiplication wrap exactly like unsigned 64-bit; comparison and printing do not |
| C++ | small unsigned types promote to `int`; shifting a `std::uint16_t` left by 48 is undefined until it is widened |
| C++ | unsigned overflow is defined, signed overflow is not |
| C on the board | `uint32_t` shifted by 32 is undefined; widen first |

### 6.9 What the hashes cannot see

Queue position inside a level, symbol names, MPIDs, match numbers and execution prices. Queue position is checked another way (section 7.6). A misreading of the specification that both books share is also invisible; [TESTING.md](TESTING.md) section 9 lists the checks from outside.

## 7. Slow book in C++

Plain standard containers. Its job is to be right and easy to explain.

### 7.1 State

- Orders by reference: locate, side, price, remaining shares, and the way to find the order inside its level.
- Levels by (locate, side) and price, sorted by price, in `std::map`: total shares (64 bits), and the orders in arrival order.
- H, K, message count, counters.

### 7.2 Interface

```cpp
namespace irr {

std::uint64_t mix64(std::uint64_t x) noexcept;                                     // 6.1
std::uint64_t order_contribution(std::uint64_t ref, std::uint32_t price, std::uint32_t shares,
                                 std::uint16_t locate, itch::Side side) noexcept;  // 6.2
std::uint64_t level_contribution(std::uint16_t locate, itch::Side side, std::uint32_t price,
                                 std::uint64_t shares, std::uint64_t orders) noexcept;  // 6.5

enum class Reject : std::uint8_t { None, Empty, BadLength, BadField, ZeroShares,
                                   UnknownRef, LocateMismatch, DupRef, OverReduce };

struct LevelView { std::uint32_t price; std::uint64_t shares; std::uint64_t orders; };

struct BookCounters {
  std::array<std::uint64_t, 256> types{};    // by type byte; known types only, accepted or not
  std::array<std::uint64_t, 9> rejects{};    // by Reject; entry 0 stays 0
  std::uint64_t unknown_types = 0;
  std::uint64_t exec_total = 0, exec_best_price = 0, exec_front = 0, crossed = 0;  // 7.6
};

class Book {
 public:
  Reject apply(std::span<const std::byte> msg);          // parse, change the book, update H and K
  std::uint64_t messages() const noexcept;
  std::uint64_t state_hash() const noexcept;             // H
  std::uint64_t chain() const noexcept;                  // K
  std::uint64_t level_hash() const;                      // V, from scratch
  std::uint64_t state_hash_from_scratch() const;         // for tests
  std::size_t live_orders() const noexcept;
  std::optional<LevelView> best(std::uint16_t locate, itch::Side side) const;
  const BookCounters& counters() const noexcept;
  // for tests and --check-every, not for the replay loop:
  bool check_invariants() const;                         // all of 7.5, walks everything
  std::vector<std::uint64_t> queue(std::uint16_t locate, itch::Side side,
                                   std::uint32_t price) const;  // references, front first
};

}  // namespace irr
```

### 7.3 Rules, with the order of the checks

All checks happen before any change. A rejected message leaves the book, H and V as they were; K still advances. The first failing check names the reason. Both books must use this order, or their reject counts differ.

| Message | Checks, in order | Then |
|---|---|---|
| zero bytes | `Empty` | |
| unknown type | not a reject; counted as `unknown_types` | nothing changes |
| wrong length | `BadLength` | |
| bad side or printable byte | `BadField` | |
| `A`, `F` | shares = 0: `ZeroShares`; reference live: `DupRef` | insert at the back of its level |
| `E`, `C`, `X` | shares = 0: `ZeroShares`; reference not live: `UnknownRef`; locate differs from the order's: `LocateMismatch`; shares greater than remaining: `OverReduce` | reduce; at zero, remove the order |
| `D` | `UnknownRef`; `LocateMismatch` | remove |
| `U` | shares = 0: `ZeroShares`; original not live: `UnknownRef`; `LocateMismatch`; new reference live (the original counts as live): `DupRef` | remove the original; insert the replacement at the back of its level |
| all others | none | nothing changes |

For real BX data every reject count should be 0. Over the whole day (29,156,757 messages, `scripts/whole_day.sh`) both books count 0 for every reason. So the day says nothing about the order of the checks: only the constructed flows test it.

### 7.4 Levels

- A level exists exactly while it has at least one order.
- A reduction keeps the order's place in the queue. A replacement goes to the back, even at the same price. (Default. A BX filing of November 2018 says that resting orders "will be executed in price/display/time priority pursuant to Rule 4757": [SR-BX-2018-058](https://www.federalregister.gov/documents/full_text/text/2018/12/04/2018-26273.txt), footnote 12. The feed holds displayed orders only, so among them that is price, then time. `CHECK:` that a replacement always loses its place, in BX Equity 4 of the [BX rulebook](https://listingcenter.nasdaq.com/rulebook/bx/rules/BX%20Equity%204), which answered 403 to a script; read it in a browser. The check in 7.6 tests it: with this rule 578,839 of 578,839 executions hit the front of their queue, and with the other rule, that a replacement at the same price keeps its place, 578,836 do (`scripts/referee_controls.sh`, R2). Only 2,709 of 1,741,672 replacements keep the price, and only 3 executions tell the two rules apart, so this is weak evidence for a rule that all the available evidence supports.)
- Best bid is the highest bid price, best ask the lowest ask price, per locate.

### 7.5 Invariants (`check_invariants()` after every message in unit tests, every 100,000 in long runs)

1. Incremental H equals H from scratch.
2. Each level's total equals the sum of its orders' shares; its count equals the number of its orders.
3. Every live order is in exactly one level, the one for its locate, side and price; no order has zero shares.
4. No empty level.
5. `live_orders()` equals the number of references held.

### 7.6 Counters that use the exchange as a referee

The exchange's own matching leaves traces that this project did not produce. The C++ book counts them; they are not part of the Java comparison.

| Counter | When | Expectation |
|---|---|---|
| `exec_total` | each accepted `E` | 578,839 on the recorded day |
| `exec_best_price` | the executed order's price is the best on its side for that locate, just before applying | near all; 578,839 |
| `exec_front` | and the order is first in that level's queue | near all; 578,839 |
| `crossed` | after an accepted `A`, `F` or `U` with 09:30:00 <= time < 16:00:00, best bid >= best ask for that locate | near zero; 0 |

A wrong side, price, offset or queue rule makes these collapse. Explain every class of exception you find; do not tune the rule to reach 100 percent. On the recorded day there is no exception. That the counters can move is shown with planted bugs (TESTING 8, R1 to R4 and P7).

### 7.7 Output

`irr_book` and the Java program print the same lines, so that `diff` can compare them. Reasons and types are in fixed order; types with a zero count are left out; types are sorted by byte value. `types` counts every message of a known type, accepted or not; unknown types are counted only in `unknown_types`, empty messages only in `empty`. If `--limit` stops the reading, the `end=` line is `end=limit`; the program stops after N messages without looking further, so an input of exactly N messages also ends with `end=limit`, and `--limit 0` reads nothing. Checkpoint lines are printed when they happen, before the `end=` line. With a byte after the end record the line is `end=marker`, the other lines follow, the error goes to standard error and the exit code is 3.

```text
end=eof
messages=22 unknown_types=0 live=0 H=0000000000000000 K=77c5a3f33ae52da9 V=0000000000000000
rejects empty=0 bad_length=0 bad_field=0 zero_shares=1 unknown_ref=1 locate_mismatch=1 dup_ref=2 over_reduce=1
types A=5 C=1 D=4 E=3 F=1 P=1 R=1 S=2 U=2 X=2
```

Those are the expected lines for G1. At each checkpoint both also print `checkpoint n=... live=... H=... K=... V=...`. Only the C++ program then prints a referee line; for G1 it is `referee exec_total=2 exec_best_price=1 exec_front=1 crossed=0`. (Two executions are accepted. Message 7 hits order 1001, first in the queue at the best bid. Message 12 hits the same order after message 10 has put a better bid above it.)

## 8. Second book in Java 21

Purpose: a second opinion written in another language, from this specification. Not a port.

Rules for the writing:

- Written without reading any C++ file of this project. Sources: this file, the Nasdaq PDFs and the Java API documentation.
- Reads the recorded file directly, not the network.
- Different design where that is natural: orders as immutable records replaced on change; levels in `TreeMap` keyed by price, one map per (locate, side).

Files and budgets:

| File | Lines | Job |
|---|---|---|
| `java/src/irr/Mix.java` | 20 | mix64 and the contribution formulas |
| `java/src/irr/ItchReader.java` | 60 | BinaryFILE records from an `InputStream` (section 3) |
| `java/src/irr/Msg.java` | 80 | lengths and field access for the types the book needs |
| `java/src/irr/Book.java` | 110 | rules of 7.3, H, K, V, counters |
| `java/src/irr/Main.java` | 30 | arguments, loop, hash log, the lines of 7.7 |

Interface, so that the tests can be written before the code (package `irr`; the tests are in the same package; the shape of `Msg` is free):

```java
enum Reject { NONE, EMPTY, BAD_LENGTH, BAD_FIELD, ZERO_SHARES, UNKNOWN_REF, LOCATE_MISMATCH, DUP_REF, OVER_REDUCE }
record Level(long price, long shares, long orders) {}

final class Mix {
  static long mix64(long x);                                                       // 6.1
  static long order(long ref, long price, long shares, int locate, int side);      // 6.2
  static long level(int locate, int side, long price, long shares, long orders);   // 6.5
}
final class ItchReader {                        // section 3
  enum End { NONE, EOF, MARKER, TRUNCATED, TRAILING }
  ItchReader(InputStream in);
  byte[] next() throws IOException;             // null when there is no further message
  End end();                                    // NONE until next() has returned null
}
final class Book {
  Reject apply(byte[] msg);
  long messages(); long stateHash(); long chain(); long levelHash(); int liveOrders();
  Level best(int locate, char side);            // null if that side is empty
  long rejects(Reject reason); long unknownTypes(); long count(int typeByte);
}
final class Main {
  static int run(String[] args, InputStream in, PrintStream out) throws IOException;  // returns the exit code
  public static void main(String[] args) throws IOException;                          // exits with it
}
```

Command line: `java -cp build/java irr.Main [--hashlog FILE] [--limit N] [--checkpoint N] < records`. Same exit codes as `irr_book` (section 15).

Build: plain `javac`, no Gradle. Reasons: Gradle is not installed, a wrapper would add a binary jar and a second JDK through Homebrew, and five files need no build tool. Tests run on the JUnit 5 console launcher, one jar fetched from Maven Central with its SHA-256 checked ([DATA.md](DATA.md)).

```sh
javac --release 21 -Xlint:all -Werror -d build/java $(find java/src -name '*.java')
```

Invariants: those of 7.5 except the queue order inside a level, which the Java book does not need.

### 8.1 Third book in Rust (added Dec 1, 2026)

A third implementation of sections 4 to 7, in `rust/` (Cargo workspace, no `unsafe`, no dependency). It reads the same BinaryFILE input as the Java book, takes the same arguments (`--hashlog`, `--limit`, `--checkpoint`, `--check-every`), prints the lines of 7.7 without the referee line, writes the hash log of 6.7 and returns the exit codes of section 15.

| Path | Job |
|---|---|
| `rust/irr-core/src/mix.rs` | mix64 and the contribution formulas |
| `rust/irr-core/src/itch.rs` | lengths and parser of section 5 |
| `rust/irr-core/src/book.rs` | rules of 7.3, H, K, V, counters, invariants of 7.5 |
| `rust/irr-book/src/reader.rs`, `lib.rs`, `main.rs` | BinaryFILE records (section 3), arguments, loop, hash log, the lines of 7.7 |
| `rust/irr-book/src/bin/hashcmp.rs` | compares two hash logs record by record |

Written from sections 3 to 8 of this file, DATA and the vectors of TESTING, without reading any C++ or Java file of this project. It does not keep the order of the orders inside a level, so it has no `queue()` and no referee counters (7.6); H, K and V do not depend on that order. Programs: `irr_book_rs` and `hashcmp`. Commands: `scripts/rust_check.sh` (format, lint, tests), `scripts/rust_book.sh` (the whole day against both other books), `scripts/rust_mutants.sh`.

## 9. MoldUDP64 packets and decoder

Source: [MoldUDP64 V 1.00](https://www.nasdaqtrader.com/content/technicalsupport/specifications/dataproducts/moldudp64.pdf) (6 pages, last log entry Aug 2, 2024, "Updated formatting").

### 9.1 Formats

Downstream packet header, 20 bytes:

| Offset | Width | Field | Notes |
|---|---|---|---|
| 0 | 10 | session | ASCII |
| 10 | 8 | sequence number | of the first message in the packet; for heartbeat and end of session, the next expected sequence number |
| 18 | 2 | message count | 0 = heartbeat; 65535 (`ffff`) = end of session; otherwise the number of blocks |

Message block: 2-byte length (not counting itself), then that many bytes. The first block starts at offset 20. A length of zero is allowed by the document.

Request packet (to a re-request server): the same 20 bytes, with "requested message count" in the last field. **Not implemented here.** It is listed because it is what the real protocol does when both lines lose a packet.

Heartbeats are typically sent once a second. End-of-session packets replace heartbeats for a short while.

### 9.2 Interface

```cpp
namespace irr::mold {
enum class DecodeStatus : std::uint8_t { Ok, TooShort, Truncated, Trailing };
enum class PacketKind   : std::uint8_t { Data, Heartbeat, EndOfSession };
struct PacketView {
  std::array<char, 10> session;
  std::uint64_t seq;
  std::uint16_t count;                       // blocks; 0 for heartbeat and end of session
  PacketKind kind;
  std::span<const std::byte> blocks;         // exactly the block bytes, already checked
};
DecodeStatus decode(std::span<const std::byte> datagram, PacketView& out) noexcept;
std::span<const std::byte> skip_blocks(const PacketView& p, std::uint16_t skip) noexcept; // skip <= count
}
```

### 9.3 Behaviour

1. Fewer than 20 bytes: `TooShort`.
2. Count 0 or 65535: no blocks may follow; any byte after the header: `Trailing`.
3. Otherwise walk `count` blocks. A length field or a message that does not fit: `Truncated`. Bytes left after the last block: `Trailing`.
4. `Ok` fills `out`. Any other status leaves it unchanged.

The sequence number may be anything, including values where `seq + count` would pass 2^64 - 1; such a packet is `Ok` for the decoder and the arbiter ignores it (rule R2, counter `bad_seq`).

### 9.4 Vectors

Session `IRRTEST001`.

| Vector | Bytes (hex) | Meaning |
|---|---|---|
| heartbeat, 20 bytes | `49 52 52 54 45 53 54 30 30 31 00 00 00 00 00 00 00 17 00 00` | next expected sequence number 23, no messages |
| end of session, 20 bytes | `49 52 52 54 45 53 54 30 30 31 00 00 00 00 00 00 00 17 ff ff` | session ended, next would have been 23 |
| data, 62 bytes | `49 52 52 54 45 53 54 30 30 31 00 00 00 00 00 00 00 13 00 02 00 13 44 ff fe 00 01 1f 1a ce d9 f0 11 80 00 00 00 00 00 00 01 00 13 44 00 07 00 00 1f 1a ce d9 f0 12 00 00 00 00 00 00 03 eb` | first sequence 19, 2 blocks: G1 messages 19 and 20, each `00 13` (19 bytes) then the message |

Cut the last byte off the data packet: `Truncated`. Add one byte: `Trailing`. Cut it to 19 bytes: `TooShort`. Set its count to 1: `Trailing`. Set its count to 3: `Truncated`.

## 10. A/B arbiter

Pure: packets and a clock value in, events out. No sockets, no threads, no clock of its own.

### 10.1 Interface

```cpp
namespace irr {
struct Run { std::uint64_t first_seq; std::uint16_t count; std::span<const std::byte> blocks; };
struct RunSink {
  virtual ~RunSink() = default;
  virtual void on_run(const Run&) = 0;                              // span valid during the call only
  virtual void on_gap(std::uint64_t first, std::uint64_t last) = 0; // both inclusive
  virtual void on_end(std::uint64_t next_seq) = 0;                  // at most once
};
struct ArbiterConfig { std::uint64_t start_seq = 1; std::uint64_t gap_timeout_ns = 50'000'000;
                       std::size_t max_pending = 256; };
struct ArbiterCounters {
  std::uint64_t heartbeats = 0, wrong_session = 0, after_end = 0, bad_seq = 0, eos_conflict = 0,
                dup = 0, late = 0, partial = 0, pending_superseded = 0, overflow = 0,
                runs = 0, messages = 0, gaps = 0, missing = 0;  // messages delivered; messages in gaps
};
class Arbiter {
 public:
  Arbiter(const ArbiterConfig&, RunSink&);
  void on_packet(unsigned line, std::uint64_t now_ns, const mold::PacketView&);
  void on_tick(std::uint64_t now_ns);
  std::uint64_t next_seq() const noexcept;
  bool ended() const noexcept;
  const ArbiterCounters& counters() const noexcept;
};
}
```

### 10.2 State

- `next`: the next sequence number to deliver. Starts at `start_seq`.
- `session`: unset until the first packet.
- `pending`: packets that start beyond `next`, copied, keyed by their first sequence number, at most `max_pending`.
- `since`: when the current gap was noticed, or unset.
- `line_next[2]`: the highest "next expected" seen on each line (first sequence + count for data; the sequence field for heartbeat and end of session). Both start at `start_seq`, so an end number below the first message to deliver is a conflict (R4); with 0 it would be accepted as the first evidence and `on_end` would never come.
- `eos`: the end sequence number, once an end-of-session packet has been accepted (R4). From then on nothing may lie beyond it (R2).
- `gaps`: the ranges declared missing, for counting late packets.

"Evidence" is the largest of `line_next[0]`, `line_next[1]`, `eos` if set, and the end of every pending packet. A gap is open while evidence > `next`.

### 10.3 Rules

| # | Situation | Action |
|---|---|---|
| R0 | first packet | adopt its session |
| R1 | another session | count `wrong_session`, ignore |
| R2 | after `on_end`; or first sequence + count would pass 2^64 - 1; or `eos` is set and data or a heartbeat reaches beyond it (first sequence + count > `eos`) | count `after_end`, `bad_seq` or `eos_conflict`, ignore |
| R3 | heartbeat at s | count `heartbeats`; update `line_next`; no delivery |
| R4 | end of session at s | if s < evidence (something at or beyond s has already been seen), or a different `eos` is already set: count `eos_conflict` and change nothing. Else set `eos` and update `line_next` |
| R5 | data s..e-1 with e <= `next` | nothing to deliver. If it overlaps a declared gap: count `late`; else count `dup` |
| R6 | data with s <= `next` < e | deliver from `next` to e-1, skipping the blocks before `next` (count `partial` if any were skipped); set `next` = e; then drain |
| R7 | data with s > `next` | if the same s is already pending with at least as many messages: count `dup`. Otherwise store a copy (a longer one replaces a shorter one). If more than `max_pending` are held: count `overflow`, declare now |
| R8 | drain | while the first pending packet starts at or before `next`: take it out; if it ends after `next`, deliver the new part (count `partial` if blocks were skipped) and advance `next`; else count `pending_superseded` |
| R9 | after any of the above | if `eos` is set, `next` equals it and nothing is pending: `on_end`, once. If no gap is open: clear `since`. If a gap is open and `since` is unset: `since` = now. If a gap is open and messages were delivered just now: `since` = now (a new gap has its own time) |
| R10 | tick, gap open, now - `since` >= timeout | declare |
| R11 | declare | the target is the first pending start, or the evidence if nothing is pending. `on_gap(next, target - 1)`; remember the range; `next` = target; drain; restart or clear `since` by R9 |

R2 and R4 together keep the stream able to end: without them an end number below a pending packet, or data beyond the end number, would leave `next` past `eos` and `on_end` would never come (S18, S19). One `on_gap` may cover several lost packets: neighbours lost together make one event.

### 10.4 Worked example

`next` = 1001, timeout 50 ms. Line A loses 1001 to 1010. Line B delivers 1005 to 1020 at 0 ms. Line A delivers 1011 to 1015 at 1 ms. Messages 1001 to 1004 arrive on line A late.

| Time | Input | State after | Events |
|---|---|---|---|
| 0 ms | B 1005, 16 messages | pending {1005: 16}, since 0 | |
| 1 ms | A 1011, 5 messages | pending {1005: 16, 1011: 5}, since 0 | |
| case 1, 2 ms | A 1001, 4 messages | next 1021, pending empty | run 1001-1004; run 1005-1020; the 1011 packet is superseded |
| case 2, 49 ms | tick | unchanged (49 < 50) | |
| case 2, 50 ms | tick | next 1021, pending empty | gap 1001-1004; run 1005-1020; 1011 superseded |
| case 2, 60 ms | A 1001, 4 messages | unchanged | none; counted `late` |

In case 2 the book never sees 1001 to 1004. It is stale from that point: references from the missing adds will be unknown. Nothing in this project repairs that. A real client would ask a re-request server, or reload a snapshot.

### 10.5 Invariants

- Runs and gaps, taken in order, cover `start_seq` to `next - 1` exactly once, without overlap.
- Every delivered byte equals the byte that was sent under that sequence number.
- If every packet reaches at least one line, pending never overflows, and the timeout never expires: no gap is reported.
- Once an end-of-session packet has been accepted, ticks alone lead to `on_end`, after at most one timeout for each open gap.
- Memory is bounded by `max_pending` packets of at most 1,472 bytes, plus the list of declared gaps.

### 10.6 What this is not

The two lines are our own copies of one file over one cable. Loss on each is drawn by our sender. This shows the repair logic. It shows nothing about independent network paths.

Nothing is authenticated. One packet of the right session with a sequence number far ahead is enough: once the timeout passes without a delivery, the arbiter declares everything up to that number lost and counts the real messages that follow as `late`. Session check and UDP checksum protect against accidents only.

Nineteen scenarios with expected events are in [TESTING.md](TESTING.md), section 4.2.

## 11. Bounded queue

One producer (reader), one consumer (book thread). A mutex and two condition variables. Not lock-free, and never called so.

```cpp
namespace irr {
template <class T> class BoundedQueue {
 public:
  explicit BoundedQueue(std::size_t capacity);   // capacity >= 1
  bool push(T&& item);                           // blocks while full; false once closed
  std::optional<T> pop();                        // blocks while empty; nullopt once closed and empty
  void close() noexcept;                         // may be called twice, from any thread
  std::uint64_t full_waits() const;              // pushes that had to wait
  std::size_t high_water() const;                // most items held at once
};
}
```

Invariants: first in, first out; at most `capacity` items; after `close`, items already inside can still be popped; no thread sleeps forever after `close`; no notification is lost (a waiter always re-checks its condition in a loop).

When the queue is full the reader waits. Packets then pile up in the kernel's socket buffer and, if that overflows, are dropped there. The drop shows as a sequence gap and in the `SO_RXQ_OVFL` count. Nothing repairs it: a packet the kernel drops on both lines is reported missing like one the sender dropped, so in an overloaded run the missing set is larger than the seed predicts, and the end-of-session packets can be dropped as well, in which case the receiver does not end until it is stopped (exit code 7). Overload is a fault of the run, not a mode of the receiver.

## 12. Receiver: sockets and threads

Linux only. One reader thread, one book thread, one queue. A `--threads 1` mode calls the consumer directly from the reader; it exists so that the cost of the second thread can be measured.

```cpp
namespace irr {
struct ReceiverConfig {
  std::string if_addr, group_a, group_b, reply_addr;
  std::uint16_t port = 30777, reply_port = 30778;
  ArbiterConfig arbiter;
  std::size_t queue_capacity = 1024;
  bool two_threads = true;
  std::uint32_t spin_us = 0;                              // busy-wait before each reply (16.8)
  std::function<void(std::string_view role)> on_thread_start;  // naming and pinning, done by the app
};
ReceiverReport run_receiver(const ReceiverConfig&, Consumer&, std::stop_token);  // counters of 12.6
}
```

### 12.1 Sockets

| Step | Requirement | Why, or source |
|---|---|---|
| two UDP sockets | one per line, `SO_REUSEADDR`, bound to the **group address** and port 30777 | a socket bound to the wildcard address on this port would receive both groups |
| `IP_ADD_MEMBERSHIP` | on the interface with the receiver address, never the default interface | [IP_ADD_MEMBERSHIP(2const)](https://man7.org/linux/man-pages/man2/IP_ADD_MEMBERSHIP.2const.html) |
| `IP_MULTICAST_ALL` = 0 | the default 1 delivers groups joined by any socket on the system | [IP_MULTICAST_ALL(2const)](https://man7.org/linux/man-pages/man2/IP_MULTICAST_ALL.2const.html) |
| `SO_RCVBUF` | ask for 8 MiB; print what the kernel gave (it doubles the value and caps it at `net.core.rmem_max`) | [socket(7)](https://man7.org/linux/man-pages/man7/socket.7.html) |
| `SO_RXQ_OVFL` = 1 | read the drop count from the control message | socket(7) |
| one UDP socket for replies | bound to the receiver address, connected to the reply address | |
| receive buffer | 2,048 bytes; a datagram larger than 1,472 bytes is counted `oversize` and dropped | [udp(7)](https://man7.org/linux/man-pages/man7/udp.7.html) |

### 12.2 Reader loop, in words

Wait on both sockets with `poll` and a 10 ms timeout. For each ready socket, receive until it would block, with a cap of 64 datagrams per socket per turn so that one line cannot starve the other. Take one monotonic time stamp right after each receive returns. Decode; on failure count by status and go on. Hand the packet and time to the arbiter. After a turn, tick the arbiter if neither socket holds a datagram (a `poll` with timeout 0 finds nothing); otherwise start the next turn without a tick. What a tick makes deliverable carries the time of the tick, because there is no receive call. The arbiter's sink copies each run into a `Batch` and pushes it.

Why the tick waits for empty sockets: the gap timeout runs on the reader's clock, and the reader can fall behind the network (it waits while the queue is full, or a turn stops at its cap). A tick then could declare a gap whose missing packet already sits, unread, in a socket (either line's); the book would turn stale for a packet that arrived. With the condition, a gap is timed out only after everything that has arrived was read. Under a load that never lets both sockets empty, no gap is timed out at all, and gaps are declared by pending overflow only (R7). (Added Dec 1, 2026: the rule was "after each turn, tick", and `test_receiver` T2.53 showed the stale case: a held book thread, packet 4 behind 100 heartbeats on line B, gap 4-4 declared, packet 4 counted `late`.)

`Batch`: kind (run, gap, end), first sequence number, count, receive time of the packet that made the run deliverable, byte length, and a fixed array of 1,472 bytes. No allocation per packet.

### 12.3 Book thread

Pops batches. For a run, walks the blocks, gives each message to the consumer (section 12.5), then sends exactly one reply (section 13). For a gap, sets the sticky flag and counts the messages. For the end, sends a final reply with the end flag and stops.

### 12.4 Starting and stopping

- Threads are `std::jthread` with a `std::stop_token`. No signal handler is installed, because `request_stop()` may not be called from one (it is not async-signal-safe). `apps/irr_recv.cpp` blocks SIGINT and SIGTERM before any thread starts; one small thread there waits for them with [sigtimedwait](https://man7.org/linux/man-pages/man2/sigtimedwait.2.html) in steps of 100 ms and then calls `request_stop()` on the source whose token `run_receiver` was given.
- After the arbiter has ended, the reader receives once what is still in both sockets, at most 4,096 datagrams a line, for the counters only: one line can reach the end while the other still holds datagrams sent before it.
- The reader leaves its loop in three cases: the arbiter has ended (after the end batch is pushed), a stop was requested, or a socket failed for good. In all three it then closes the queue; the book thread drains and exits; counters are printed by the main thread after both have joined.
- No detached threads. No thread is started before its sockets are ready. The program exits within 1 second of SIGINT.

### 12.5 Consumers

```cpp
struct Consumer {
  virtual ~Consumer() = default;
  virtual void on_message(std::uint64_t seq, std::span<const std::byte> msg) = 0;
  virtual std::uint64_t reply_hash() const = 0;     // F in M2, H from M3
  virtual std::uint64_t reply_live() const = 0;     // 0 in M2
  virtual std::uint64_t rejects() const = 0;
};
```

`CountingConsumer` (M2, in `receiver.cpp`) keeps F and the message count. `BookConsumer` (M3, in `apps/irr_recv.cpp`) only forwards each message to `Book::apply` and, if asked, writes H to the hash log.

### 12.6 Counters printed at the end

Per line: datagrams, bytes, each decode failure, oversize, kernel drops. Arbiter: every counter named in section 10. Queue: full waits, high water. Consumer: messages, rejects, hash. Replies: sent, send errors. The core returns them in `ReceiverReport`, with the declared gaps as ranges, the next sequence number, whether the session ended, and the size of each socket buffer; `apps/irr_recv.cpp` prints them as one JSON object on standard output (`missing_ranges` is a list of `[first, last]`). The kernel attaches its drop count only to datagrams that follow a drop, so drops after the last datagram of a line are not seen.

### 12.7 Errors

| Error | Action |
|---|---|
| cannot join, bind or set a required option | print which call and `errno`, exit 1 before any thread starts |
| `recvmsg` fails with `EINTR` | retry |
| `sendto` fails | count, go on; a lost reply must not stop the book |
| reply would block | count as a send error; never block the book thread on a reply |

## 13. Reply datagram

One per delivered run, 40 bytes, sent from the book thread after the last message of the run is applied. A packet that delivers nothing new gets no reply.

| Offset | Width | Field |
|---|---|---|
| 0 | 4 | magic `IRR1` |
| 4 | 1 | version, 1 |
| 5 | 1 | flags: bit 0 a gap has been declared in this session; bit 1 end of session; bit 2 at least one reject; bit 3 bare-echo program; other bits 0 |
| 6 | 2 | messages in this run |
| 8 | 8 | sequence number of the last message applied |
| 16 | 8 | hash: F in M2, H from M3, 0 in echo mode |
| 24 | 8 | live orders (0 in M2 and in echo mode) |
| 32 | 8 | nanoseconds inside the program: from the return of the receive call for the packet that made this run deliverable, to just before the send call; if a tick made the run deliverable, from that tick |

After the end of session one last reply is sent with flag bit 1, message count 0 and last sequence `next` - 1. The sender does not give it to the tracker; it ends the run. If it has not come 1 second after the last end-of-session packet, the sender stops anyway and counts `end_reply_missing`.

Once flag bit 0 is set the book may be stale. From then on the hash in a reply is recorded but not compared (14.6). Unknown flag bits are ignored by the decoder.

The bare-echo program answers a data packet with flag bit 3, the packet's message count, the packet's last sequence number, hash 0, live 0 and its own inside time. It answers the first end-of-session packet with flag bits 1 and 3 and exits.

Vector: flags 0, 2 messages, last sequence 20, H after G1 message 20, 1 live order, 12,345 ns inside:

```text
49 52 52 31 01 00 00 02 00 00 00 00 00 00 00 14 c8 97 f4 b6 6e 70 00 e3 00 00 00 00 00 00 00 01 00 00 00 00 00 00 30 39
```

Replies leave in sequence order. So a reply for sequence s also proves that no reply for an earlier packet will come later.

## 14. Replay file and replay core in C

C11, no allocation, no operating-system calls, no globals. The same files are compiled for Linux (the software sender) and for the board.

### 14.1 Replay stream format

Written by `tools/make_replay.py`, which groups messages into packets and copies the expected H from the Java hash log. It may be a file or a pipe.

File header, 32 bytes: magic `IRRPLAY1` (8), session (10), zero (6), first sequence number (8).

Record header, 32 bytes, then the body:

| Offset | Width | Field |
|---|---|---|
| 0 | 8 | exchange timestamp of the first message in the packet, ns since midnight |
| 8 | 8 | first sequence number |
| 16 | 8 | expected H after the last message of the packet (valid only with flag bit 1) |
| 24 | 2 | message count; 65535 with an empty body means end of session |
| 26 | 2 | body length |
| 28 | 2 | flags: bit 0 warm-up (send as soon as possible, do not time); bit 1 expected H is valid |
| 30 | 2 | zero |
| 32 | body length | message blocks |

Grouping rule (the tool's `--window-ns` and `--max-payload`): start a packet at message j; add message k while ts(k) - ts(j) <= window, ts(k) >= ts(j), and 20 + all blocks <= max payload. A packet never mixes warm-up and timed messages. Defaults: window 500,000 ns (500 µs) for latency runs, 1,000,000 ns for whole-day correctness runs, payload 1,400. `--warmup-until HH:MM:SS` sets flag bit 0 on every packet that starts before that time; `--until HH:MM:SS` stops before the first message at or after it. An end record always closes the stream. The values used are printed into every result.

This models a sender that holds each packet open for the window after its first message and then sends it; the constant delay drops out of the schedule. Packets that are not cut by the payload limit are therefore more than one window apart, so that one reply can be timed before the next arrives (16.2). The packets are ours; say "messages grouped into 500 µs windows", not "recorded packets".

For G1 with window 2 ns and payload 1,400 the groups are (first sequence, messages, payload bytes): (1,1,34) (2,1,61) (3,3,138) (6,3,129) (9,3,128) (12,3,111) (15,3,116) (18,3,100) (21,1,41) (22,1,34). With window 1,000 ns: (1,2,75) (3,19,643) (22,1,34).

Subsets: keep every message whose locate is in the set plus every message with locate 0, from the start of the day, and renumber from 1. `--locate-mod M` keeps the locates with (locate mod M) = (1 mod M); `--locates LIST` keeps the listed ones. The expected H must then come from running the Java book on that subset, not on the whole day: `--subset-only` writes the subset as BinaryFILE records to standard output, the Java book reads that and writes a hash log, and a second run of the tool takes that log (`--hashlog FILE`) and writes the stream. Start at the beginning so that the book starts empty.

### 14.2 Interface

```c
/* replay/irr_replay.h */
uint64_t irr_mix64(uint64_t x);

typedef struct { uint64_t ts_ns, first_seq, expected_hash; uint16_t msg_count, body_len, flags;
                 const uint8_t *body; } irr_record;
int    irr_record_decode(const uint8_t *buf, size_t len, irr_record *out);
       /* > 0: bytes used; 0: need more bytes; < 0: malformed */
size_t irr_packet_build(uint8_t *out, size_t cap, const uint8_t session[10], const irr_record *r);
       /* bytes written; 0 if it does not fit */
size_t irr_heartbeat_build(uint8_t *out, size_t cap, const uint8_t session[10], uint64_t next_seq);

typedef struct { uint64_t seed; uint32_t drop_ppm[2], dup_ppm[2], delay_ppm[2];
                 uint32_t max_delay; uint32_t disjoint; } irr_fault_cfg;
typedef struct { uint8_t drop, dup, delay; } irr_fault;      /* delay in packets, 0 = none */
irr_fault irr_fault_decide(const irr_fault_cfg *cfg, uint32_t line, uint64_t packet_index);
uint32_t irr_fault_plan(const irr_fault_cfg *cfg, uint32_t line, uint64_t i, uint64_t *out, uint32_t cap);
         /* packet indices to send on this line when packet i is handled, in order; a copy appears twice */
uint32_t irr_fault_flush(const irr_fault_cfg *cfg, uint32_t line, uint64_t n, uint64_t *out, uint32_t cap);
         /* the same for what is still held after packets 0 to n-1; both return how many were written */

typedef struct { uint64_t prev_ts, acc_ns, cap_ns; uint32_t num, den, started, backwards; } irr_schedule;
void     irr_schedule_init(irr_schedule *s, uint32_t num, uint32_t den, uint64_t cap_ns);
uint64_t irr_schedule_due(irr_schedule *s, uint64_t ts_ns);  /* ns after the first packet */

typedef struct { uint8_t flags; uint16_t count; uint64_t last_seq, hash, live, inside_ns; } irr_reply;
int irr_reply_decode(const uint8_t *buf, size_t len, irr_reply *out);  /* 0 ok, < 0 malformed */

typedef struct { uint64_t last_seq, expected_hash, sent_at; uint16_t payload_len;
                 uint8_t hash_valid, timed; } irr_sent;         /* sent_at in the caller's unit */
typedef struct { irr_sent *ring; uint32_t cap, head, count;     /* storage belongs to the caller */
                 uint64_t sent, matched, hash_ok, hash_bad, hash_skipped, no_reply, unknown_reply; } irr_tracker;
void irr_tracker_init(irr_tracker *t, irr_sent *ring, uint32_t cap);
void irr_tracker_sent(irr_tracker *t, const irr_sent *s);
int  irr_tracker_reply(irr_tracker *t, const irr_reply *r, irr_sent *out);
     /* 1: matched, *out is the entry, T = now - out->sent_at is the caller's; 0: unknown */

typedef struct { uint32_t bins[4096]; uint64_t n, overflow, max; } irr_hist;
void irr_hist_add(irr_hist *h, uint64_t us);
int  irr_hist_percentile(const irr_hist *h, uint32_t p10000, uint32_t *us);
     /* 1: *us is the bin; 0: the rank falls in the overflow; < 0: the histogram is empty */
```

The caller passes the ring, so the board can use 128 entries, Linux 1,024 and the test 4.

Limits and errors:

- `irr_record_decode` returns < 0 as soon as the 32 header bytes are there, even if the body is not: count 0, body length over 1,380, or count 65,535 with a body. The zero field and unknown flag bits are ignored. It does not walk the blocks.
- `max_delay` is 0 to 255 (the result field has 8 bits). With 0 nothing is delayed, whatever the rate, so no division by zero can happen. The programs refuse a larger value.
- The caller of `irr_fault_plan` and `irr_fault_flush` gives room for 2 × (max_delay + 1) indices and keeps the bytes of the last max_delay packets.
- `num` and `den` are at least 1. The programs refuse 0 before `irr_schedule_init` is called.
- The 32-byte file header of 14.1 is read by the program around the core (`apps/irr_send.c`, `tools/feed_board.py`), which takes the session and the first sequence number from it.

### 14.3 Packets

`irr_packet_build` writes session, first sequence, count and body: exactly the packet of section 9. Checks: cap large enough, body length within 1,380, count between 1 and 65,534 for data. A record with count 65,535 and an empty body builds the 20-byte end-of-session packet. `irr_heartbeat_build` writes the 20-byte heartbeat.

### 14.4 Seeded faults

Stateless, so the sender, the board and the prediction tool agree packet by packet. Packet index i counts data packets from 0. Heartbeats and end-of-session packets are never dropped, copied or delayed.

- r(seed, line, kind, i) = mix64(mix64(mix64(seed) xor (line × 256 + kind)) xor i). Kinds: 1 drop, 2 copy, 3 delay.
- threshold(ppm) = floor(ppm × 2^32 / 1,000,000), for ppm up to 999,999.
- The event happens when (r >> 32) < threshold.
- Delay distance d = 1 + (low 32 bits of r) mod max_delay; if max_delay is 0 there is no delay.
- Disjoint mode: line B never drops a packet that line A drops. (Its drop draw is ignored when A's draw for the same i says drop.)
- A dropped packet is neither copied nor delayed. A copied packet is sent twice in a row. A packet that is both copied and delayed is held, and both copies go out when it is released. A delayed packet with distance d is held and sent right after packet i + d has been handled on that line; several released at once leave in their original order; everything still held is sent before the end-of-session packets.
- `irr_fault_plan` says this as a list: for packet i on one line, first i itself (unless it is dropped or delayed; twice if copied), then the packets that i releases, oldest first. It keeps no state, because every decision can be computed again.

Vectors, seed 42 (computed by scratch programs in C and in Python, identical):

| ppm | threshold |
|---|---|
| 0 | 0 |
| 1,000 | 4294967 |
| 10,000 | 42949672 |
| 50,000 | 214748364 |
| 100,000 | 429496729 |
| 999,999 | 4294963001 |

| line | kind | r at i = 0 | i = 1 | i = 2 |
|---|---|---|---|---|
| A | 1 drop | `93be8420bb55b94c` | `56f806fa1c91f122` | `f4269628263f4c12` |
| A | 2 copy | `0684a9e565657c2e` | `cb3f606839ee90d6` | `24238d209b85ec32` |
| A | 3 delay | `2ce02c4ee4d2ea09` | `5d396f908f79bb0b` | `eaa5c89fd05ab3ee` |
| B | 1 drop | `a66db9f524849d5a` | `79b817f95be2b6b5` | `2550534af116e4e6` |
| B | 2 copy | `545c1706c98626b7` | `f01e0793b85af1a5` | `738a2daacc39e92d` |
| B | 3 delay | `b1af92bb5f2db708` | `4953a98e8b7c9e00` | `d4bff9fea9bc48fa` |

Each row below is one setting alone, with the other two rates 0.

| Setting, packets 0 to 199 | Line A | Line B |
|---|---|---|
| drop, 50,000 ppm | 8 31 52 54 68 81 127 131 157 171 189 | 31 34 55 130 144 155 165 171 195 |
| copy, 20,000 ppm | 52 61 85 166 | 12 50 61 75 96 |
| delay, 20,000 ppm, max_delay 4 | 45(+2) 117(+3) 136(+2) 185(+4) 192(+1) | 19(+1) 28(+1) 93(+1) 122(+2) 171(+2) 181(+3) 195(+3) |

All three at once (drop 50,000, copy 20,000, delay 20,000 ppm, max_delay 4, independent, seed 42), from `irr_fault_plan` unless it says otherwise:

| Line, packet | Sent, in order | Why |
|---|---|---|
| A 45 | nothing | delayed by 2, held |
| A 47 | 47, 45 | 45 is released after 47 |
| A 52 | nothing | dropped, so its copy draw does not count |
| A 61 | 61, 61 | copied |
| A 189 | 185 | 189 is dropped but still releases 185 |
| A 193 | 193, 192 | |
| A 6067 | 6067, 6064, 6064 | 6064 is copied and delayed by 3 |
| B 124 | 124, 122 | |
| B 173 | 173 | 171 is dropped |
| B 173 in disjoint mode | 173, 171 | A drops 171, so B does not, and its delay of 2 counts |
| A, flush with n = 186 | 185 | |

Packets 0 to 9,999 and the flush with n = 10,000: 9,676 sends on line A, 9,718 on line B. FNV-1a over the indices in sending order, each as 8 big-endian bytes: `c38d5bb0d9ab0322` for A, `b7fd6951cc5b153d` for B. (Computed in C and in Python, identical.)

Dropped on both lines at 50,000 ppm, packets 0 to 9,999: 31 171 285 716 1787 1799 2531 3415 3920 4599 5421 5876 7021 7235 7891 9634 9872. Counts there: A 496, B 493, both 17. In disjoint mode line B does not drop those 17 (nor any other packet A drops).

Prediction: in independent mode, with a gap timeout much longer than any delay, the messages the receiver reports missing must be exactly the messages of the packets dropped on **both** lines. In disjoint mode it must report none. Both can be computed from the seed without running the receiver.

Compare sets of sequence numbers, not numbers of events: packets lost side by side make one `on_gap`. It does happen. At 50,000 ppm and seed 42, packets 98,223 and 98,224 are both lost on both lines; with seed 43, packets 37,350 and 37,351. (Found with a Python script over packets 0 to 99,999.)

### 14.5 Schedule

State: accumulated nanoseconds acc = 0, previous timestamp unset. For each data packet with timestamp ts, in order: if a previous timestamp exists, gap = max(0, ts - prev); if cap_ns > 0, gap = min(gap, cap_ns); acc += gap. Count `backwards` when ts < prev. prev = max(prev, ts). Due time = floor(acc × den / num). Speed is num/den: 2/1 is twice as fast.

Vector, ts = T, T, T + 750, T + 250,750, T + 250,700, T + 5,250,750 ns:

| Setting | Due times (ns) | backwards |
|---|---|---|
| speed 1, no cap | 0, 0, 750, 250750, 250750, 5250750 | 1 |
| speed 2, no cap | 0, 0, 375, 125375, 125375, 2625375 | 1 |
| speed 10, no cap | 0, 0, 75, 25075, 25075, 525075 | 1 |
| speed 1/2, no cap | 0, 0, 1500, 501500, 501500, 10501500 | 1 |
| speed 1, cap 1,000,000 | 0, 0, 750, 250750, 250750, 1250750 | 1 |

### 14.6 Tracker and histogram

Tracker: a ring of sent packets (last sequence, expected H, expected-valid flag, send time, payload length). Capacity 1,024 on Linux, 128 on the board.

- On a reply for sequence s: find the entry with last sequence s. Found: count `matched`, and the entry leaves the ring (a second reply for s is `unknown_reply`); then compare hashes if the record's expected H is valid **and** the reply's gap flag (bit 0) is clear, otherwise count `hash_skipped`. Entries older than s that were never matched become `no_reply`. Not found: `unknown_reply`.
- T = receive time - send time. It goes into a histogram only if the packet was timed (no warm-up flag) and no fault was applied to it on any line; a packet with a fault is still matched and checked.
- When the ring is full, the oldest unmatched entry becomes `no_reply`.
- Counters: sent, matched, hash_ok, hash_bad, hash_skipped, no_reply, unknown_reply; the board adds unstamped. matched = hash_ok + hash_bad + hash_skipped.

Histogram: linear, 1 µs bins, 4,096 bins, plus an overflow count and the maximum. Percentile by nearest rank: k = ceil(N × p), the answer is the bin of the k-th smallest value. Use integers: k = (N × p10000 + 9999) div 10000, and at least 1. If k falls in the overflow, report "over 4095".

Vectors: values 1, 2, 2, 3, 10 give p50 = 2, p90 = 10, p99 = 10. Values 1 to 1000 give p50 = 500, p90 = 900, p99 = 990, p99.9 = 999, p100 = 1000.

### 14.7 Pacing modes of the sender

| Mode | Rule | Use |
|---|---|---|
| `window:W` | at most W packets sent and not yet answered (or passed over); a reply for a later packet moves the window past packets that were lost on both lines; if the window is full and no reply has come for 200 ms, count `reply_timeout`, treat the oldest packet as passed over and go on | correctness runs. Closed loop: the sender waits for the receiver, so it must never be used for latency |
| `recorded:NUM/DEN:CAP_US` | send at the due time of 14.5 whether or not replies come | latency runs. Open loop |
| `fixed:PPS` | constant rate | load tests |

Warm-up records (flag bit 0) are always sent in window mode with W = 64, on Linux and on the board, and never timed. In every mode the sender sends a heartbeat on each enabled line after 100 ms without a packet on that line, and at the end three end-of-session packets on each line, 10 ms apart.

The pacing loop, the heartbeats and the timing of the end packets are program logic and not part of the replay core: they live in `irr_send` on Linux and in `tx_task` in the board design. What goes out on which line comes from `irr_fault_plan` in both.

### 14.8 Vectors

| Vector | Bytes (hex) |
|---|---|
| file header, session `IRRTEST001`, first sequence 1, 32 bytes | `49 52 52 50 4c 41 59 31 49 52 52 54 45 53 54 30 30 31 00 00 00 00 00 00 00 00 00 00 00 00 00 01` |
| record for G1 messages 19 and 20, flags 2 (expected H valid), 74 bytes | `00 00 1f 1a ce d9 f0 11 00 00 00 00 00 00 00 13 c8 97 f4 b6 6e 70 00 e3 00 02 00 2a 00 02 00 00 00 13 44 ff fe 00 01 1f 1a ce d9 f0 11 80 00 00 00 00 00 00 01 00 13 44 00 07 00 00 1f 1a ce d9 f0 12 00 00 00 00 00 00 03 eb` |
| end record, next sequence 23, 32 bytes | `00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 17 00 00 00 00 00 00 00 00 ff ff 00 00 00 00 00 00` |

`irr_packet_build` on the middle record with session `IRRTEST001` gives the 62-byte data vector of 9.4; on the end record it gives the end-of-session vector.

## 15. Programs and exit codes

Thin programs. They parse arguments, open files and sockets, and call the core. The only format code in them is the BinaryFILE reading of section 3 and the stream header of 14.1. No other rule of sections 4 to 14 is coded in them, with two exceptions: the pacing loop of 14.7 in `irr_send`, and the reply bytes of section 13 in `irr_echo`.

| Program | Source | Purpose | From |
|---|---|---|---|
| `irr_count` | `apps/irr_count.cpp` | read records from standard input, parse each, print `end=...`, `messages=N`, one `type A length 36 count N` line per type and length seen, in byte order (the length is the one in the file, not one from a table), and a `status ...` line; `--limit N`. `tools/count_types.py` prints the same lines except `status`, which `diff` skips, and also takes `--limit N`; with `--stream-hash` it also prints F of the messages read (from M2) | M1 |
| `irr_book` | `apps/irr_book.cpp` | read records, apply, print section 7.7; `--hashlog FILE --limit N --checkpoint N --check-every N` | M3 |
| `irr_recv` | `apps/irr_recv.cpp` | the receiver; `--if ADDR --group-a --group-b --port --reply ADDR:PORT --start-seq --gap-timeout-ms --queue --threads N --consumer NAME --hashlog FILE --spin-us N --cpu-reader N --cpu-book N` (threads 1 or 2; consumer `count` or `book`) | M2 |
| `irr_send` | `apps/irr_send.c` | software sender around the replay core; `--input FILE --if ADDR --pace MODE --seed --drop-a --drop-b --dup-a --dup-b --delay-a --delay-b --max-delay --disjoint --out results.json` (`--input -` reads standard input); returns 5 if any reply carried the gap flag | M2 |
| `irr_echo` | `apps/irr_echo.cpp` | bare echo baseline: same two sockets, answers each data packet on line A with a 40-byte reply, no arbiter, no queue, no book; ends at the end of session; needed only for timing runs | M3, optional |
| `irr.Main` | `java/src/irr/Main.java` | the Java book | M3 |

Defaults of `irr_recv`: the addresses and ports of section 1, queue and gap timeout of section 1, `--threads 2`, `--consumer count`; `--hashlog` needs `--consumer book`. The status line of `irr_count` is `status ok=N empty=N unknown_type=N bad_length=N bad_field=N`; a type byte from 0x21 to 0x7e prints as itself, any other as `0x` and two hex digits, in both `irr_count` and `count_types.py`. `irr_count` returns 2 if a message is `Empty`, `BadLength` or `BadField`; an unknown type alone returns 0. A read error prints `end=error` and returns 1. A broken invariant under `--check-every` prints the message number on standard error and returns 1.

`--spin-us N` busy-waits N microseconds before the reply. It exists only to test the measuring rig (section 16.8).

Numbers `N` of `irr_count`, `irr_book` and `irr.Main` are one or more ASCII digits and at most 9223372036854775807 (2^63 - 1, the largest a Java `long` holds). `--checkpoint` and `--check-every` are at least 1; without `--check-every` the invariants are never checked. Anything else is wrong usage. (Added Dec 1, 2026: this file named neither a range nor a meaning for 0, and the two books had read it differently.)

| Exit code | Meaning |
|---|---|
| 0 | finished; no rejects, no gaps |
| 1 | wrong usage, or an I/O or socket error |
| 2 | finished with at least one reject |
| 3 | bytes after the end marker |
| 4 | input ends inside a record |
| 5 | finished with at least one gap |
| 6 | a compared reply carried a wrong hash (`irr_send`, board host script) |
| 7 | `irr_recv` was stopped by SIGINT or SIGTERM before the end of the session |

If several apply, the program returns the first of 3, 4, 6, 5, 2, 7.

Helper scripts: `tools/fetch_data.py`, `tools/count_types.py`, `tools/tape_volume.py`, `tools/make_replay.py`, `tools/predict_faults.py`, `tools/synth_flow.py`, `tools/first_diff.py`, `tools/loc.py`, `tools/plot_latency.py`, `tools/feed_board.py`, `scripts/e2e_netns.sh`, `scripts/env_report.sh`, `scripts/java_build.sh`, `scripts/java_test.sh`, `scripts/linux.sh` (the Linux image), `scripts/check_all.sh` (every preset and test), `scripts/planted.sh`, `scripts/referee_controls.sh`, `tools/mutants.py`, `scripts/fuzz.sh`, `scripts/whole_day.sh`, `scripts/whole_day_net.sh`. `tools/feed_board.py` and `tools/plot_latency.py` belong to section 16 and are not built. A second implementation of a rule of this file (such as `predict_faults.py` or the order tracking in `synth_flow.py`) is a test oracle: it is written from this file, without reading the code it checks.

## 16. Board: W5500-EVB-Pico (designed, not built)

Status: designed, not built. Nothing in this section exists as code or firmware, no board has been ordered, and no number here was measured by this project. It may start only after stop line 3.

### 16.1 What the parts can do, from the makers' documents

| Fact | Value | Source |
|---|---|---|
| Microcontroller | RP2040, two Cortex-M0+ cores, 264 kB SRAM, 2 MB flash on the board | [WIZnet board page](https://docs.wiznet.io/Product/Chip/Ethernet/W5500/w5500-evb-pico), [RP2040 datasheet](https://datasheets.raspberrypi.com/rp2040/rp2040-datasheet.pdf) |
| Ethernet | W5500: 10/100, hardwired UDP/IP/ARP/IGMP, 8 sockets, 32 KB buffer (16 KB transmit, 16 KB receive) | board page; [W5500 datasheet 1.1.0](https://docs.wiznet.io/img/products/w5500/W5500_ds_v110e.pdf) |
| Wiring | MISO 16, CSn 17, SCLK 18, MOSI 19, RSTn 20, INTn 21 | board page |
| SPI clock | 80 MHz theoretical, 33.3 MHz is the guaranteed speed | W5500 datasheet, SPI timing, note 5 |
| Hardware time stamps in the W5500 | none named anywhere in the datasheet | searched for "1588", "PTP", "timestamp": no hit |
| `SEND` complete | `SEND_OK` interrupt "is issued when SEND command is completed"; no relation to the last bit on the wire is stated | datasheet, Sn_IR |
| Receive event | `RECV` "is issued whenever data is received from a peer"; INTn goes low and stays low until the cause is cleared | datasheet, IR, Sn_IR, INTLEVEL |
| Destination MAC | `SEND` runs ARP first; `SEND_MAC` (0x21) uses Sn_DHAR and no ARP | datasheet, Sn_CR |
| Multicast | Sn_MR bit 7 in UDP mode; Sn_DIPR and Sn_DPORT set before `OPEN` | datasheet, Sn_MR |
| Received UDP data | 8 bytes of packet information, then the data | [WIZnet UDP note](https://docs.wiznet.io/Product/Chip/Ethernet/W5500/Application/udp) |
| 16-bit size registers | may change while being read; read until two reads agree | datasheet, Sn_TX_FSR, Sn_RX_RSR |
| Auto-MDIX | the W5500 does not support it; the other end must, or use a crossover cable | datasheet 5.5.6 |
| System timer | one 64-bit counter, one tick per microsecond, four alarms that match the lower 32 bits and raise an interrupt | RP2040 datasheet 4.6 |
| Finer counters | SysTick 24 bits per core, 8 PWM counters of 16 bits, 8 PIO state machines, all up to system clock | RP2040 datasheet 4.6.1.1 |
| USB | full speed device, 12 Mbit/s | RP2040 datasheet, USB |

### 16.2 What follows from that

- **Resolution is 1 µs** with the system timer. A time stamp can be late by however long interrupts are masked.
- FreeRTOS on this chip masks **all** interrupts in critical sections (`cpsid i`, [port source V11.3.3](https://raw.githubusercontent.com/FreeRTOS/FreeRTOS-Kernel/V11.3.3/portable/ThirdParty/GCC/RP2040/include/portmacro.h)). The Cortex-M0+ has no BASEPRI register.
- WIZnet's example port wraps **every** SPI transfer in a pico-sdk critical section ([source](https://raw.githubusercontent.com/WIZnet-ioNIC/WIZnet-PICO-FREERTOS-C/main/port/ioLibrary_Driver/src/wizchip_spi.c)), which disables interrupts on the core ([header](https://raw.githubusercontent.com/raspberrypi/pico-sdk/2.3.1/src/common/pico_sync/include/pico/critical_section.h)). At 10 MHz a 103-byte transfer masks interrupts for 82 µs. **Replace those callbacks with a FreeRTOS mutex before measuring anything.**
- The same vendor's bare-metal port sets the SPI clock to 10 MHz by default ([header](https://raw.githubusercontent.com/WIZnet-ioNIC/WIZnet-PICO-C/main/port/ioLibrary_Driver/inc/wizchip_spi.h)). Set it to 33 MHz or less and print the real value (the divider is coarse: from a 125 MHz peripheral clock the next step below 33.3 is 31.25 MHz).
- The library's `sendto()` polls the chip over SPI until `SEND_OK`. Do not use it in the timed path. Write the buffer early; at the due time issue only the command.
- INTn is a level. A second reply that arrives before the first is cleared has no edge of its own. It can be checked but not timed. Count it `unstamped` and print the share.
- `SEND_OK` must be masked for INTn, or its edges mix with the receive edges. Only the reply socket's bit in SIMR and its RECV bit in Sn_IMR are enabled. Leave Sn_IMR of the two sending sockets at its reset value `ff`: the datasheet says a bit of Sn_IR is set only when the same bit of Sn_IMR is 1, and you need to read `SEND_OK` there. Their bits in SIMR stay 0, so the pin does not move.
- `SEND` transmits everything between Sn_TX_RD and Sn_TX_WR (datasheet, Sn_TX_RD), and the command register clears before the send is finished. So at most one packet is loaded per socket, and the next one is loaded only after `SEND_OK` of the last has been read and cleared. In recorded mode that is always long past; for copies, released packets and warm-up it costs time.
- SPI bandwidth limits the packet rate. Estimate for one small packet plus its reply: about 175 bytes over SPI, 42 µs at 33.3 MHz before any software. Measure the real ceiling, `[X]` packets per second, and stay under half of it in latency runs.
- WIZnet's FreeRTOS examples cover DHCP and DNS, MQTT and TLS only ([list](https://github.com/WIZnet-ioNIC/WIZnet-PICO-FREERTOS-C)). The UDP and multicast examples are in the bare-metal repository ([list](https://github.com/WIZnet-ioNIC/WIZnet-PICO-C)). Reference only: nothing from them goes into `board/src/`.
- WIZnet's own table gives about 3.5 Mbit/s for a TCP loopback on a 72 MHz Cortex-M3 at 36 MHz SPI ([page](https://docs.wiznet.io/Product/Chip/Ethernet/W5500/Application/spi-performance)). Do not expect line rate.

### 16.3 Layout

```text
Mac --USB (records in, text out)--> RP2040 --SPI--> W5500 --one Ethernet cable--> Linux laptop
                                                                                 irr_recv or irr_echo
```

The Mac feeds the board so that feeding does not load the machine under test. The board and the laptop are joined by one cable and nothing else.

W5500 address `10.77.0.2`, mask 255.255.255.0, source MAC a locally administered one (first byte `02`). It answers ARP by itself. Sockets: 0 line A (multicast `239.192.77.1`, MAC `01:00:5e:40:4d:01`), 1 line B (`239.192.77.2`, MAC `01:00:5e:40:4d:02`), 2 replies (UDP, port 30778). Transmit buffers 4 KB, 4 KB, 2 KB; receive buffers 1 KB, 1 KB, 8 KB; sockets 3 to 7 set to 0 KB first, because each side has 16 KB in total and every socket starts with 2 KB. (The MAC is `01:00:5e` plus the low 23 bits of the group address, [RFC 1112](https://www.rfc-editor.org/rfc/rfc1112.html) section 6.4.) `CHECK:` with `tcpdump` that `SEND_MAC` puts that MAC on the wire. Plain UDP mode may be enough for sending; multicast mode is needed to receive a group.

### 16.4 Tasks (FreeRTOS, static allocation, one core)

| Task | Priority | Waits on | Does |
|---|---|---|---|
| `rx_task` | 4 | notification from the INTn interrupt | reads the reply, clears the cause, matches it in the tracker, adds T and T net of wire to their histograms |
| `tx_task` | 3 | notification from the alarm interrupt | takes the next record, decides faults, loads line A and B buffers early, spins for the last 50 µs, issues `SEND_MAC` on A and then on B, takes the send stamp after A |
| `usb_task` | 1 | USB data | assembles records into a 96 KB ring; blocks when full, so USB flow control holds the Mac back |
| `stats_task` | 1 | one second | prints counters; feeds the hardware watchdog (period 4 s) only if every task has checked in since the last second |

Every wait has a timeout of 250 ms after which the task checks in and waits again; without it an idle board would reset itself.

Interrupts: the INTn falling edge stores the timer's low word in a small ring and notifies `rx_task`; the alarm notifies `tx_task`. Interrupt handlers do nothing else. SPI is guarded by one mutex with priority inheritance. `rx_task` outranks `tx_task` so that a reply is read before the next send is prepared; the cost is a later send, which is measured.

Static allocation only (`configSUPPORT_DYNAMIC_ALLOCATION 0`). Stack high-water marks are printed at the end of each run.

### 16.5 USB framing

Host to board: frames of type (1 byte), zero (1), length (2, big-endian), payload.

| Type | Payload |
|---|---|
| `C` | 72 bytes of configuration, table below |
| `R` | one replay record (section 14.1), at most 1,412 bytes |
| `G` | empty: the feed has filled the ring; start |
| `S` | empty: stop, flush, print results |

| Offset in `C` | Width | Field |
|---|---|---|
| 0 | 8 | seed |
| 8, 12 | 4, 4 | drop ppm, A and B |
| 16, 20 | 4, 4 | copy ppm, A and B |
| 24, 28 | 4, 4 | delay ppm, A and B |
| 32 | 4 | max_delay |
| 36 | 4 | disjoint, 0 or 1 |
| 40, 44 | 4, 4 | speed num, den |
| 48 | 8 | gap cap in ns, 0 for none |
| 56 | 1 | lines: bit 0 A, bit 1 B |
| 57 | 3 | zero |
| 60 | 10 | session |
| 70 | 2 | zero |

A frame with an unknown type, a wrong length for its type, a `C` that 14.2 would refuse, or an `R` before `C`: the board prints `error=...`, drops everything up to the next `C` and sends nothing.

Board to host: lines of text, `key=value` pairs, one JSON object at the end. Histograms are printed as `bin count` pairs.

### 16.6 What the number T is

T = (timer value stored by the INTn interrupt for the reply) - (timer value taken right after the `SEND_MAC` command byte has left over SPI).

| T contains | Size |
|---|---|
| W5500 turning the command into a frame | unknown, constant or not: measured only through the baseline |
| data frame on the cable at 100 Mbit/s | (payload + 54 bytes) × 80 ns: 8.96 µs for one 36-byte Add, 15.36 µs for a 138-byte payload, 116.32 µs for 1,400 |
| laptop: network card, interrupt moderation, kernel, wake-up, the program, kernel, network card | the subject of the measurement |
| reply frame, 40-byte payload | 7.52 µs |
| W5500 storing the reply and raising INTn | unknown |
| RP2040 interrupt latency and any masked time | measured in 16.8 |

(54 = 8 preamble and start delimiter + 14 Ethernet + 20 IP + 8 UDP + 4 check sequence. A payload under 18 bytes is padded to a 64-byte frame.)

It means: how long this program on this laptop takes to answer through its kernel, at the recorded gaps, seen from outside.

It does not mean: time to update the book (that is expected to be a small part of T); wire-to-book; wire-to-wire; tick-to-trade; low latency; anything about an exchange's network; hardware-in-the-loop (the board tests a program, it does not simulate a plant).

Packets differ in size, so the board keeps a second histogram, **T net of wire**: T minus the computed time on the cable of that data frame and of the reply, in whole µs, rounded down: T - floor(((payload + 54) × 80 + 7,520) / 1,000). Both are reported. T is the number to quote; T net of wire is the one to compare between settings.

The reply also carries the time spent inside the program, so T net of wire splits into "inside" and "outside" for each configuration.

### 16.7 What each send records

- due time, send stamp, **send error** = send stamp - due time. Report its histogram next to T. A late sender hides receiver slowness, so a run with a large send error is not a latency run.
- ring-empty count: the feed could not keep up.
- per line: dropped on purpose, copied, delayed.
- replies: matched, hash_ok, hash_bad, hash_skipped, no_reply, unknown_reply, unstamped.

### 16.8 Proving the rig before using it

1. **Stamp error.** One jumper wire from a PWM output pin to a spare input pin. The PWM hardware makes edges at exact times; the same interrupt path stamps them. The histogram of (stamp - ideal) under full USB and SPI load is the stamp error, `[X]` µs p50, `[X]` µs p99.9, `[X]` µs max.
2. **Bare echo.** `irr_echo` on the laptop. Its T is the baseline.
3. **Known delays.** `--spin-us` 0, 50, 100, 200. The median of T must move by that amount, within the stamp error. If it does not, stop and find out why.
4. **Wrong hash.** Run `irr_echo` against records with valid expected H: every timed reply must be counted `hash_bad`. (Timed records only: before the first order of the day H is 0, and the echo's 0 is then the right answer.) A check that has never failed proves nothing.
5. **Same faults.** The board's first 100,000 drop decisions for seed 42 equal the host's.

### 16.9 Invariants

No packet is sent before its due time. The fault decisions do not depend on timing. A run whose ring-empty count is not zero is marked invalid for latency. The firmware never addresses a packet outside the two groups (the chip itself answers ARP and, in multicast mode, sends IGMP).

## 17. Board alternative: NUCLEO-F439ZI (designed, not built)

Status: designed, not built. An alternative to section 16 that adds an Ethernet driver: about 300 extra lines of C.

| Fact | Value | Source |
|---|---|---|
| Ethernet on the board | 10/100 PHY (U9) and RJ45 (CN14) over RMII; 50 MHz clock from the PHY; JP6 and JP7 must be on | [UM1974 Rev 11](https://www.st.com/resource/en/user_manual/um1974-stm32-nucleo144-boards-mb1137-stmicroelectronics.pdf), 7.11 |
| Debugger | ST-LINK/V2-1 on board | UM1974 |
| MAC | dedicated DMA, 2 KB FIFOs, "supports hardware PTP in accordance with IEEE 1588 2008"; HCLK above 25 MHz | [STM32F439 datasheet](https://www.st.com/resource/en/datasheet/stm32f439zi.pdf), 3.31 and the Ethernet timing tables |
| Stamp every received frame | bit TSSARFE, "Time stamp snapshot for all received frames enable" | [stm32f439xx.h](https://raw.githubusercontent.com/STMicroelectronics/cmsis-device-f4/master/Include/stm32f439xx.h) |
| Step of the time-stamp clock | 8-bit sub-second increment (STSSI) | same header |
| HAL trap | `HAL_ETH_PTP_GetTxTimestamp` reads descriptor words 0 and 1; the release code in the same file reads words 6 and 7, which is where RM0090 puts the stamp | [stm32f4xx_hal_eth.c](https://raw.githubusercontent.com/STMicroelectronics/stm32f4xx-hal-driver/master/Src/stm32f4xx_hal_eth.c) |
| Where the stamp is taken | at the start of the frame: "When a frame's SFD is output on the MII, a time stamp is captured"; on receive "when any frame's SFD is detected on the MII" | [RM0090 Rev 22](https://www.st.com/resource/en/reference_manual/rm0090-stm32f405415-stm32f407417-stm32f427437-and-stm32f429439-advanced-armbased-32bit-mcus-stmicroelectronics.pdf), 33.5.9 (transmit) and 33.5.3 (receive) |
| How precise it is | "the uncertainty on the time stamp latched value is 1 reference clock period" plus half a period for resolution; the manual's example increments the clock in 20 ns steps | RM0090, 33.5.9 |
| Descriptors | "enhanced descriptors must be used if time stamping is activated": 8 words, the stamp in words 6 and 7 | RM0090, 33.6.7 and 33.6.8 |
| Price and stock | `CHECK:` $38.50 and in stock in an earlier, unconfirmed note of Nov 30, 2026 | |
| Memory trap | the 64 KB of CCM RAM is "accessible only by the CPU through the D-bus", so the Ethernet DMA cannot reach it; keep descriptors and buffers out of it | RM0090, 2.3.1 |

With this board the stamps are taken by the MAC for each frame, so T loses the SPI, the interrupt latency and the masked time, and its step is tens of nanoseconds instead of 1 µs. Both stamps are taken at the start of a frame, so T contains the rest of the data frame after its start delimiter (payload + 46 bytes) and the 8 bytes of preamble and delimiter of the reply, but not the reply's body: **T net of wire is T - (payload + 54) × 80 ns here**, without the 7.52 µs of 16.6. The receiver side is unchanged and so is the meaning: send to reply, through this laptop's kernel.

Extra modules: PHY link-up over MDIO; receive and transmit descriptor rings; raw Ethernet, IPv4 and UDP header building with checksums; time-stamp enable and read-back. No lwIP. ST's example projects carry their own licence (SLA0044 in an earlier note, `CHECK:`): none of them is used. The HAL is BSD-3-Clause and is fine for clocks and pins.

Stop rule: if no hardware-stamped frame exists after the bring-up budget, the design falls back to section 16.

## 18. Fast book (designed, not built)

Status: designed, not built. It may start only after stop line 3. Paths: `core/include/irr/fast_book.hpp`, `core/src/fast_book.cpp`, about 300 lines.

- Same interface as `Book`. Orders in one pre-allocated pool, linked by index; references found through an open-addressing table with linear probing and backward-shift deletion (no tombstones); levels in a sorted array per (locate, side).
- Must pass every book test and produce the same hash log for the whole day.
- One change per commit, with `perf stat` before and after on one named Linux machine: cycles, instructions, L1d misses, LLC misses, dTLB misses, branch misses per message. If that machine's hardware counters do not work, this part is not built.
- "Low latency" is still not a word for it.

## 19. Limits and non-goals

- One recorded day of one venue. No live feed, no order entry, no trading, no strategy.
- No re-request server, no snapshot, no recovery after a declared gap.
- No real redundancy: one file, one cable, simulated loss.
- No speed claim before section 18, and then only for what was measured on one named machine.
- No claim about symbols, MPIDs or execution prices: the hashes do not cover them.
- Kernel sockets. The network part runs in Linux network namespaces: no physical network is involved, and no latency is claimed.
- Not a library for others: no API stability, no packaging.

## 20. Open questions and default decisions

| # | Question | Default |
|---|---|---|
| 1 | Does the file end with the empty record? | accept both; print which. Answer: no, `end=eof` |
| 2 | Do timestamps ever go backwards? | count; a negative gap is zero in the schedule. Answer: 0 in the whole day (`make_replay.py` prints `backwards`) |
| 3 | Unknown message type in the file? | count, continue, H unchanged; the expected count is 0. Answer: 0 |
| 4 | Zero-share add in real data? | rejected in both books; if one appears, stop and revisit 7.3 in both. Answer: none |
| 5 | Should H include queue position? | no; section 7.6 checks it with the exchange as referee |
| 6 | Sum or xor for H? | sum |
| 7 | Full queue: block or drop? | block the reader; the kernel buffer is where loss happens, and it is counted |
| 8 | When is a gap declared? | 50 ms, or more than 256 packets pending |
| 9 | Continue after a gap? | yes, with the sticky flag; no comparison with the Java book past the first gap |
| 10 | Window of the correctness runs | 64 packets |
| 11 | Grouping window | 500 µs for latency runs, 1 ms for whole-day correctness runs. If the echo run's p99 of T is above 125 µs, use four times it, rounded up to 100 µs, and write it down before any rig run |
| 12 | Which symbols for the board excerpt? | the locates with (locate mod m) = (1 mod m), plus locate 0; m is the smallest of 1, 2, 4, 8, ... for which a dry run against the bare echo has no ring-empty and a send error p99.9 of at most 100 µs. Decided on echo runs only, written down before any rig run |
| 13 | Recorded gaps or capped gaps on the board? | recorded, speed 1, no cap, from 09:30:00 to 09:40:00, extended in steps of 5 minutes until it holds 100,000 packets; everything before 09:30:00 is warm-up. If the send error is too large, cap nothing: use a larger m |
| 14 | `poll`, `epoll` or `recvmmsg`? | `poll` and `recvmsg`; two sockets do not need more |
| 15 | C++ standard library on Linux | libstdc++ |
| 16 | Multicast test network without two machines | two network namespaces and a veth pair; not the loopback interface |
| 17 | Docker on the Mac | one container started with `--privileged` that runs the same namespace script as CI; functional tests only. It works in Docker Desktop's virtual machine (checked Dec 1, 2026 with `scripts/linux.sh --privileged scripts/e2e_netns.sh --suite`) |
| 18 | One core or two on the RP2040? | one core; stamping on the second core is the first improvement to try if the stamp error is above 5 µs p99.9 |
| 19 | PIO time stamps at system clock? | not in M4; possible later, about 4 hours |
| 20 | RP2350 version of the board? | acceptable if the RP2040 one is out of stock. The FreeRTOS report ([issue 1401](https://github.com/FreeRTOS/FreeRTOS-Kernel/issues/1401)) was closed on Apr 17, 2026 as intended behaviour: create objects after the scheduler starts |
| 21 | Licence of this repository | MIT for our code ([../LICENSE](../LICENSE)) |
