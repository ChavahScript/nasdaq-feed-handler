"""Writes fuzz/seeds/ from the constructed vectors of SPEC 5.4, 9.4 and TESTING 4.2, 5.1. Nothing else may go
in: never a byte of the recorded day (TESTING 7). Standard library only.

    python3 fuzz/make_seeds.py
"""

import os

HERE = os.path.dirname(os.path.abspath(__file__))
with open(os.path.join(HERE, "..", "tests", "data", "g1.hex"), encoding="ascii") as handle:
    G1 = [bytes.fromhex(line) for line in handle if line.strip()]

EXTRA = {
    "cross_trade": "51 00 07 00 02 1f 1a ce d9 f0 14 00 00 00 01 2a 05 f2 00 49 52 52 41 20 20 20 20 00 01 87 cc"
                   " 00 00 00 00 00 00 13 8e 43",
    "broken_trade": "42 00 07 00 02 1f 1a ce d9 f0 15 00 00 00 00 00 00 13 8a",
    "all_ones": "41 ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff ff 42 ff ff ff ff 5a 5a 5a 5a 5a 5a 5a 5a"
                " ff ff ff ff",
}
HEADER_ONLY = {"H": 25, "Y": 20, "L": 26, "V": 35, "W": 12, "K": 28, "J": 35, "h": 21, "I": 50, "N": 20, "O": 48}
HEARTBEAT = bytes.fromhex("49 52 52 54 45 53 54 30 30 31 00 00 00 00 00 00 00 17 00 00")
BOOK_TYPES = "AFECXDU"


def write(target, name, data):
    where = os.path.join(HERE, "seeds", target)
    os.makedirs(where, exist_ok=True)
    with open(os.path.join(where, name), "wb") as out:
        out.write(data)


def block(message):
    return len(message).to_bytes(2, "big") + message


def packet(first, messages):
    return HEARTBEAT[:10] + first.to_bytes(8, "big") + len(messages).to_bytes(2, "big") + b"".join(map(block, messages))


def itch():
    for n, message in enumerate(G1, 1):
        write("itch", f"g1_{n:02}_{chr(message[0])}", message)
    for name, text in EXTRA.items():
        write("itch", name, bytes.fromhex(text))
    for kind, length in HEADER_ONLY.items():
        name = kind if kind.isupper() else "lower_" + kind  # macOS file names do not differ by case
        write("itch", f"header_only_{name}", (kind.encode() + bytes(range(1, 11))).ljust(length, b" "))
    write("itch", "short_add", G1[2][:-1])
    write("itch", "bad_side", G1[2][:19] + b"b" + G1[2][20:])
    write("itch", "bad_printable", G1[7][:31] + b"y" + G1[7][32:])
    write("itch", "unknown_type", b"z" + bytes(11))


def mold():
    write("mold", "heartbeat", HEARTBEAT)
    write("mold", "end_of_session", HEARTBEAT[:18] + b"\xff\xff")
    data = packet(19, G1[18:20])
    write("mold", "data", data)
    write("mold", "truncated", data[:-1])
    write("mold", "trailing", data + b"\0")
    write("mold", "count_1", data[:19] + b"\1" + data[20:])
    write("mold", "count_3", data[:19] + b"\3" + data[20:])
    write("mold", "empty_block", packet(5, [b""]))
    write("mold", "highest_sequence", packet(2**64 - 1, [b"A"]))
    write("mold", "g1_whole", packet(1, G1))
    write("mold", "too_short", HEARTBEAT[:19])


# fuzz_arbiter: start byte, max_pending byte, then steps of 5 bytes. The sequence field is an offset from start - 2.
TICK, END, BEAT, DATA = 0, 3, 4, 5


def step(line, kind, seq=1, count=1, ms=0):
    return bytes([kind * 2 + line]) + (seq + 1).to_bytes(2, "big") + bytes([count - 1, ms])


def arbiter():
    a, b = 0, 1
    lists = {
        "s01_lossless": [step(a, DATA, 1, 3), step(b, DATA, 1, 3), step(a, DATA, 4, 2, 1), step(b, DATA, 4, 2)],
        "s03_repaired": [step(a, DATA, 1, 3), step(a, DATA, 6, 1, 1), step(b, DATA, 1, 3, 1), step(b, DATA, 4, 2, 1),
                         step(b, DATA, 6, 1, 1)],
        "s05_timeout": [step(b, DATA, 5, 8), step(a, DATA, 9, 2, 1), step(a, TICK, ms=48), step(a, TICK, ms=1),
                        step(a, DATA, 1, 4, 10)],
        "s06_partial": [step(a, DATA, 1, 3), step(b, DATA, 2, 4)],
        "s08_tail_loss": [step(a, DATA, 1, 2), step(a, BEAT, 10, 1, 1), step(a, TICK, ms=29), step(a, TICK, ms=21)],
        "s10_end_with_gap": [step(a, DATA, 1, 2), step(a, END, 5, 1, 1), step(b, DATA, 3, 1, 1), step(a, TICK, ms=50),
                             step(a, TICK, ms=49)],
        "s14_two_gaps": [step(a, DATA, 1, 1), step(a, DATA, 3, 1, 1), step(a, DATA, 5, 1, 1), step(b, DATA, 2, 1, 38),
                         step(a, TICK, ms=20), step(a, TICK, ms=30)],
        "s16_impossible_end": [step(a, DATA, 1, 5), step(a, END, 3), step(a, END, 6)],
        "s18_end_below_pending": [step(a, DATA, 1, 2), step(a, DATA, 10, 2), step(a, END, 5), step(a, TICK, ms=50),
                                  step(a, END, 12, 1, 10)],
        "s19_data_beyond_end": [step(a, DATA, 1, 2), step(a, END, 5), step(a, DATA, 7, 2, 1), step(a, TICK, ms=50)],
    }
    for name, steps in lists.items():
        write("arbiter", name, bytes([0, 8]) + b"".join(steps))
    write("arbiter", "s11_overflow", bytes([0, 3]) + b"".join(step(a, DATA, s, 1) for s in (1, 3, 4, 5, 6)))


# fuzz_book: a length byte, then the message. A byte below 224 stands for a book type by its place modulo 7.
def book_item(message):
    kind = chr(message[0])
    if kind in BOOK_TYPES:
        return bytes([BOOK_TYPES.index(kind)]) + message
    return bytes([224 + len(message)]) + message if len(message) < 32 else b""


def book():
    write("book", "g1", b"".join(map(book_item, G1)))
    for n in range(3, 22, 3):
        write("book", f"g1_first_{n:02}", b"".join(map(book_item, G1[:n])))
    write("book", "empty_and_short", bytes([224]) + bytes([226]) + b"D\0" + book_item(G1[2]))


if __name__ == "__main__":
    itch()
    mold()
    arbiter()
    book()
