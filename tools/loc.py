"""Counts code lines per module against the size guides of SPEC 1. Standard library only.

    python3 tools/loc.py [--check]

A line counts if it is not blank and not only a comment. The guides allow 25 percent in both directions;
with --check the exit code is 2 if a module that exists lies outside them. They are guides, not limits.
"""

import argparse
import glob
import os
import sys

MODULES = [
    ("ITCH parser", "C++", 260, ["core/include/irr/itch.hpp", "core/src/itch.cpp"]),
    ("MoldUDP64 decoder", "C++", 90, ["core/include/irr/mold.hpp", "core/src/mold.cpp"]),
    ("Arbiter", "C++", 190, ["core/include/irr/arbiter.hpp", "core/src/arbiter.cpp"]),
    ("Bounded queue", "C++", 80, ["core/include/irr/queue.hpp"]),
    ("Receiver", "C++", 180, ["core/include/irr/receiver.hpp", "core/src/receiver.cpp"]),
    ("Slow book and hashes", "C++", 200, ["core/include/irr/book.hpp", "core/src/book.cpp"]),
    ("Java book", "Java", 300, ["java/src/irr/*.java"]),
    ("Replay core, part 1", "C", 125, ["replay/irr_replay.h", "replay/packet.c", "replay/faults.c"]),
    ("Replay core, part 2", "C", 75, ["replay/schedule.c", "replay/reply.c"]),
]


def code_lines(text):
    """Lines with something other than white space and comments, for C, C++ and Java."""
    count = 0
    in_block = False
    for line in text.splitlines():
        has_code = False
        quote = ""
        i = 0
        while i < len(line):
            pair = line[i : i + 2]
            if in_block:
                if pair == "*/":
                    in_block = False
                    i += 1
            elif quote:
                has_code = True
                if line[i] == "\\":
                    i += 1
                elif line[i] == quote:
                    quote = ""
            elif pair == "//":
                break
            elif pair == "/*":
                in_block = True
                i += 1
            elif line[i] in "\"'":
                # a digit separator such as 1'000 is not a quote
                if not (line[i] == "'" and i > 0 and line[i - 1].isalnum()):
                    quote = line[i]
                has_code = True
            elif not line[i].isspace():
                has_code = True
            i += 1
        count += has_code
    return count


def main(argv=None, root=None, stdout=None):
    parser = argparse.ArgumentParser(description="Code lines per module against the size guides of SPEC 1.")
    parser.add_argument("--check", action="store_true", help="exit 2 if a module is outside its guide")
    try:
        args = parser.parse_args(argv)
    except SystemExit as stop:
        return 1 if stop.code else 0
    out = stdout or sys.stdout
    root = root or os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
    outside = 0
    totals = {}
    for name, language, guide, patterns in MODULES:
        files = sorted(f for p in patterns for f in glob.glob(os.path.join(root, p)))
        if not files:
            print(f"{name:22} {'absent':>6}  guide {guide}", file=out)
            continue
        lines = 0
        for path in files:
            with open(path, encoding="utf-8") as handle:
                lines += code_lines(handle.read())
        ok = guide * 0.75 <= lines <= guide * 1.25
        outside += not ok
        totals[language] = totals.get(language, 0) + lines
        print(f"{name:22} {lines:6}  guide {guide}, {guide * 3 // 4} to {guide * 5 // 4}"
              f"{'' if ok else '  OUTSIDE'}", file=out)
    print("total " + ", ".join(f"{language} {n}" for language, n in sorted(totals.items())), file=out)
    return 2 if args.check and outside else 0


if __name__ == "__main__":
    sys.exit(main())
