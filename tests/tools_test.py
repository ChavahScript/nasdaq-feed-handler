"""Tests of the Python tools. No network, no data file."""

import contextlib
import gzip
import http.client
import importlib.util
import io
import os
import subprocess
import sys
import tempfile
import unittest
import urllib.error

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")


def load(name):
    spec = importlib.util.spec_from_file_location(name, os.path.join(ROOT, "tools", name + ".py"))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


count_types = load("count_types")
first_diff = load("first_diff")
tape_volume = load("tape_volume")
loc = load("loc")
fetch_data = load("fetch_data")
mutants = load("mutants")

with open(os.path.join(ROOT, "tests", "data", "g1.hex"), encoding="ascii") as _handle:
    G1 = [bytes.fromhex(line) for line in _handle if line.strip()]


def record(message):
    return len(message).to_bytes(2, "big") + message


def binary(messages):
    return b"".join(record(m) for m in messages)


class Pipe(io.RawIOBase):
    """Gives at most one byte for each read, like a slow pipe."""

    def __init__(self, data):
        super().__init__()
        self.data = io.BytesIO(data)

    def read(self, n=-1):
        return self.data.read(min(n, 1) if n >= 0 else 1)


class CountTypes(unittest.TestCase):
    def run_tool(self, data, *args):
        out = io.StringIO()
        with contextlib.redirect_stderr(io.StringIO()):
            code = count_types.main(list(args), io.BytesIO(data), out)
        return code, out.getvalue().splitlines()

    def test_g1(self):  # SPEC 15; F of TESTING 5.3, message 22
        code, lines = self.run_tool(binary(G1), "--stream-hash")
        self.assertEqual(code, 0)
        self.assertEqual(lines[:2], ["end=eof", "messages=22"])
        self.assertEqual(
            lines[2:-1],
            [f"type {t} length {n} count {c}" for t, n, c in (
                ("A", 36, 5), ("C", 36, 1), ("D", 19, 4), ("E", 31, 3), ("F", 40, 1), ("P", 44, 1),
                ("R", 39, 1), ("S", 12, 2), ("U", 35, 2), ("X", 23, 2))],
        )
        self.assertTrue(lines[-1].endswith("0c77464f18faff7a"), lines[-1])

    def test_stream_hash_of_prefixes(self):  # TESTING 5.3
        want = {1: "fa159e1c5c8e37f1", 2: "c7258d11edf44322", 10: "e4713ed67714be87", 21: "71cfab8bd4f4d53e"}
        for n, f in want.items():
            code, lines = self.run_tool(binary(G1), "--stream-hash", "--limit", str(n))
            self.assertEqual((code, lines[0], lines[1]), (0, "end=limit", f"messages={n}"))
            self.assertTrue(lines[-1].endswith(f))

    def test_ends(self):  # SPEC 3
        good = binary(G1[:2])
        for data, code, end in (
            (good, 0, "eof"), (good + b"\0\0", 0, "marker"), (good + b"\0", 4, "truncated"),
            (good[:-1], 4, "truncated"), (good + b"\0\5", 4, "truncated"), (good + b"\0\0x", 3, "marker"), (b"", 0, "eof"),
        ):
            got = self.run_tool(data)
            self.assertEqual((got[0], got[1][0]), (code, "end=" + end), data[-3:])

    def test_short_reads(self):
        end, total, _, f = count_types.scan(Pipe(binary(G1)), None, True)
        self.assertEqual((end, total, f), ("eof", 22, 0x0C77464F18FAFF7A))

    def test_usage(self):
        self.assertEqual(self.run_tool(b"", "--nope")[0], 1)
        self.assertEqual(self.run_tool(b"", "--limit", "-1")[0], 1)

    @unittest.skipUnless(os.environ.get("IRR_COUNT"), "IRR_COUNT names no program")
    def test_same_lines_as_irr_count(self):  # the comparison of T1.25, on constructed records
        files = [binary(G1), binary(G1) + b"\0\0", binary(G1)[:-3], b"",
                 binary([b"D", b"D\0", b"h123", b"A" * 300, b"z", G1[2]])]
        for data in files:
            for args in ([], ["--limit", "5"]):
                done = subprocess.run([os.environ["IRR_COUNT"], *args], input=data, capture_output=True, check=False)
                lines = [x for x in done.stdout.decode().splitlines() if not x.startswith("status ")]
                code, mine = self.run_tool(data, *args)
                self.assertEqual(lines, mine)
                if code:
                    self.assertEqual(done.returncode, code)


class FirstDiff(unittest.TestCase):
    def run_tool(self, a, b):
        with tempfile.TemporaryDirectory() as where:
            paths = [os.path.join(where, x) for x in "ab"]
            for path, data in zip(paths, (a, b)):
                with open(path, "wb") as handle:
                    handle.write(data)
            out = io.StringIO()
            with contextlib.redirect_stdout(out), contextlib.redirect_stderr(io.StringIO()):
                code = first_diff.main(paths)
        return code, out.getvalue()

    def test_equal(self):
        self.assertEqual(self.run_tool(b"12345678" * 3, b"12345678" * 3), (0, "identical, 3 messages\n"))

    def test_every_position(self):  # SPEC 6.7: byte b belongs to message (b - 1) div 8 + 1
        base = bytes(range(256)) * 600  # more than one chunk
        for byte in (0, 7, 8, 65535, 65536, 65543, len(base) - 1):
            other = bytearray(base)
            other[byte] ^= 1
            code, text = self.run_tool(base, bytes(other))
            self.assertEqual(code, 2)
            self.assertIn(f"message {byte // 8 + 1}:", text)

    def test_prefix(self):
        code, text = self.run_tool(b"12345678" * 2, b"12345678" * 3)
        self.assertEqual(code, 2)
        self.assertIn("message 3: end of log and 3132333435363738", text)

    def test_missing_file(self):
        with contextlib.redirect_stderr(io.StringIO()):
            self.assertEqual(first_diff.main(["/no/such", "/no/such"]), 1)


def itch(kind, locate, tail):
    return kind.encode() + locate.to_bytes(2, "big") + bytes(8) + tail


def be(value, width):
    return value.to_bytes(width, "big")


def directory(locate, category, authenticity="P"):
    tail = b"IRRA    " + category.encode() + b" " + be(100, 4) + b"NCZ " + authenticity.encode() + b" 1NN" + bytes(4) + b"N"
    return itch("R", locate, tail)


class TapeVolume(unittest.TestCase):
    def test_rules(self):  # TESTING 9, O3
        execute = lambda loc_, n, m: itch("E", loc_, be(1, 8) + be(n, 4) + be(m, 8))
        priced = lambda loc_, n, m, p: itch("C", loc_, be(1, 8) + be(n, 4) + be(m, 8) + p + be(5, 4))
        trade = lambda loc_, n, m: itch("P", loc_, bytes(8) + b"B" + be(n, 4) + b"IRRA    " + be(5, 4) + be(m, 8))
        cross = lambda loc_, n, m: itch("Q", loc_, be(n, 8) + b"IRRA    " + be(5, 4) + be(m, 8) + b"O")
        broken = lambda loc_, m: itch("B", loc_, be(m, 8))
        messages = [
            directory(1, "N"), directory(2, "P"), directory(3, "Q"), directory(4, "G", "T"), directory(5, "V"),
            execute(1, 100, 1), execute(2, 10, 2), priced(3, 7, 3, b"Y"), priced(3, 1000, 4, b"N"),
            trade(5, 40, 5), cross(3, 5_000_000_000, 6), execute(4, 9999, 7), execute(1, 33, 8), broken(1, 8),
            broken(1, 77),
        ]
        for m, size in zip(messages, [39] * 5):
            self.assertEqual(len(m), size)
        out = io.StringIO()
        self.assertEqual(tape_volume.main(["--no-reference"], io.BytesIO(binary(messages)), out), 0)
        text = out.getvalue()
        self.assertIn("shares tape A total=100 E=100 C=0 P=0 Q=0\n", text)
        self.assertIn("shares tape B total=50 E=10 C=0 P=40 Q=0\n", text)
        self.assertIn("shares tape C total=5000000007 E=0 C=7 P=0 Q=5000000000\n", text)
        self.assertIn("trades tape A total=1 ", text)
        self.assertIn("trades all total=5\n", text)
        self.assertIn("note 1 x B that names no counted execution", text)
        self.assertNotIn("9999", text)

    def test_g1_and_reference(self):  # G1: E 200 and 300 and 10 (the tool keeps no book), C 50, P 25, tape A
        out = io.StringIO()
        self.assertEqual(tape_volume.main([], io.BytesIO(binary(G1)), out), 0)
        self.assertIn("shares tape A total=585 E=510 C=50 P=25 Q=0 cboe=35311644 difference=-35311059", out.getvalue())
        self.assertIn("trades all total=5 cboe=715897", out.getvalue())
        # Dollars: 200 and 300 shares of order 1001 at 10.0000, C 50 at 10.0400, P 25 at 10.0300; message 13
        # executes an order that does not exist.
        self.assertIn("dollars tape A total=5752.7500 E=5000.0000 C=502.0000 P=250.7500 Q=0.0000 cboe=", out.getvalue())
        self.assertIn("note 1 x E of an unknown order, counted as 0 dollars", out.getvalue())

    def test_dollars_of_a_replaced_order(self):  # the price of the last U, and B takes the dollars back
        add = itch("A", 1, be(1, 8) + b"B" + be(100, 4) + b"IRRA    " + be(100_000, 4))
        replace = itch("U", 1, be(1, 8) + be(2, 8) + be(100, 4) + be(123_456, 4))
        execute = lambda ref, n, m: itch("E", 1, be(ref, 8) + be(n, 4) + be(m, 8))
        out = io.StringIO()
        messages = [directory(1, "P"), add, execute(1, 3, 1), replace, execute(2, 5, 2), execute(2, 7, 3),
                    itch("B", 1, be(3, 8)), itch("D", 1, be(2, 8)), execute(2, 1, 4)]
        self.assertEqual(tape_volume.main(["--no-reference"], io.BytesIO(binary(messages)), out), 0)
        self.assertIn("dollars tape B total=91.7280 E=91.7280 ", out.getvalue())  # 3 x 10.0000 + 5 x 12.3456
        self.assertIn("note 1 x E of an unknown order", out.getvalue())

    def test_reference_totals(self):  # the table of TESTING 9 adds up
        self.assertEqual(sum(tape_volume.CBOE_SHARES.values()), 74_520_612)
        self.assertEqual(sum(tape_volume.CBOE_TRADES.values()), 715_897)
        self.assertEqual(sum(tape_volume.CBOE_NOTIONAL.values()), 31_815_337_959_003)

    def test_truncated(self):
        with contextlib.redirect_stderr(io.StringIO()):
            self.assertEqual(tape_volume.main([], io.BytesIO(binary(G1)[:-1]), io.StringIO()), 4)


class Loc(unittest.TestCase):
    def test_counting(self):  # SPEC 1: not blank and not only a comment
        text = """// only a comment

int a;  // code and comment
/* block
   int hidden;
*/ int b;
const char* s = "// not a comment";  /* x */
/* one */ /* two */
char c = '"'; int d = 1'000;
"""
        self.assertEqual(loc.code_lines(text), 4)

    def test_runs(self):
        out = io.StringIO()
        self.assertEqual(loc.main([], stdout=out), 0)
        self.assertIn("ITCH parser", out.getvalue())


class Mutants(unittest.TestCase):
    def test_accepted_entries_of_files_not_mutated_are_not_stale(self):
        # The receiver is mutated on Linux only; its accepted survivors must not fail a run on a Mac.
        known = {("core/src/receiver.cpp", "a => b"): "why", ("core/src/mold.cpp", "c => d"): "why"}
        self.assertEqual(mutants.stale_entries(known, set(), ["core/src/mold.cpp"]), [("core/src/mold.cpp", "c => d")])
        self.assertEqual(mutants.stale_entries(known, {("core/src/mold.cpp", "c => d")}, ["core/src/mold.cpp"]), [])
        self.assertEqual(mutants.stale_entries(known, set(), ["core/src/receiver.cpp", "core/src/mold.cpp"]),
                         [("core/src/mold.cpp", "c => d"), ("core/src/receiver.cpp", "a => b")])


class FakeResponse(io.BytesIO):
    def __init__(self, status, headers, body, break_after=None):
        super().__init__(body if break_after is None else body[:break_after])
        self.status = status
        self.headers = http.client.HTTPMessage()
        for key, value in headers.items():
            self.headers[key] = value


class FetchData(unittest.TestCase):
    ETAG = '"tag"'

    def setUp(self):
        self.where = tempfile.TemporaryDirectory()
        self.addCleanup(self.where.cleanup)
        self.part = os.path.join(self.where.name, "x.part.gz")
        self.body = bytes(range(256)) * 20
        self.requests = []
        self.pauses = []

    def serve(self, *answers):
        queue = list(answers)

        def opener(request):
            self.requests.append(request)
            answer = queue.pop(0)
            if isinstance(answer, Exception):
                raise answer
            return answer

        return opener

    def full(self, break_after=None, etag=None):
        headers = {"ETag": etag or self.ETAG, "Content-Length": str(len(self.body))}
        return FakeResponse(200, headers, self.body, break_after)

    def rest(self, start, **change):
        n = len(self.body)
        headers = {"ETag": self.ETAG, "Content-Length": str(n - start), "Content-Range": f"bytes {start}-{n - 1}/{n}"}
        headers.update(change)
        return FakeResponse(206, headers, self.body[start:])

    def get(self, opener):
        with contextlib.redirect_stderr(io.StringIO()):
            fetch_data.download(self.part, opener, self.pauses.append, len(self.body), self.ETAG)
        with open(self.part, "rb") as handle:
            return handle.read()

    def test_whole(self):
        self.assertEqual(self.get(self.serve(self.full())), self.body)
        self.assertEqual(self.pauses, [])
        agent = self.requests[0].get_header("User-agent")
        self.assertNotIn("@", agent)

    def test_resume_after_a_broken_connection(self):
        self.assertEqual(self.get(self.serve(self.full(1000), self.rest(1000))), self.body)
        self.assertEqual(self.requests[1].get_header("Range"), "bytes=1000-")
        self.assertEqual(self.requests[1].get_header("If-range"), self.ETAG)
        self.assertEqual(self.pauses, [5])

    def test_server_without_ranges_starts_again(self):
        self.assertEqual(self.get(self.serve(self.full(1000), self.full())), self.body)

    def test_stops_on_other_status(self):
        for code in (301, 403, 404, 416, 429, 500, 503):
            error = urllib.error.HTTPError(fetch_data.URL, code, "no", http.client.HTTPMessage(), io.BytesIO())
            with self.assertRaises(fetch_data.Stop):
                self.get(self.serve(error))
            self.assertEqual(self.pauses, [])

    def test_stops_on_changed_file(self):
        with self.assertRaises(fetch_data.Stop):
            self.get(self.serve(self.full(etag='"other"')))
        with self.assertRaises(fetch_data.Stop):
            self.get(self.serve(self.full(1000), self.rest(1000, **{"Content-Range": "bytes 0-9/10"})))

    def test_gives_up(self):
        broken = [self.full(10)] + [OSError("gone")] * 3
        with self.assertRaises(fetch_data.Stop):
            self.get(self.serve(*broken))
        self.assertEqual(self.pauses, [5, 20, 60])

    def test_verify(self):
        path = os.path.join(self.where.name, "day.gz")
        raw = record(G1[0]) + bytes(1000)
        with open(path, "wb") as handle:
            handle.write(gzip.compress(raw))
        with open(path, "rb") as handle:
            data = handle.read()
        crc = int.from_bytes(data[-8:-4], "little")
        out = io.StringIO()
        self.assertTrue(fetch_data.verify(path, len(data), crc, len(raw), (12, "S", "O"), out), out.getvalue())
        self.assertFalse(fetch_data.verify(path, len(data) + 1, crc, len(raw), (12, "S", "O"), out))
        self.assertFalse(fetch_data.verify(path, len(data), crc ^ 1, len(raw), (12, "S", "O"), out))
        self.assertFalse(fetch_data.verify(path, len(data), crc, len(raw) + 1, (12, "S", "O"), out))
        with open(path, "wb") as handle:
            handle.write(data[:-20] + bytes([data[-20] ^ 1]) + data[-19:])
        self.assertFalse(fetch_data.verify(path, len(data), crc, len(raw), (12, "S", "O"), out))

    def test_never_downloads_without_consent(self):
        with contextlib.redirect_stderr(io.StringIO()), contextlib.redirect_stdout(io.StringIO()):
            old, sys.stdin = sys.stdin, io.StringIO("y\n")
            try:
                self.assertEqual(fetch_data.main(["--dir", self.where.name]), 1)
            finally:
                sys.stdin = old
            self.assertEqual(fetch_data.main(["--check-only", "--dir", self.where.name]), 1)
        self.assertEqual(os.listdir(self.where.name), [])


class Replay(unittest.TestCase):
    def run_tool(self, name, *args):
        return subprocess.run([sys.executable, "-B", os.path.join(ROOT, "tools", name), *args], capture_output=True, text=True)

    def test_vectors(self):  # SPEC 14.1, 14.4, 14.8 and TESTING 10
        for name in ("make_replay.py", "predict_faults.py"):
            done = self.run_tool(name, "--self-test")
            self.assertEqual(done.returncode, 0, done.stdout + done.stderr)

    def test_survivors(self):  # SPEC 14.4: 8 31 52 ... are dropped on A, 31 34 ... on B, so only 31 on both
        messages = [bytes([0x53, i]) for i in range(41)]
        body = [record(m) for m in messages]
        head = b"IRRPLAY1IRRTEST001" + bytes(6) + (1).to_bytes(8, "big")
        stream = head + b"".join(
            bytes(8) + (i + 1).to_bytes(8, "big") + bytes(8) + (1).to_bytes(2, "big") + len(b).to_bytes(2, "big") + bytes(4) + b
            for i, b in enumerate(body))
        stream += bytes(8) + (42).to_bytes(8, "big") + bytes(8) + b"\xff\xff" + bytes(6)
        with tempfile.TemporaryDirectory() as where:
            source, left = os.path.join(where, "x.rpl"), os.path.join(where, "left")
            with open(source, "wb") as handle:
                handle.write(stream)
            rates = ("--seed", "42", "--drop-a", "50000", "--drop-b", "50000", "--input", source, "--survivors", left)
            for extra, expected in (((), body[:31] + body[32:]), (("--disjoint",), body)):
                done = self.run_tool("predict_faults.py", *rates, *extra)
                self.assertEqual(done.returncode, 0, done.stderr)
                with open(left, "rb") as handle:
                    self.assertEqual(handle.read(), b"".join(expected))
            self.assertEqual(self.run_tool("predict_faults.py", "--packets", "5", "--survivors", left).returncode, 2)


if __name__ == "__main__":
    unittest.main()
