"""Executed shares and trades by tape, for the comparison with Cboe's published volume (check O3, TESTING 9).

Reads fields at the offsets of SPEC 4.4 and keeps no book. Standard library only.

    gzip -dc data/20191230.BX_ITCH_50.gz | python3 tools/tape_volume.py

Rules (TESTING 9): shares are those of E, of C with printable Y, of P and of Q, minus the executions named
by B; trades are the number of those messages. Locates whose R message has authenticity T are left out.
Tape A is market category N; tape B is A, P, Z, V; tape C is Q, G, S.
"""

import argparse
import sys

TAPES = {"N": "A", "A": "B", "P": "B", "Z": "B", "V": "B", "Q": "C", "G": "C", "S": "C"}
# Figures of TESTING 9 for NASDAQ BX (B) on 2019-12-30, from Cboe's 2019 file.
CBOE_SHARES = {"A": 35_311_644, "B": 20_353_274, "C": 18_855_694}
CBOE_TRADES = {"A": 337_985, "B": 144_234, "C": 233_678}
LENGTHS = {"R": 39, "E": 31, "C": 36, "P": 44, "Q": 40, "B": 19}


def number(body, offset, width):
    return int.from_bytes(body[offset : offset + width], "big")


def read_exactly(stream, n):
    parts = []
    while n > 0:
        part = stream.read(n)
        if not part:
            break
        parts.append(part)
        n -= len(part)
    return b"".join(parts)


def messages(stream):
    while True:
        head = read_exactly(stream, 2)
        if len(head) < 2:
            if head:
                raise ValueError("input ends inside a length")
            return
        length = number(head, 0, 2)
        if length == 0:
            return
        body = read_exactly(stream, length)
        if len(body) < length:
            raise ValueError("input ends inside a message")
        yield body


class Volume:
    def __init__(self):
        self.category = {}  # locate -> market category
        self.test_locates = set()
        self.executions = {}  # match number -> list of (locate, shares, kind), a match may be named once per side
        self.shares = {}  # (tape, kind) -> shares
        self.trades = {}
        self.notes = {}
        self.broken = []

    def note(self, what):
        self.notes[what] = self.notes.get(what, 0) + 1

    def take(self, body):
        kind = chr(body[0])
        if LENGTHS.get(kind) != len(body):
            if kind in LENGTHS:
                self.note(f"{kind} with {len(body)} bytes, ignored")
            return
        locate = number(body, 1, 2)
        if kind == "R":
            self.category[locate] = chr(body[19])
            if body[29:30] == b"T":
                self.test_locates.add(locate)
            elif body[29:30] != b"P":
                self.note(f"R with authenticity byte 0x{body[29]:02x}")
        elif kind == "E":
            self.execution(number(body, 23, 8), locate, number(body, 19, 4), kind)
        elif kind == "C":
            if body[31:32] == b"Y":
                self.execution(number(body, 23, 8), locate, number(body, 19, 4), kind)
            else:
                self.note("C not printable, not counted")
        elif kind == "P":
            self.execution(number(body, 36, 8), locate, number(body, 20, 4), kind)
        elif kind == "Q":
            self.execution(number(body, 31, 8), locate, number(body, 11, 8), kind)
        elif kind == "B":
            self.broken.append((locate, number(body, 11, 8)))

    def execution(self, match, locate, shares, kind):
        if kind == "Q" and shares == 0:
            self.note("Q with 0 shares, counted as a trade of 0 shares")
        self.executions.setdefault((locate, match), []).append((shares, kind))

    def finish(self):
        for key in self.broken:
            named = self.executions.pop(key, None)
            if named is None:
                self.note("B that names no counted execution")
            else:
                self.note("B applied")
                if len(named) > 1:
                    self.note("B that names more than one execution, all removed")
        for (locate, _), group in self.executions.items():
            if locate in self.test_locates:
                self.note("executions of test issues left out")
                continue
            tape = TAPES.get(self.category.get(locate, ""), "unknown")
            for shares, kind in group:
                self.shares[(tape, kind)] = self.shares.get((tape, kind), 0) + shares
                self.trades[(tape, kind)] = self.trades.get((tape, kind), 0) + 1


def main(argv=None, stdin=None, stdout=None):
    parser = argparse.ArgumentParser(description="Executed shares by tape.")
    parser.add_argument("--no-reference", action="store_true", help="do not print Cboe's figures of TESTING 9")
    try:
        args = parser.parse_args(argv)
    except SystemExit as stop:
        return 1 if stop.code else 0
    out = stdout or sys.stdout
    volume = Volume()
    try:
        for body in messages(stdin or sys.stdin.buffer):
            volume.take(body)
    except ValueError as error:
        print(error, file=sys.stderr)
        return 4
    volume.finish()
    for title, table, reference in (("shares", volume.shares, CBOE_SHARES), ("trades", volume.trades, CBOE_TRADES)):
        total = 0
        for tape in ("A", "B", "C", "unknown"):
            parts = {kind: table.get((tape, kind), 0) for kind in "ECPQ"}
            value = sum(parts.values())
            total += value
            if tape == "unknown" and value == 0:
                continue
            line = f"{title} tape {tape} total={value} " + " ".join(f"{k}={v}" for k, v in parts.items())
            if not args.no_reference and tape in reference:
                line += f" cboe={reference[tape]} difference={value - reference[tape]}"
            print(line, file=out)
        line = f"{title} all total={total}"
        if not args.no_reference:
            line += f" cboe={sum(reference.values())} difference={total - sum(reference.values())}"
        print(line, file=out)
    for what, n in sorted(volume.notes.items()):
        print(f"note {n} x {what}", file=out)
    return 0


if __name__ == "__main__":
    sys.exit(main())
