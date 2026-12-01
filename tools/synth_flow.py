"""Write a synthetic message flow as BinaryFILE records (SPEC 3, 4, 7.3).

  synth_flow.py --seed 1 --messages 5000 > flow.itch
  synth_flow.py --seed 1 --messages 5000 --kind hostile --summary want.txt > flow.itch

Kinds:
  valid    every message is accepted by a correct book
  hostile  10 percent of the messages are broken, covering every reject reason that a file
           can carry (an empty message is the end marker of a file, so Empty cannot occur)
  types    valid types and lengths without any order logic (for the runs without a book)

--summary writes the four lines of SPEC 7.7 and --hashlog the hash log of SPEC 6.7, both from
the order tracking in this file. They are an oracle: this file is written from SPEC.md alone.
The same seed, kind and message count always give the same bytes.
"""

import argparse
import random
import struct
import sys

MASK = (1 << 64) - 1
LENGTHS = {"S": 12, "R": 39, "H": 25, "Y": 20, "L": 26, "V": 35, "W": 12, "K": 28, "J": 35, "h": 21,
           "A": 36, "F": 40, "E": 31, "C": 36, "X": 23, "D": 19, "U": 35, "P": 44, "Q": 40, "B": 19,
           "I": 50, "N": 20, "O": 48}
HEADER_ONLY = "HYLVWJhIN"          # the header-only types that BX lists
REASONS = ("empty", "bad_length", "bad_field", "zero_shares", "unknown_ref",
           "locate_mismatch", "dup_ref", "over_reduce")
NS = 1_000_000_000
OPEN, CLOSE = 34_200 * NS, 57_600 * NS


def mix64(x):
    z = (x + 0x9E3779B97F4A7C15) & MASK
    z = ((z ^ (z >> 30)) * 0xBF58476D1CE4E5B9) & MASK
    z = ((z ^ (z >> 27)) * 0x94D049BB133111EB) & MASK
    return z ^ (z >> 31)


def contribution(ref, order):
    locate, side, shares, price = order
    return mix64(mix64(mix64(ref) ^ (price << 32 | shares)) ^ (locate << 8 | side))


def u48(x):
    return x.to_bytes(6, "big")


class Model:
    """Live orders and hashes after each message; the rejects follow the order of SPEC 7.3."""

    def __init__(self):
        self.orders = {}           # ref -> (locate, side, shares, price)
        self.h = self.k = self.messages = self.unknown = 0
        self.types = {}
        self.rejects = dict.fromkeys(REASONS, 0)

    def _remove(self, ref):
        self.h = (self.h - contribution(ref, self.orders.pop(ref))) & MASK

    def _insert(self, ref, order):
        self.orders[ref] = order
        self.h = (self.h + contribution(ref, order)) & MASK

    def apply(self, m):
        reason = self._apply(m)
        if reason:
            self.rejects[reason] += 1
        self.messages += 1
        self.k = mix64(self.k ^ self.h)
        return reason

    def _apply(self, m):
        if not m:
            return "empty"
        kind = chr(m[0])
        if kind not in LENGTHS:
            self.unknown += 1
            return None
        self.types[kind] = self.types.get(kind, 0) + 1
        if len(m) != LENGTHS[kind]:
            return "bad_length"
        if kind in "AF" and m[19] not in b"BS" or kind == "C" and m[31] not in b"YN":
            return "bad_field"
        if kind not in "AFECXDU":
            return None
        locate = int.from_bytes(m[1:3], "big")
        ref = int.from_bytes(m[11:19], "big")
        if kind in "AF":
            shares, price = int.from_bytes(m[20:24], "big"), int.from_bytes(m[32:36], "big")
            if shares == 0:
                return "zero_shares"
            if ref in self.orders:
                return "dup_ref"
            self._insert(ref, (locate, m[19], shares, price))
            return None
        shares = 0
        if kind in "ECX":
            shares = int.from_bytes(m[19:23], "big")
        elif kind == "U":
            shares = int.from_bytes(m[27:31], "big")
        if kind != "D" and shares == 0:
            return "zero_shares"
        old = self.orders.get(ref)
        if old is None:
            return "unknown_ref"
        if old[0] != locate:
            return "locate_mismatch"
        if kind == "D":
            self._remove(ref)
        elif kind == "U":
            new_ref = int.from_bytes(m[19:27], "big")
            if new_ref in self.orders:
                return "dup_ref"
            self._remove(ref)
            self._insert(new_ref, (old[0], old[1], shares, int.from_bytes(m[31:35], "big")))
        else:
            if shares > old[2]:
                return "over_reduce"
            self._remove(ref)
            if shares < old[2]:
                self._insert(ref, (old[0], old[1], old[2] - shares, old[3]))
        return None

    def level_hash(self):
        levels = {}
        for locate, side, shares, price in self.orders.values():
            total, count = levels.get((locate, side, price), (0, 0))
            levels[locate, side, price] = (total + shares, count + 1)
        v = 0
        for (locate, side, price), (total, count) in levels.items():
            w = locate << 40 | side << 32 | price
            v = (v + mix64(mix64(mix64(w) ^ total) ^ count)) & MASK
        return v

    def lines(self, end):
        types = "".join(f" {t}={n}" for t, n in sorted(self.types.items()))
        rejects = "".join(f" {r}={n}" for r, n in self.rejects.items())
        return (f"end={end}\n"
                f"messages={self.messages} unknown_types={self.unknown} live={len(self.orders)} "
                f"H={self.h:016x} K={self.k:016x} V={self.level_hash():016x}\n"
                f"rejects{rejects}\ntypes{types}\n")


class Flow:
    """Draws messages. Keeps the references in a list as well, to pick one without sorting."""

    def __init__(self, seed, kind):
        self.rng = random.Random(f"irr {kind} {seed}")
        self.kind = kind
        self.model = Model()
        self.now = OPEN
        self.match = 1
        self.next_ref = 1
        self.locates = sorted(self.rng.sample(range(1, 65536), 8))
        self.mid = {x: self.rng.randrange(10_000, 2_000_000, 100) for x in self.locates}
        self.live = []
        self.where = {}

    # -- encoding ----------------------------------------------------------------------------

    def head(self, kind, locate, tracking=0):
        return struct.pack(">BHH", ord(kind), locate, tracking) + u48(self.now)

    def stock(self, locate):
        return f"T{locate:05d}".encode().ljust(8)

    def add(self, ref, locate, side, shares, price, kind):
        m = (self.head(kind, locate) + struct.pack(">QcI", ref, side, shares) +
             self.stock(locate) + struct.pack(">I", price))
        return m + b"TEST" if kind == "F" else m

    def execute(self, ref, locate, shares, kind, price=0):
        self.match += 1
        m = self.head(kind, locate, 2) + struct.pack(">QIQ", ref, shares, self.match)
        return m + struct.pack(">cI", self.rng.choice((b"Y", b"N")), price) if kind == "C" else m

    def cancel(self, ref, locate, shares):
        return self.head("X", locate) + struct.pack(">QI", ref, shares)

    def delete(self, ref, locate):
        return self.head("D", locate) + struct.pack(">Q", ref)

    def replace(self, ref, new_ref, locate, shares, price):
        return self.head("U", locate) + struct.pack(">QQII", ref, new_ref, shares, price)

    def system(self, code):
        return self.head("S", 0) + code

    def directory(self, locate):
        return (self.head("R", locate) + self.stock(locate) + b"N " + struct.pack(">I", 100) +
                b"NCZ PN 1N" + struct.pack(">I", 0) + b"N")

    # -- drawing -----------------------------------------------------------------------------

    def new_ref(self):
        # Mostly rising, now and then with the top bit set: references are 64-bit and unsigned.
        self.next_ref += self.rng.randrange(1, 9)
        return self.next_ref | (1 << 63) if self.rng.random() < 0.02 else self.next_ref

    def price(self, locate):
        if self.rng.random() < 0.001:
            return self.rng.choice((0, 1, 2_000_000_000, 4_294_967_295))
        return max(1, self.mid[locate] + 100 * self.rng.randrange(-12, 13))

    def shares(self):
        if self.rng.random() < 0.002:
            return self.rng.choice((1, 2_147_483_648, 4_294_967_295))
        return 100 * self.rng.randrange(1, 11) if self.rng.random() < 0.8 else self.rng.randrange(1, 1000)

    def step_time(self):
        gap = self.rng.choice((0, 0, 1, 50, 900, 20_000, 300_000, 2_000_000))
        self.now = min(self.now + (self.rng.randrange(gap + 1) if gap else 0), CLOSE)

    def good(self):
        rng = self.rng
        draw = rng.random()
        if not self.live or draw < 0.36 or (draw < 0.46 and len(self.live) < 200):
            locate = rng.choice(self.locates)
            kind = "F" if rng.random() < 0.1 else "A"
            return self.add(self.new_ref(), locate, rng.choice((b"B", b"S")), self.shares(),
                            self.price(locate), kind)
        if draw > 0.97:
            return self.other()
        ref = rng.choice(self.live)
        locate, _, shares, price = self.model.orders[ref]
        part = rng.randrange(1, shares + 1) if rng.random() < 0.6 else shares
        draw = rng.random()
        if draw < 0.50:
            return self.delete(ref, locate)
        if draw < 0.68:
            return self.execute(ref, locate, part, "E")
        if draw < 0.74:
            return self.execute(ref, locate, part, "C", price)
        if draw < 0.84:
            return self.cancel(ref, locate, part)
        return self.replace(ref, self.new_ref(), locate, self.shares(), self.price(locate))

    def other(self):
        rng = self.rng
        locate = rng.choice(self.locates)
        kind = rng.choice("PQB" + HEADER_ONLY)
        if kind in HEADER_ONLY:
            return self.head(kind, locate) + b" " * (LENGTHS[kind] - 11)
        self.match += 1
        if kind == "P":
            return (self.head("P", locate, 2) + struct.pack(">QcI", 0, b"B", self.shares()) +
                    self.stock(locate) + struct.pack(">IQ", self.price(locate), self.match))
        if kind == "Q":
            return (self.head("Q", locate, 2) + struct.pack(">Q", self.shares()) + self.stock(locate) +
                    struct.pack(">IQc", self.price(locate), self.match, b"C"))
        return self.head("B", locate, 2) + struct.pack(">Q", self.match - 1)

    def broken(self):
        """One message with a defect. The defect usually, not always, decides the reason."""
        rng = self.rng
        what = rng.choice(("unknown_type", "bad_length", "bad_field", "zero_shares", "unknown_ref",
                           "locate_mismatch", "dup_ref", "over_reduce"))
        locate = rng.choice(self.locates)
        dead = self.next_ref + rng.randrange(1000, 100000)
        if what == "unknown_type":
            codes = [c for c in range(256) if chr(c) not in LENGTHS]
            return bytes([rng.choice(codes)]) + rng.randbytes(rng.randrange(0, 60))
        if what == "bad_length":
            m = self.good()
            return m[:-rng.randrange(1, min(len(m), 20))] if rng.random() < 0.5 else m + rng.randbytes(rng.randrange(1, 9))
        if what == "bad_field":
            if self.live and rng.random() < 0.3:
                ref = rng.choice(self.live)
                at, _, shares, price = self.model.orders[ref]
                m = self.execute(ref, at, shares, "C", price)
                return m[:31] + rng.choice((b"y", b"n", b"\0", b"\xff")) + m[32:]
            return self.add(dead, locate, rng.choice((b"b", b"s", b"\0", b" ", b"\xff")), 100, 10_000,
                            rng.choice("AF"))
        if what == "unknown_ref":
            return rng.choice((self.execute(dead, locate, 10, "E"), self.execute(dead, locate, 10, "C", 5),
                               self.cancel(dead, locate, 10), self.delete(dead, locate),
                               self.replace(dead, dead + 1, locate, 10, 10_000)))
        if what == "zero_shares" and (not self.live or rng.random() < 0.4):
            return self.add(dead, locate, b"B", 0, 10_000, rng.choice("AF"))
        if not self.live:
            return self.delete(dead, locate)
        ref = rng.choice(self.live)
        at, _, shares, price = self.model.orders[ref]
        if what == "zero_shares":
            return rng.choice((self.execute(ref, at, 0, "E"), self.execute(ref, at, 0, "C", price),
                               self.cancel(ref, at, 0), self.replace(ref, dead, at, 0, price)))
        if what == "locate_mismatch":
            wrong = rng.choice([x for x in (*self.locates, 0, at ^ 1) if x != at])
            return rng.choice((self.execute(ref, wrong, 1, "E"), self.execute(ref, wrong, 1, "C", price),
                               self.cancel(ref, wrong, 1), self.delete(ref, wrong),
                               self.replace(ref, dead, wrong, 10, price)))
        if what == "dup_ref":
            if rng.random() < 0.5:
                return self.add(ref, at, b"S", 100, price, rng.choice("AF"))
            return self.replace(ref, rng.choice(self.live), at, 100, price)
        if shares == 4_294_967_295:
            return self.delete(dead, at)
        over = min(shares + rng.randrange(1, 500), 4_294_967_295)
        return rng.choice((self.execute(ref, at, over, "E"), self.execute(ref, at, over, "C", price),
                           self.cancel(ref, at, over)))

    def track(self, m):
        self.model.apply(m)
        # Keep the pick list equal to the set of live references: swap the last one into a hole.
        if len(m) >= 19:
            refs = [int.from_bytes(m[11:19], "big")]
            if len(m) >= 27:
                refs.append(int.from_bytes(m[19:27], "big"))
            for ref in refs:
                if ref in self.model.orders and ref not in self.where:
                    self.where[ref] = len(self.live)
                    self.live.append(ref)
                elif ref not in self.model.orders and ref in self.where:
                    hole, last = self.where.pop(ref), self.live.pop()
                    if last != ref:
                        self.live[hole] = last
                        self.where[last] = hole

    def messages(self, n):
        prologue = [(10_800 * NS, "O")] + [(10_800 * NS + 1000 * (i + 1), x) for i, x in enumerate(self.locates)]
        for number in range(n):
            if number < len(prologue) and n > len(prologue) + 1:
                self.now, what = prologue[number]
                m = self.system(b"O") if what == "O" else self.directory(what)
            elif number == n - 1 and n > 1:
                self.now = max(self.now, 72_000 * NS)
                m = self.system(b"C")
            else:
                self.now = max(self.now, OPEN)
                self.step_time()
                if self.kind == "types":
                    m = self.any_type()
                elif self.kind == "hostile" and self.rng.random() < 0.10:
                    m = self.broken()
                else:
                    m = self.good()
            if self.kind == "types":
                yield m
                continue
            self.track(m)
            yield m

    def any_type(self):
        kind = self.rng.choice("AAAAAADDDDDEEUUXFCPQBSRNHYLVWJhI")
        body = bytearray(self.rng.randbytes(LENGTHS[kind] - 11))
        if kind in "AF":
            body[8] = self.rng.choice(b"BS")
        if kind == "C":
            body[20] = self.rng.choice(b"YN")
        return self.head(kind, self.rng.choice(self.locates)) + bytes(body)


def main():
    p = argparse.ArgumentParser(description="Write a synthetic flow of ITCH messages as BinaryFILE records.")
    p.add_argument("--seed", type=int, required=True)
    p.add_argument("--messages", type=int, default=5000)
    p.add_argument("--kind", choices=("valid", "hostile", "types"), default="valid")
    p.add_argument("--hostile", action="store_const", const="hostile", dest="kind", help="same as --kind hostile")
    p.add_argument("--no-end", action="store_true", help="leave out the empty end record")
    p.add_argument("--out", default="-", help="output file (default: standard output)")
    p.add_argument("--summary", help="write the four lines of SPEC 7.7 here")
    p.add_argument("--hashlog", help="write the hash log here")
    args = p.parse_args()
    if args.messages < 1:
        p.error("--messages must be at least 1")
    if args.kind == "types" and (args.summary or args.hashlog):
        p.error("--kind types has no book, so no summary and no hash log")

    flow = Flow(args.seed, args.kind)
    records, log = bytearray(), bytearray()
    for m in flow.messages(args.messages):
        records += len(m).to_bytes(2, "big") + m
        log += flow.model.h.to_bytes(8, "big")
    if not args.no_end:
        records += b"\0\0"
    if args.out == "-":
        sys.stdout.buffer.write(records)
    else:
        with open(args.out, "wb") as f:
            f.write(records)
    if args.hashlog:
        with open(args.hashlog, "wb") as f:
            f.write(log)
    if args.summary:
        with open(args.summary, "w", encoding="ascii") as f:
            f.write(flow.model.lines("eof" if args.no_end else "marker"))
    return 0


if __name__ == "__main__":
    sys.exit(main())
