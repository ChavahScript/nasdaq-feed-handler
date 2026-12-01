"""Group the messages of a BinaryFILE into packets and write a replay stream (SPEC 3, 14.1).

  gzip -dc day.gz | make_replay.py --hashlog java.hashlog --out run.rpl
  make_replay.py --input flow.itch --window-ns 1000000 --out -
  gzip -dc day.gz | make_replay.py --locate-mod 8 --subset-only > subset.itch
  make_replay.py --self-test          (the vectors of SPEC 14.1 and 14.8)

Without --hashlog no expected hash is valid (flag bit 1 clear). A hash log must hold one
hash for every message that is written; a longer one is accepted, because --limit and
--until stop early. The settings used are printed to standard error as one JSON object.

Exit codes: 0, or 1 for wrong usage and I/O errors, 3 for bytes after the end record,
4 for an input that ends inside a record.
"""

import argparse
import io
import json
import sys

MAGIC = b"IRRPLAY1"
PACKET_HEADER = 20
END_COUNT = 65535
MAX_MESSAGES = 65534
WARM_UP, HASH_VALID = 1, 2
CHUNK = 1 << 20


class Fail(Exception):
    """Wrong usage or a file that cannot be used; exit code 1."""


class Records:
    """Iterates over the messages; `end` is eof, marker, truncated or trailing afterwards."""

    def __init__(self, stream):
        self.stream = stream
        self.end = None

    def __iter__(self):
        buf, pos = b"", 0
        while True:
            # A record is at most 65,537 bytes, so one refill below CHUNK always completes it.
            if len(buf) - pos < 65_537:
                buf = buf[pos:] + self.stream.read(CHUNK)
                pos = 0
                while len(buf) < 65_537:
                    more = self.stream.read(CHUNK)
                    if not more:
                        break
                    buf += more
            left = len(buf) - pos
            if left == 0:
                self.end = "eof"
                return
            if left == 1:
                self.end = "truncated"
                return
            n = buf[pos] << 8 | buf[pos + 1]
            if n == 0:
                self.end = "trailing" if left > 2 else "marker"
                return
            if left < 2 + n:
                self.end = "truncated"
                return
            yield buf[pos + 2:pos + 2 + n]
            pos += 2 + n


def file_header(session, first_seq=1):
    return MAGIC + session + bytes(6) + first_seq.to_bytes(8, "big")


def record(ts, first_seq, expected, count, body, flags):
    return (ts.to_bytes(8, "big") + first_seq.to_bytes(8, "big") + expected.to_bytes(8, "big") +
            count.to_bytes(2, "big") + len(body).to_bytes(2, "big") + flags.to_bytes(2, "big") +
            b"\0\0" + body)


def write_stream(messages, out, *, session, window_ns, max_payload, warmup_until=0, until=None,
                 limit=None, hashlog=None):
    """Write the whole stream; returns the counts for the summary."""
    out.write(file_header(session))
    room = max_payload - PACKET_HEADER
    body = bytearray()
    count = start_ts = 0
    next_seq = 1           # sequence number of the next message read
    warm = False
    ts = 0
    packets = warm_packets = backwards = 0

    def flush():
        nonlocal count, packets, warm_packets
        if not count:
            return
        expected, flags = 0, WARM_UP if warm else 0
        if hashlog is not None:
            raw = hashlog.read(8 * count)
            if len(raw) != 8 * count:
                raise Fail("the hash log is shorter than the messages")
            expected, flags = int.from_bytes(raw[-8:], "big"), flags | HASH_VALID
        out.write(record(start_ts, next_seq - count, expected, count, bytes(body), flags))
        packets += 1
        warm_packets += warm
        body.clear()
        count = 0

    for m in messages:
        if limit is not None and next_seq > limit:
            break
        last_ts = ts
        if len(m) >= 11:   # a shorter message has no timestamp and takes the one before it
            ts = int.from_bytes(m[5:11], "big")
        if until is not None and ts >= until:
            break
        backwards += ts < last_ts
        size = 2 + len(m)
        if size > room:
            raise Fail(f"message {next_seq} does not fit into a packet")
        is_warm = ts < warmup_until
        if count and not (start_ts <= ts <= start_ts + window_ns and len(body) + size <= room
                          and is_warm == warm and count < MAX_MESSAGES):
            flush()
        if not count:
            start_ts, warm = ts, is_warm
        body += len(m).to_bytes(2, "big")
        body += m
        count += 1
        next_seq += 1
    flush()
    out.write(record(0, next_seq, 0, END_COUNT, b"", 0))
    return {"messages": next_seq - 1, "packets": packets, "warm_up_packets": warm_packets,
            "backwards": backwards}


def keep(messages, wanted):
    for m in messages:
        locate = int.from_bytes(m[1:3], "big") if len(m) >= 3 else 0
        if locate == 0 or wanted(locate):
            yield m


def clock(text):
    parts = text.split(":")
    if len(parts) != 3 or not all(p.isdigit() for p in parts):
        raise argparse.ArgumentTypeError("write the time as HH:MM:SS")
    h, m, s = map(int, parts)
    if h > 24 or m > 59 or s > 59:
        raise argparse.ArgumentTypeError("write the time as HH:MM:SS")
    return (h * 3600 + m * 60 + s) * 1_000_000_000


def self_test():
    failures = []

    def check(name, got, want):
        if got != want:
            failures.append(name)
            print(f"FAIL {name}: got {got!r}, want {want!r}")

    check("file header", file_header(b"IRRTEST001"), bytes.fromhex(
        "4952 5250 4c41 5931 4952 5254 4553 5430 3031 0000 0000 0000 0000 0000 0000 0001"))
    body = bytes.fromhex("0013 44fffe00011f1aced9f0118000000000000001"
                         "0013 44000700001f1aced9f01200000000000003eb")
    check("record", record(0x1F1ACED9F011, 19, 0xC897F4B66E7000E3, 2, body, HASH_VALID), bytes.fromhex(
        "00001f1aced9f011 0000000000000013 c897f4b66e7000e3 0002 002a 0002 0000") + body)
    check("end record", record(0, 23, 0, END_COUNT, b"", 0), bytes.fromhex(
        "0000000000000000 0000000000000017 0000000000000000 ffff 0000 0000 0000"))

    # G1 by length and timestamp only (TESTING 5.1): grouping looks at nothing else.
    opening = 34_200_000_000_000
    lengths = [12, 39, 36, 36, 40, 36, 31, 36, 23, 35, 44, 31, 31, 23, 36, 19, 35, 36, 19, 19, 19, 12]
    stamps = [10_800_000_000_000, 10_800_000_001_000, *(opening + i for i in range(1, 20)),
              72_000_000_000_000]
    g1 = [b"\0" * 5 + ts.to_bytes(6, "big") + b"\0" * (n - 11) for n, ts in zip(lengths, stamps)]

    def groups(window, **extra):
        out = io.BytesIO()
        write_stream(g1, out, session=b"IRRTEST001", window_ns=window, max_payload=1400, **extra)
        data, at, found = out.getvalue(), 32, []
        while True:
            first, count, size, flags = (int.from_bytes(data[at + a:at + b], "big")
                                         for a, b in ((8, 16), (24, 26), (26, 28), (28, 30)))
            if count == END_COUNT:
                return found, first
            found.append((first, count, 20 + size, flags))
            at += 32 + size

    def plain(found):
        return [f[:3] for f in found[0]]

    check("G1, 2 ns", plain(groups(2)),
          [(1, 1, 34), (2, 1, 61), (3, 3, 138), (6, 3, 129), (9, 3, 128), (12, 3, 111),
           (15, 3, 116), (18, 3, 100), (21, 1, 41), (22, 1, 34)])
    check("G1, 1000 ns", plain(groups(1000)), [(1, 2, 75), (3, 19, 643), (22, 1, 34)])
    check("G1, warm-up ends inside a window",
          groups(1000, warmup_until=opening + 4)[0],
          [(1, 2, 75, 1), (3, 3, 138, 1), (6, 16, 525, 0), (22, 1, 34, 0)])
    check("G1, until", groups(1000, until=opening + 3), ([(1, 2, 75, 0), (3, 2, 96, 0)], 5))
    check("G1, limit", groups(1000, limit=4), ([(1, 2, 75, 0), (3, 2, 96, 0)], 5))

    for data, end, n in ((b"", "eof", 0), (b"\0\1x", "eof", 1), (b"\0\1x\0\0", "marker", 1),
                         (b"\0\1x\0", "truncated", 1), (b"\0\2x", "truncated", 0),
                         (b"\0\0x", "trailing", 0)):
        records = Records(io.BytesIO(data))
        check(f"records {data!r}", (len(list(records)), records.end), (n, end))
    print("self-test: " + ("FAILED" if failures else "ok"))
    return 1 if failures else 0


def run(args):
    if args.locate_mod is not None:
        mod = args.locate_mod
        def wanted(locate):
            return locate % mod == 1 % mod
    elif args.locates is not None:
        listed = frozenset(args.locates)
        def wanted(locate):
            return locate in listed
    else:
        wanted = None
    source = sys.stdin.buffer if args.input == "-" else open(args.input, "rb")
    records = Records(source)
    messages = keep(records, wanted) if wanted else iter(records)
    out = sys.stdout.buffer if args.out == "-" else open(args.out, "wb")
    hashlog = open(args.hashlog, "rb") if args.hashlog else None
    summary = {"session": args.session, "window_ns": args.window_ns, "max_payload": args.max_payload,
               "warmup_until_ns": args.warmup_until, "until_ns": args.until, "limit": args.limit,
               "locate_mod": args.locate_mod, "locates": args.locates, "hashlog": bool(hashlog)}
    try:
        if args.subset_only:
            written = 0
            for m in messages:
                out.write(len(m).to_bytes(2, "big") + m)
                written += 1
            out.write(b"\0\0")
            summary["messages"] = written
        else:
            summary.update(write_stream(
                messages, out, session=args.session.encode("ascii"), window_ns=args.window_ns,
                max_payload=args.max_payload, warmup_until=args.warmup_until, until=args.until,
                limit=args.limit, hashlog=hashlog))
        out.flush()
    finally:
        for f in (out, source, hashlog):
            if f is not None and f not in (sys.stdout.buffer, sys.stdin.buffer):
                f.close()
    summary["end"] = records.end or "stopped"
    print(json.dumps(summary), file=sys.stderr)
    return {"trailing": 3, "truncated": 4}.get(records.end, 0)


def main():
    p = argparse.ArgumentParser(description="Group BinaryFILE messages into packets; write a replay stream.")
    p.add_argument("--input", default="-", help="BinaryFILE (default: standard input)")
    p.add_argument("--out", default="-", help="replay stream (default: standard output)")
    p.add_argument("--hashlog", help="hash log of the same messages; gives the expected hashes")
    p.add_argument("--session", default="IRRSESSION")
    p.add_argument("--window-ns", type=int, default=1_000_000,
                   help="default 1000000, for correctness runs; latency runs use 500000")
    p.add_argument("--max-payload", type=int, default=1400)
    p.add_argument("--warmup-until", type=clock, default=0, metavar="HH:MM:SS")
    p.add_argument("--until", type=clock, metavar="HH:MM:SS")
    p.add_argument("--limit", type=int, help="stop after N messages")
    subset = p.add_mutually_exclusive_group()
    subset.add_argument("--locate-mod", type=int, metavar="M")
    subset.add_argument("--locates", type=lambda t: [int(x) for x in t.split(",")], metavar="LIST")
    p.add_argument("--subset-only", action="store_true",
                   help="write the kept messages as BinaryFILE records, not as a replay stream")
    p.add_argument("--self-test", action="store_true")
    args = p.parse_args()
    if args.self_test:
        return self_test()
    try:
        if len(args.session) != 10 or not args.session.isascii():
            raise Fail("--session must be 10 ASCII characters")
        if not PACKET_HEADER < args.max_payload <= 1400:
            raise Fail("--max-payload must be 21 to 1400")
        if args.window_ns < 0:
            raise Fail("--window-ns must not be negative")
        if args.limit is not None and args.limit < 0:
            raise Fail("--limit must not be negative")
        if args.locate_mod is not None and args.locate_mod < 1:
            raise Fail("--locate-mod must be at least 1")
        if args.subset_only and (args.hashlog or args.until is not None or args.limit is not None):
            raise Fail("--subset-only takes the whole day: no --hashlog, --until or --limit")
        return run(args)
    except (Fail, OSError) as e:
        print(f"make_replay: {e}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
