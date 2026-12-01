"""Counts the messages of a BinaryFILE stream by type and length (SPEC 3 and 15).

Reads only the two length bytes and the type byte of each record, so it shares nothing with the C++ parser.
Prints the lines of irr_count except the status line. Standard library only.

    gzip -dc data/20191230.BX_ITCH_50.gz | python3 tools/count_types.py [--limit N] [--stream-hash]

Exit codes as in SPEC 15: 0, 1 usage, 3 bytes after the end marker, 4 input ends inside a record.
"""

import argparse
import sys

FNV_START = 0xCBF29CE484222325
FNV_PRIME = 0x100000001B3
MASK = (1 << 64) - 1


def read_exactly(stream, n):
    """n bytes, or fewer at the end of the input. A pipe may give less than asked for."""
    parts = []
    while n > 0:
        part = stream.read(n)
        if not part:
            break
        parts.append(part)
        n -= len(part)
    return b"".join(parts)


def records(stream, limit):
    """Yields message bytes; the generator's return value is the reason for the end."""
    count = 0
    while True:
        if limit is not None and count >= limit:
            return "limit"
        head = read_exactly(stream, 2)
        if not head:
            return "eof"
        if len(head) < 2:
            return "truncated"
        length = head[0] * 256 + head[1]
        if length == 0:
            return "trailing" if stream.read(1) else "marker"
        body = read_exactly(stream, length)
        if len(body) < length:
            return "truncated"
        count += 1
        yield body


def fnv1a(data, h):
    for byte in data:
        h = ((h ^ byte) * FNV_PRIME) & MASK
    return h


def scan(stream, limit=None, stream_hash=False):
    counts = {}
    total = 0
    f = FNV_START
    reader = records(stream, limit)
    while True:
        try:
            body = next(reader)
        except StopIteration as stop:
            end = stop.value
            break
        total += 1
        key = (body[0], len(body))
        counts[key] = counts.get(key, 0) + 1
        if stream_hash:
            f = fnv1a(body, fnv1a(len(body).to_bytes(2, "big"), f))
    return end, total, counts, f


def main(argv=None, stdin=None, stdout=None):
    parser = argparse.ArgumentParser(description="Count BinaryFILE messages by type and length.")
    parser.add_argument("--limit", type=int, help="stop after this many messages")
    parser.add_argument("--stream-hash", action="store_true", help="also print F of SPEC 6.6 over the messages read")
    try:
        args = parser.parse_args(argv)
    except SystemExit as stop:
        return 1 if stop.code else 0
    if args.limit is not None and args.limit < 0:
        print("--limit must not be negative", file=sys.stderr)
        return 1
    out = stdout or sys.stdout
    end, total, counts, f = scan(stdin or sys.stdin.buffer, args.limit, args.stream_hash)
    # Bytes after the marker are an error; the stream itself ended at the marker.
    print(f"end={'marker' if end == 'trailing' else end}", file=out)
    print(f"messages={total}", file=out)
    for (kind, length), n in sorted(counts.items()):
        name = chr(kind) if 0x21 <= kind <= 0x7E else f"0x{kind:02x}"
        print(f"type {name} length {length} count {n}", file=out)
    if args.stream_hash:
        print(f"F={f:016x}", file=out)
    if end == "trailing":
        print("bytes after the end marker", file=sys.stderr)
    return {"trailing": 3, "truncated": 4}.get(end, 0)


if __name__ == "__main__":
    sys.exit(main())
