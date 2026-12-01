"""Fetches the recorded day named in docs/DATA.md section 1, once and politely. Standard library only.

    python3 tools/fetch_data.py [--yes] [--check-only]

Asks before downloading unless --yes is given. One connection, resume, at most 3 retries with growing
pauses, and a stop on any status other than 200 or 206. Afterwards size, gzip CRC, uncompressed size and the
digests are checked and printed. The file is for local use only and is never committed.
"""

import argparse
import gzip
import hashlib
import os
import shutil
import sys
import time
import urllib.error
import urllib.request

URL = "https://emi.nasdaq.com/ITCH/Nasdaq%20BX%20ITCH/20191230.BX_ITCH_50.gz"
NAME = "20191230.BX_ITCH_50.gz"
SIZE = 390_561_039
ETAG = '"a4f6cd3799bfd51:0"'
GZIP_CRC = 0xD22430A2
UNCOMPRESSED = 862_946_629
FIRST_RECORD = (12, "S", "O")  # length, type, event code
MIN_FREE = 3 * 1024**3
USER_AGENT = "itch-replay-rig-fetch/1"
RETRIES = 3
PAUSES = (5, 20, 60)
CHUNK = 1 << 20


class Stop(Exception):
    """A reason not to go on. Never retried."""


def data_dir():
    return os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "data")


def open_url(request):
    return urllib.request.urlopen(request, timeout=60)


def transfer(part, opener, size, etag, report):
    """One request: continues `part` where it ends. Raises Stop or an OSError."""
    have = os.path.getsize(part) if os.path.exists(part) else 0
    if have > size:
        raise Stop(f"{part} has {have} bytes, more than the {size} expected; move it away and start again")
    if have == size:
        return
    request = urllib.request.Request(URL, headers={"User-Agent": USER_AGENT})
    if have:
        request.add_header("Range", f"bytes={have}-")
        request.add_header("If-Range", etag)
    try:
        response = opener(request)
    except urllib.error.HTTPError as error:
        raise Stop(f"the server answered {error.code}; stopping") from error
    with response:
        status = response.status
        if status not in (200, 206):
            raise Stop(f"the server answered {status}; stopping")
        got = response.headers.get("ETag")
        if got != etag:
            raise Stop(f"ETag is {got}, expected {etag}: the file on the server has changed")
        length = response.headers.get("Content-Length")
        expected = size - have if status == 206 else size
        if length is not None and int(length) != expected:
            raise Stop(f"Content-Length is {length}, expected {expected}")
        if status == 206:
            wanted = f"bytes {have}-{size - 1}/{size}"
            if response.headers.get("Content-Range") != wanted:
                raise Stop(f"Content-Range is {response.headers.get('Content-Range')}, expected {wanted}")
        else:
            have = 0  # the server sends the whole file
        with open(part, "ab" if status == 206 else "wb") as out:
            while block := response.read(CHUNK):
                out.write(block)
                have += len(block)
                if have > size:
                    raise Stop("the server sent more bytes than announced")
                report(have, size)
    if have != size:
        raise OSError(f"the connection ended at {have} of {size} bytes")


def download(part, opener=open_url, sleep=time.sleep, size=SIZE, etag=ETAG, report=lambda have, size: None):
    for attempt in range(RETRIES + 1):
        try:
            transfer(part, opener, size, etag, report)
            return
        except OSError as error:
            if attempt == RETRIES:
                raise Stop(f"{error}; gave up after {RETRIES} retries, run again to resume") from error
            print(f"{error}; next try in {PAUSES[attempt]} s", file=sys.stderr)
            sleep(PAUSES[attempt])


def verify(path, size=SIZE, crc=GZIP_CRC, uncompressed=UNCOMPRESSED, first=FIRST_RECORD, out=sys.stdout):
    """Prints every check; returns True if all hold."""
    ok = True

    def check(what, got, want):
        nonlocal ok
        good = got == want
        ok = ok and good
        print(f"{what}: {got} {'ok' if good else f'EXPECTED {want}'}", file=out)

    check("bytes", os.path.getsize(path), size)
    sha = hashlib.sha256()
    md5 = hashlib.md5(usedforsecurity=False)
    with open(path, "rb") as handle:
        while block := handle.read(CHUNK):
            sha.update(block)
            md5.update(block)
        if handle.tell() >= 8:
            handle.seek(-8, os.SEEK_END)
            trailer = handle.read(8)
            check("gzip trailer CRC-32", f"{int.from_bytes(trailer[:4], 'little'):08x}", f"{crc:08x}")
    print(f"sha256: {sha.hexdigest()}", file=out)
    print(f"md5: {md5.hexdigest()}", file=out)
    total = 0
    head = b""
    try:
        with gzip.open(path, "rb") as handle:  # the module compares CRC and length at the end of each member
            while block := handle.read(CHUNK):
                if len(head) < 14:
                    head += block[: 14 - len(head)]
                total += len(block)
        print("gzip test: ok", file=out)
    except (OSError, EOFError) as error:
        print(f"gzip test: FAILED, {error}", file=out)
        return False
    check("uncompressed bytes", total, uncompressed)
    if len(head) == 14:
        check("first record", (int.from_bytes(head[:2], "big"), chr(head[2]), chr(head[13])), first)
    else:
        check("first record", head.hex(), first)
    return ok


def confirmed(prompt):
    if not sys.stdin.isatty():
        print("standard input is no terminal: pass --yes to download", file=sys.stderr)
        return False
    return input(prompt).strip().lower() in ("y", "yes")


def progress(have, size):
    if sys.stderr.isatty():
        print(f"\r{have * 100 // size:3} %  {have} of {size} bytes", end="", file=sys.stderr, flush=True)


def main(argv=None):
    parser = argparse.ArgumentParser(description=f"Fetch {NAME} (391 MB) from Nasdaq's public sample directory.")
    parser.add_argument("--yes", action="store_true", help="do not ask before downloading")
    parser.add_argument("--check-only", action="store_true", help="check the file that is there; no network")
    parser.add_argument("--dir", default=data_dir(), help="where to put it (default: data/)")
    try:
        args = parser.parse_args(argv)
    except SystemExit as stop:
        return 1 if stop.code else 0
    path = os.path.join(args.dir, NAME)
    part = path + ".part.gz"  # also ignored by git
    if not os.path.exists(path):
        if args.check_only:
            print(f"{path} is not there", file=sys.stderr)
            return 1
        os.makedirs(args.dir, exist_ok=True)
        free = shutil.disk_usage(args.dir).free
        if free < MIN_FREE:
            print(f"{free} bytes free, {MIN_FREE} needed", file=sys.stderr)
            return 1
        print(f"{URL}\n{SIZE} bytes, for local use only, never to be redistributed (docs/DATA.md).")
        if not args.yes and not confirmed("Download it now? [y/N] "):
            print("not downloaded")
            return 1
        try:
            download(part, report=progress)
        except Stop as reason:
            print(f"\n{reason}", file=sys.stderr)
            return 1
        os.replace(part, path)
        print(file=sys.stderr)
    return 0 if verify(path) else 1


if __name__ == "__main__":
    sys.exit(main())
