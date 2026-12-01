"""Predict from a seed which packets are lost, and which messages must be missing.

The rules are SPEC 14.4. This file is the oracle for replay/faults.c and is written
from the specification alone. It never sees the sender or the receiver.

  predict_faults.py --seed 42 --drop-a 10000 --drop-b 10000 --packets 100000
  predict_faults.py --seed 42 --drop-a 10000 --drop-b 10000 --input run.rpl
  predict_faults.py ... --input run.rpl --compare send.json   (exit 0 equal, 2 different)
  predict_faults.py ... --input run.rpl --survivors left.itch
  predict_faults.py --self-test

--compare takes a JSON object with the key "missing": a list of [first, last] pairs of
sequence numbers. The two sides are compared as sets, not as numbers of events.

--survivors writes the messages of every packet that reaches at least one line as BinaryFILE records
(SPEC 3). A book that reads them from the file must end like a book behind a receiver that reported
exactly the predicted messages missing.
"""

import argparse
import json
import os
import sys

MASK = (1 << 64) - 1
KIND_DROP, KIND_COPY, KIND_DELAY = 1, 2, 3
END_COUNT = 65535


def mix64(x: int) -> int:
    z = (x + 0x9E3779B97F4A7C15) & MASK
    z = ((z ^ (z >> 30)) * 0xBF58476D1CE4E5B9) & MASK
    z = ((z ^ (z >> 27)) * 0x94D049BB133111EB) & MASK
    return z ^ (z >> 31)


def threshold(ppm: int) -> int:
    return ppm * (1 << 32) // 1_000_000


class Faults:
    """Every decision of one configuration; a pure function of line and packet index."""

    def __init__(self, seed, drop=(0, 0), dup=(0, 0), delay=(0, 0), max_delay=0, disjoint=False):
        self.keys = {
            (line, kind): mix64(mix64(seed & MASK) ^ (line * 256 + kind))
            for line in (0, 1)
            for kind in (KIND_DROP, KIND_COPY, KIND_DELAY)
        }
        self.drop = [threshold(p) for p in drop]
        self.dup = [threshold(p) for p in dup]
        self.delay = [threshold(p) for p in delay]
        self.max_delay = max_delay
        self.disjoint = disjoint

    def r(self, line, kind, i):
        return mix64(self.keys[line, kind] ^ i)

    def drop_draw(self, line, i):
        return (self.r(line, KIND_DROP, i) >> 32) < self.drop[line]

    def dropped(self, line, i):
        if not self.drop_draw(line, i):
            return False
        return not (self.disjoint and line == 1 and self.drop_draw(0, i))

    def copied(self, line, i):
        return (self.r(line, KIND_COPY, i) >> 32) < self.dup[line]

    def delayed_by(self, line, i):
        if self.max_delay == 0:
            return 0
        r = self.r(line, KIND_DELAY, i)
        if (r >> 32) >= self.delay[line]:
            return 0
        return 1 + (r & 0xFFFFFFFF) % self.max_delay

    def sends(self, line, n):
        """What leaves on a line for packets 0 to n-1: one list per packet, then the flush."""
        held = {}  # release index -> packet indices, in their original order
        steps = []
        for i in range(n):
            step = []
            if not self.dropped(line, i):
                times = 2 if self.copied(line, i) else 1
                wait = self.delayed_by(line, i)
                if wait:
                    held.setdefault(i + wait, []).extend([i] * times)
                else:
                    step.extend([i] * times)
            step.extend(held.pop(i, []))
            steps.append(step)
        rest = sorted(p for packets in held.values() for p in packets)
        return steps, rest


def read_exact(stream, n):
    data = stream.read(n)
    if len(data) != n:
        raise SystemExit("predict_faults: the replay stream ends early")
    return data


def packets_of(stream):
    """(first sequence number, message count, body) of each data packet of a replay stream (SPEC 14.1)."""
    header = read_exact(stream, 32)
    if header[:8] != b"IRRPLAY1":
        raise SystemExit("predict_faults: not a replay stream")
    while True:
        record = read_exact(stream, 32)
        first = int.from_bytes(record[8:16], "big")
        count = int.from_bytes(record[24:26], "big")
        body = int.from_bytes(record[26:28], "big")
        if count == END_COUNT:
            return
        yield first, count, read_exact(stream, body)


def to_ranges(numbers):
    ranges = []
    for n in numbers:
        if ranges and ranges[-1][1] == n - 1:
            ranges[-1][1] = n
        else:
            ranges.append([n, n])
    return ranges


def to_set(ranges):
    return {n for first, last in ranges for n in range(first, last + 1)}


def fnv(data):
    h = 0xCBF29CE484222325
    for b in data:
        h = ((h ^ b) * 0x100000001B3) & MASK
    return h


def self_test():
    failures = []

    def check(name, got, want):
        if got != want:
            failures.append(name)
            print(f"FAIL {name}: got {got}, want {want}")

    for x, want in ((0, 0xE220A8397B1DCDAF), (1, 0x910A2DEC89025CC1),
                    (1 << 63, 0x481EC0A212A9F3DB), (MASK, 0xE4D971771B652C20)):
        check(f"mix64({x:x})", mix64(x), want)
    for ppm, want in ((0, 0), (1000, 4294967), (10000, 42949672), (50000, 214748364),
                      (100000, 429496729), (999999, 4294963001)):
        check(f"threshold({ppm})", threshold(ppm), want)
    plain = Faults(42)
    table = {
        (0, 1): (0x93BE8420BB55B94C, 0x56F806FA1C91F122, 0xF4269628263F4C12),
        (0, 2): (0x0684A9E565657C2E, 0xCB3F606839EE90D6, 0x24238D209B85EC32),
        (0, 3): (0x2CE02C4EE4D2EA09, 0x5D396F908F79BB0B, 0xEAA5C89FD05AB3EE),
        (1, 1): (0xA66DB9F524849D5A, 0x79B817F95BE2B6B5, 0x2550534AF116E4E6),
        (1, 2): (0x545C1706C98626B7, 0xF01E0793B85AF1A5, 0x738A2DAACC39E92D),
        (1, 3): (0xB1AF92BB5F2DB708, 0x4953A98E8B7C9E00, 0xD4BFF9FEA9BC48FA),
    }
    for (line, kind), want in table.items():
        check(f"r line {line} kind {kind}", tuple(plain.r(line, kind, i) for i in range(3)), want)

    drop5 = Faults(42, drop=(50000, 50000))
    check("drop A", [i for i in range(200) if drop5.dropped(0, i)],
          [8, 31, 52, 54, 68, 81, 127, 131, 157, 171, 189])
    check("drop B", [i for i in range(200) if drop5.dropped(1, i)],
          [31, 34, 55, 130, 144, 155, 165, 171, 195])
    dup2 = Faults(42, dup=(20000, 20000))
    check("copy A", [i for i in range(200) if dup2.copied(0, i)], [52, 61, 85, 166])
    check("copy B", [i for i in range(200) if dup2.copied(1, i)], [12, 50, 61, 75, 96])
    delay2 = Faults(42, delay=(20000, 20000), max_delay=4)

    def delays(line):
        return [(i, delay2.delayed_by(line, i)) for i in range(200) if delay2.delayed_by(line, i)]

    check("delay A", delays(0), [(45, 2), (117, 3), (136, 2), (185, 4), (192, 1)])
    check("delay B", delays(1),
          [(19, 1), (28, 1), (93, 1), (122, 2), (171, 2), (181, 3), (195, 3)])
    none = Faults(42, delay=(999999, 999999), max_delay=0)
    check("max_delay 0", [none.delayed_by(0, i) for i in range(50)], [0] * 50)

    rates = dict(drop=(50000, 50000), dup=(20000, 20000), delay=(20000, 20000), max_delay=4)
    mixed = Faults(42, **rates)
    a, a_rest = mixed.sends(0, 10000)
    b, b_rest = mixed.sends(1, 10000)
    for i, want in ((45, []), (47, [47, 45]), (52, []), (61, [61, 61]), (189, [185]),
                    (193, [193, 192]), (6067, [6067, 6064, 6064])):
        check(f"plan A {i}", a[i], want)
    check("plan B 124", b[124], [124, 122])
    check("plan B 173", b[173], [173])
    check("plan B 173 disjoint", Faults(42, disjoint=True, **rates).sends(1, 200)[0][173], [173, 171])
    check("flush A 186", mixed.sends(0, 186)[1], [185])
    for name, steps, rest, count, digest in (("A", a, a_rest, 9676, 0xC38D5BB0D9AB0322),
                                             ("B", b, b_rest, 9718, 0xB7FD6951CC5B153D)):
        flat = [p for step in steps for p in step] + rest
        check(f"sends {name}", len(flat), count)
        check(f"digest {name}", fnv(b"".join(p.to_bytes(8, "big") for p in flat)), digest)

    both = [i for i in range(10000) if drop5.dropped(0, i) and drop5.dropped(1, i)]
    check("both lines, 50,000 ppm", both, [31, 171, 285, 716, 1787, 1799, 2531, 3415, 3920, 4599,
                                           5421, 5876, 7021, 7235, 7891, 9634, 9872])
    check("counts at 50,000 ppm", [sum(drop5.dropped(line, i) for i in range(10000))
                                   for line in (0, 1)], [496, 493])
    apart = Faults(42, drop=(50000, 50000), disjoint=True)
    check("disjoint", [i for i in range(10000) if apart.dropped(0, i) and apart.dropped(1, i)], [])
    for seed, pair in ((42, (98223, 98224)), (43, (37350, 37351))):
        f = Faults(seed, drop=(50000, 50000))
        check(f"neighbours, seed {seed}",
              [i for i in pair if f.dropped(0, i) and f.dropped(1, i)], list(pair))

    f = Faults(42, drop=(10000, 10000))
    lost = [[i for i in range(100000) if f.dropped(line, i)] for line in (0, 1)]
    check("TESTING 10 counts", [len(x) for x in lost], [1036, 988])
    check("TESTING 10 both", sorted(set(lost[0]) & set(lost[1])),
          [21884, 26904, 40307, 54072, 59716, 77439, 84320, 97873, 98409])

    decisions = bytes(drop5.dropped(line, i) for line in (0, 1) for i in range(100000))
    check("T4.03 digest", fnv(decisions), 0x979587E9C23D928C)
    check("T4.03 counts", [sum(decisions[:100000]), sum(decisions[100000:]),
                           sum(x & y for x, y in zip(decisions[:100000], decisions[100000:]))],
          [5038, 4867, 234])
    print("self-test: " + ("FAILED" if failures else "ok"))
    return 1 if failures else 0


def rate(text):
    value = int(text)
    if not 0 <= value <= 999_999:
        raise argparse.ArgumentTypeError("rates are 0 to 999999 ppm")
    return value


def main():
    p = argparse.ArgumentParser(description="Predict lost packets and missing messages from a seed.")
    p.add_argument("--seed", type=int, default=0)
    p.add_argument("--drop-a", type=rate, default=0, metavar="PPM")
    p.add_argument("--drop-b", type=rate, default=0, metavar="PPM")
    p.add_argument("--disjoint", action="store_true")
    source = p.add_mutually_exclusive_group()
    source.add_argument("--packets", type=int, help="predict for packets 0 to N-1, without a stream")
    source.add_argument("--input", help="replay stream; gives sequence numbers as well")
    p.add_argument("--compare", help="JSON with the key 'missing'; needs --input")
    p.add_argument("--survivors", metavar="FILE", help="write the messages not predicted missing; needs --input")
    p.add_argument("--self-test", action="store_true", help="check the vectors of SPEC 14.4 and TESTING 10")
    args = p.parse_args()
    if args.self_test:
        return self_test()
    if args.packets is None and args.input is None:
        p.error("give --packets, --input or --self-test")
    if args.compare and not args.input:
        p.error("--compare needs --input")
    if args.survivors and not args.input:
        p.error("--survivors needs --input")

    faults = Faults(args.seed, drop=(args.drop_a, args.drop_b), disjoint=args.disjoint)
    lost = [0, 0]
    both, packets, messages, missing = [], 0, 0, []

    def visit(i, first, count):
        a, b = faults.dropped(0, i), faults.dropped(1, i)
        lost[0] += a
        lost[1] += b
        if a and b:
            both.append(i)
            missing.extend(range(first, first + count))
        return not (a and b)

    if args.input:
        with open(args.input, "rb") as stream, open(args.survivors or os.devnull, "wb") as survivors:
            for first, count, body in packets_of(stream):
                if visit(packets, first, count):
                    survivors.write(body)  # blocks are BinaryFILE records already
                packets += 1
                messages += count
    else:
        for packets in range(args.packets):
            visit(packets, 0, 0)
        packets = args.packets

    result = {"seed": args.seed, "drop_ppm": [args.drop_a, args.drop_b],
              "mode": "disjoint" if args.disjoint else "independent", "packets": packets,
              "lost_a": lost[0], "lost_b": lost[1], "lost_both": len(both), "lost_both_packets": both}
    if args.input:
        result.update(messages=messages, missing_messages=len(missing), missing=to_ranges(missing))
    print(json.dumps(result))
    if args.compare:
        with open(args.compare, encoding="utf-8") as f:
            reported = to_set(json.load(f)["missing"])
        predicted = set(missing)
        if reported != predicted:
            print(f"different: {len(predicted - reported)} predicted but not reported, "
                  f"{len(reported - predicted)} reported but not predicted", file=sys.stderr)
            return 2
        print(f"equal: {len(predicted)} missing messages", file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
