"""Finds the first message at which two hash logs differ (SPEC 6.7). Standard library only.

    python3 tools/first_diff.py build/cpp.hashlog build/java.hashlog

Prints one line. Exit code 0: identical; 2: they differ; 1: wrong usage or a file cannot be read.
"""

import argparse
import os
import sys

RECORD = 8
CHUNK = RECORD * 8192


def first_difference(a, b):
    """Returns (message, H in a, H in b), or None if equal. A log that ends early gives None as its H."""
    base = 0
    while True:
        x = a.read(CHUNK)
        y = b.read(CHUNK)
        if x != y:
            for off in range(0, max(len(x), len(y)), RECORD):
                p, q = x[off : off + RECORD], y[off : off + RECORD]
                if p != q:
                    return (
                        (base + off) // RECORD + 1,
                        p.hex() if len(p) == RECORD else None,
                        q.hex() if len(q) == RECORD else None,
                    )
        if not x:
            return None
        base += len(x)


def main(argv=None):
    parser = argparse.ArgumentParser(description="First message at which two hash logs differ.")
    parser.add_argument("first")
    parser.add_argument("second")
    try:
        args = parser.parse_args(argv)
    except SystemExit as stop:
        return 1 if stop.code else 0
    try:
        sizes = [os.path.getsize(p) for p in (args.first, args.second)]
        with open(args.first, "rb") as a, open(args.second, "rb") as b:
            found = first_difference(a, b)
    except OSError as error:
        print(error, file=sys.stderr)
        return 1
    for path, size in zip((args.first, args.second), sizes):
        if size % RECORD:
            print(f"warning: {path} has {size} bytes, not a multiple of {RECORD}", file=sys.stderr)
    if found is None:
        print(f"identical, {sizes[0] // RECORD} messages")
        return 0
    message, x, y = found
    print(f"first difference at message {message}: {x or 'end of log'} and {y or 'end of log'}; "
          f"messages {sizes[0] // RECORD} and {sizes[1] // RECORD}")
    return 2


if __name__ == "__main__":
    sys.exit(main())
