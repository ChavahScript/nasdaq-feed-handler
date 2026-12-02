"""Changes the code by one edit at a time and shows which edits no unit test notices. Standard library only.

    python3 tools/mutants.py [--workers 2] [--preset mac-asan] [--only core/src/arbiter.cpp] [--out results/mutants.json]

Works on copies of the last commit, never in place. Each mutant is one changed operator or number, or one
removed statement, in a file of FILES; the tests of that file's module are built and run with ASan and UBSan.
A mutant is killed (a test fails or runs into its time limit), does not build, or survives. A survivor must be
listed with a reason in tests/mutants_accepted.tsv (a file, the text of the edit, why no test can or need see it).

Exit code 0: every survivor is listed. 2: one is not, or a listed one no longer survives. 1: wrong usage.
"""

import argparse
import collections
import glob
import json
import os
import platform
import queue
import re
import signal
import subprocess
import sys
import tempfile
import threading
import time

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
ACCEPTED = os.path.join(ROOT, "tests", "mutants_accepted.tsv")
FILES = {
    "core/src/itch.cpp": ["test_itch"],
    "core/src/mold.cpp": ["test_mold", "test_arbiter"],
    "core/src/arbiter.cpp": ["test_arbiter"],
    "core/src/book.cpp": ["test_book", "test_programs_book"],
    "core/include/irr/queue.hpp": ["test_queue", "test_queue_threads"],
    "replay/packet.c": ["test_replay"],
    "replay/faults.c": ["test_replay"],
    "replay/schedule.c": ["test_replay"],
    "replay/reply.c": ["test_replay"],
    "apps/binary_file.cpp": ["test_programs_book", "test_programs_count"],
    "apps/irr_book.cpp": ["test_programs_book"],
    "apps/irr_count.cpp": ["test_programs_count"],
}
# The receiver is built on Linux only (SPEC 2), and so are its tests.
if platform.system() == "Linux":
    FILES["core/src/receiver.cpp"] = ["test_receiver", "test_counting"]
# Text to look for and what to put in its place; None adds one to the number found.
EDITS = [
    (r"(?<=\s)<(?=\s)", "<="), (r"(?<=\s)<=(?=\s)", "<"), (r"(?<=\s)>(?=\s)", ">="), (r"(?<=\s)>=(?=\s)", ">"),
    (r"==", "!="), (r"!=", "=="), (r"&&", "||"), (r"\|\|", "&&"),
    (r"(?<=\s)\+(?=\s)", "-"), (r"(?<=\s)-(?=\s)", "+"), (r"\+=", "-="), (r"-=", "+="),
    (r"\breturn true\b", "return false"), (r"\breturn false\b", "return true"),
    (r"(?<=\s)\*(?=\s)", "+"), (r"(?<=\s)/(?=\s)", "*"), (r"(?<=\s)%(?=\s)", "/"),
    (r"(?<=\s)&(?=\s)", "|"), (r"(?<=\s)\^(?=\s)", "|"), (r"<<(?=\s)", ">>"), (r">>(?=\s)", "<<"),
    (r"\b(\d+)(?=[Uu;),\s\]])", None),
]
STATEMENT = re.compile(r"^(\s*)(\+\+[\w.\->\[\]:]+|[\w.\->\[\]:*]+\s*[+\-]?=\s*[^=].*|[\w.\->:]+\(.*\));\s*$")
# Printed text and compile-time checks are not behaviour that a unit test could see.
SKIP = ("template", "static_assert", "printf", "fputs", "perror", "complain(", "fail(")


def code_parts(text):
    """The lines of a file with comments blanked out; the rest keeps its place."""
    lines, in_block = [], False
    for line in text.split("\n"):
        out, i = "", 0
        while i < len(line):
            if in_block:
                end = line.find("*/", i)
                stop = len(line) if end < 0 else end + 2
                out += " " * (stop - i)
                in_block, i = end < 0, stop
            elif line.startswith("//", i):
                break
            elif line.startswith("/*", i):
                in_block = True
            else:
                out += line[i]
                i += 1
        lines.append(out.rstrip())
    return lines


def mutants_of(path):
    with open(os.path.join(ROOT, path), encoding="utf-8") as handle:
        for number, code in enumerate(code_parts(handle.read())):
            if not code.strip() or code.lstrip().startswith("#") or any(word in code for word in SKIP):
                continue
            for pattern, new in EDITS:
                for found in re.finditer(pattern, code):
                    text = str(int(found.group(1)) + 1) if new is None else new
                    yield number, code, code[: found.start()] + text + code[found.end():]
            statement = STATEMENT.match(code)
            if statement:
                yield number, code, statement.group(1) + ";"


def run(command, cwd, timeout):
    """The exit code, or None after the time limit. The limit ends the whole group: a test starts programs of
    its own, and one of those may be what never ends."""
    process = subprocess.Popen(command, cwd=cwd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, start_new_session=True)
    try:
        return process.wait(timeout)
    except subprocess.TimeoutExpired:
        os.killpg(process.pid, signal.SIGKILL)
        process.wait()
        return None


class Copy:
    """One copy of the last commit with its own build directory."""

    def __init__(self, preset, where):
        self.where, self.build = where, os.path.join(where, "build", preset)
        archive = subprocess.run(["git", "-C", ROOT, "archive", "HEAD"], check=True, capture_output=True).stdout
        subprocess.run(["tar", "-x", "-C", where], input=archive, check=True)
        have = glob.glob(os.path.join(ROOT, "build", "*", "_deps", "googletest-src"))
        reuse = ["-DFETCHCONTENT_SOURCE_DIR_GOOGLETEST=" + os.path.abspath(have[0])] if have else []
        subprocess.run(["cmake", "--preset", preset, *reuse], cwd=where, check=True, stdout=subprocess.DEVNULL)
        subprocess.run(["cmake", "--build", self.build, "-j2"], cwd=where, check=True, stdout=subprocess.DEVNULL)
        self.limit = {}
        for test in sorted({test for tests in FILES.values() for test in tests}):
            start = time.monotonic()
            if self.test(test, 600) != 0:
                raise SystemExit(f"mutants: {test} fails without a mutant")
            self.limit[test] = max(60.0, 10 * (time.monotonic() - start))

    def test(self, name, limit):
        return run([os.path.join(self.build, "tests", name), "--gtest_brief=1", "--gtest_fail_fast"], self.where, limit)

    def result(self, path, number, code, changed):
        source = os.path.join(self.where, path)
        with open(source, encoding="utf-8") as handle:
            original = handle.read()
        lines = original.split("\n")
        lines[number] = changed
        try:
            with open(source, "w", encoding="utf-8") as handle:
                handle.write("\n".join(lines))
            if run(["cmake", "--build", self.build, "-j1", "--target", *FILES[path]], self.where, 600) != 0:
                return "does not build"
            for test in FILES[path]:
                code = self.test(test, self.limit[test])
                if code is None:
                    return "killed by the time limit"
                if code != 0:
                    return "killed"
            return "survived"
        finally:
            with open(source, "w", encoding="utf-8") as handle:
                handle.write(original)


def edit_text(code, changed):
    return f"{code.strip()} => {changed.strip()}"


def accepted():
    table = {}
    with open(ACCEPTED, encoding="utf-8") as handle:
        for line in handle:
            if line.strip() and not line.startswith("#"):
                path, text, reason = line.rstrip("\n").split("\t")
                table[path, text] = reason
    return table


def stale_entries(known, survivors, ran):
    """Accepted survivors of the files this run mutated that no longer survive. A file that was not mutated,
    because of --only or because it is built on another system, has no stale entries."""
    return sorted(key for key in known if key not in survivors and key[0] in ran)


def main(argv=None):
    parser = argparse.ArgumentParser(description="One-edit mutants against the unit tests.")
    parser.add_argument("--workers", type=int, default=2)
    parser.add_argument("--preset", default="mac-asan" if platform.system() == "Darwin" else "linux-asan")
    parser.add_argument("--only", action="append", choices=sorted(FILES))
    parser.add_argument("--out")
    parser.add_argument("--list", action="store_true", help="print the mutants and stop")
    try:
        args = parser.parse_args(argv)
    except SystemExit as stop:
        return 1 if stop.code else 0
    work = queue.Queue()
    for path in args.only or FILES:
        for number, code, changed in mutants_of(path):
            work.put((path, number, code, changed))
    total = work.qsize()
    print(f"{total} mutants", flush=True)
    if args.list:
        while not work.empty():
            path, number, code, changed = work.get()
            print(f"{path}:{number + 1}\t{edit_text(code, changed)}")
        return 0

    known, results, lock, failed = accepted(), [], threading.Lock(), []

    def worker():
        try:
            with tempfile.TemporaryDirectory(prefix="irr_mutants_") as where:
                copy = Copy(args.preset, where)
                while True:
                    try:
                        path, number, code, changed = work.get_nowait()
                    except queue.Empty:
                        return
                    outcome = copy.result(path, number, code, changed)
                    with lock:
                        results.append((path, number + 1, edit_text(code, changed), outcome))
                        if outcome == "survived" and (path, edit_text(code, changed)) not in known:
                            print(f"SURVIVED {path}:{number + 1}\t{edit_text(code, changed)}", flush=True)
        except BaseException as error:  # a worker that dies must not look like a worker that finished
            failed.append(error)
            raise

    threads = [threading.Thread(target=worker) for _ in range(args.workers)]
    for thread in threads:
        thread.start()
    for thread in threads:
        thread.join()
    if failed or len(results) != total:
        print(f"mutants: only {len(results)} of {total} were run", file=sys.stderr)
        return 2

    survivors = {(path, text) for path, _, text, outcome in results if outcome == "survived"}
    unlisted = sorted(survivors - set(known))
    stale = stale_entries(known, survivors, args.only or list(FILES))
    counts = collections.Counter(outcome for *_, outcome in results)
    by_file = {path: dict(collections.Counter(o for p, _, _, o in results if p == path)) for path in dict.fromkeys(r[0] for r in results)}
    print(dict(counts))
    for path, text in unlisted:
        print(f"NOT LISTED {path}\t{text}")
    for path, text in stale:
        print(f"NO LONGER SURVIVES {path}\t{text}")
    if args.out:
        commit = subprocess.run(["git", "-C", ROOT, "rev-parse", "HEAD"], capture_output=True, text=True, check=True).stdout.strip()
        report = {"what": "one-edit mutants against the unit tests, with ASan and UBSan", "commit": commit,
                  "command": "tools/mutants.py --out results/mutants.json", "preset": args.preset, "mutants": total,
                  "outcomes": dict(counts), "by_file": by_file, "survivors_with_a_reason": len(survivors & set(known)),
                  "survivors_without_a_reason": len(unlisted),
                  "survivors": [{"file": p, "edit": t, "reason": known.get((p, t))} for p, t in sorted(survivors)]}
        os.makedirs(os.path.dirname(os.path.abspath(args.out)), exist_ok=True)
        with open(args.out, "w", encoding="utf-8") as handle:
            json.dump(report, handle, indent=1)
            handle.write("\n")
    return 2 if unlisted or stale else 0


if __name__ == "__main__":
    sys.exit(main())
