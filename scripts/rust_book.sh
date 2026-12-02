#!/usr/bin/env bash
# The Rust book against the C++ and Java books over the recorded day: one hash log per message from each, compared
# record by record. Local only: needs the data file, the mac-release (or linux-release) build and the Java build.
#
#   scripts/rust_book.sh [--out results/rust-book.json] [--keep-logs]
#
# Writes the commands, their times and the counts to the JSON file. The hash logs (233 MB each) are deleted unless
# --keep-logs is given. Exit code 0: all three agreed on every message. 2: something did not.
set -euo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")/.."
usage() { sed -n '2,9s/^# \{0,1\}//p' "${BASH_SOURCE[0]}"; }
die() { echo "rust_book: $*" >&2; exit 1; }
case $(uname -s) in Darwin) preset=mac-release ;; *) preset=linux-release ;; esac
data=data/20191230.BX_ITCH_50.gz out=results/rust-book.json keep=0
while [ $# -gt 0 ]; do
  case $1 in
    --out) [ $# -ge 2 ] || die "$1 needs a value"; out=$2; shift 2 ;;
    --keep-logs) keep=1; shift ;;
    -h|--help) usage; exit 0 ;;
    *) usage >&2; exit 1 ;;
  esac
done
[ -f "$data" ] || die "$data is not there: tools/fetch_data.py fetches it"
[ -x build/$preset/apps/irr_book ] || die "build the preset $preset first (cmake --preset $preset && cmake --build --preset $preset -j4)"
[ -f build/java/irr/Main.class ] || die "run scripts/java_build.sh first"
command -v cargo >/dev/null || die "cargo is not installed (https://rustup.rs)"
if command -v uv >/dev/null; then python="uv run --no-project --python 3.13 python"; else python=python3; fi

work=build/rust_book
mkdir -p "$work" "$(dirname "$out")"
commit=$(git rev-parse HEAD) tree=clean
[ -z "$(git status --porcelain -- . ':!results')" ] || tree=dirty
rust=rust/target/release
: >"$work/steps.tsv"
# step NAME COMMAND: runs it with bash, notes seconds and exit code
step() {
  local from to code=0
  echo "== $1: $2"
  from=$(date +%s)
  bash -o pipefail -c "$2" || code=$?
  to=$(date +%s)
  printf '%s\t%s\t%s\t%s\n' "$1" "$code" "$((to - from))" "$2" >>"$work/steps.tsv"
}
sha() { if command -v sha256sum >/dev/null; then sha256sum "$@"; else shasum -a 256 "$@"; fi; }
export -f sha

step rust_build "cargo build --release --locked --manifest-path rust/Cargo.toml -j4"
step rust_book "gzip -dc $data | $rust/irr_book_rs --hashlog $work/rust.hashlog > $work/rust.txt"
step cpp_book "gzip -dc $data | build/$preset/apps/irr_book --hashlog $work/cpp.hashlog > $work/cpp.txt"
step java_book "gzip -dc $data | java -Xmx3g -cp build/java irr.Main --hashlog $work/java.hashlog > $work/java.txt"
step rust_vs_java "$rust/hashcmp $work/rust.hashlog $work/java.hashlog | tee $work/vs_java.txt"
step rust_vs_cpp "$rust/hashcmp $work/rust.hashlog $work/cpp.hashlog | tee $work/vs_cpp.txt"
step cmp_rust_java "cmp $work/rust.hashlog $work/java.hashlog"
step cmp_rust_cpp "cmp $work/rust.hashlog $work/cpp.hashlog"
step lines_equal_java "diff $work/rust.txt $work/java.txt"
step lines_equal_cpp "diff <(grep -v '^referee' $work/cpp.txt) $work/rust.txt"
step hashlog_sha256 "sha $work/rust.hashlog $work/cpp.hashlog $work/java.hashlog > $work/sha.txt"
step data_sha256 "sha $data > $work/data_sha.txt"

rc=0
$python - "$work" "$out" "$preset" "$commit" "$tree" <<'PY' || rc=$?
import json, platform, sys
work, out, preset, commit, tree = sys.argv[1:]
def lines(name):
    with open(f"{work}/{name}", encoding="utf-8") as f:
        return f.read().splitlines()
def pairs(line):
    return dict(x.split("=", 1) for x in line.split() if "=" in x)
def first(lines_, start):
    return next((x for x in lines_ if x.startswith(start)), "")
steps = [dict(zip(("step", "exit_code", "seconds", "command"), x.split("\t"))) for x in lines("steps.tsv")]
for s in steps:
    s["exit_code"], s["seconds"] = int(s["exit_code"]), int(s["seconds"])
by = {s["step"]: s for s in steps}
rust = lines("rust.txt")
final = pairs(first(rust, "messages="))
vs_java, vs_cpp = pairs(lines("vs_java.txt")[0]), pairs(lines("vs_cpp.txt")[0])
sha = {x.split()[1].rsplit("/", 1)[-1].split(".")[0]: x.split()[0] for x in lines("sha.txt")}
ok = all(s["exit_code"] == 0 for s in steps)
result = {
    "what": "one historical Nasdaq BX day (2019-12-30) from Nasdaq's public sample files, offline: the Rust book against the C++ and Java books",
    "command": "scripts/rust_book.sh",
    "commit": commit, "tree": tree,
    "machine": {"system": platform.system(), "arch": platform.machine(), "environment": "results/env-" + ("mac" if platform.system() == "Darwin" else "linux") + ".json"},
    "preset": preset, "data_sha256": lines("data_sha.txt")[0].split()[0],
    "everything_agreed": ok,
    "messages_compared": int(vs_java["compared"]),
    "mismatches": {"rust_vs_java": int(vs_java["mismatches"]), "rust_vs_cpp": int(vs_cpp["mismatches"])},
    "compared_against_cpp": int(vs_cpp["compared"]),
    "first_mismatch": {"rust_vs_java": vs_java["first_mismatch"], "rust_vs_cpp": vs_cpp["first_mismatch"]},
    "lengths_equal": vs_java["lengths"] == "equal" and vs_cpp["lengths"] == "equal",
    "printed_lines_identical": {"java": by["lines_equal_java"]["exit_code"] == 0, "cpp": by["lines_equal_cpp"]["exit_code"] == 0},
    "final": {"end": first(rust, "end="), "messages": int(final["messages"]), "live": int(final["live"]),
              "H": final["H"], "K": final["K"], "V": final["V"]},
    "rejects": pairs(first(rust, "rejects")),
    "checkpoints": sum(x.startswith("checkpoint") for x in rust),
    "hash_log_sha256": sha,
    "steps": steps,
}
with open(out, "w", encoding="utf-8") as f:
    json.dump(result, f, indent=1)
    f.write("\n")
print(json.dumps({k: result[k] for k in ("commit", "tree", "everything_agreed", "messages_compared", "mismatches", "final")}, indent=1))
sys.exit(0 if ok else 2)
PY
[ "$keep" = 1 ] || find "$work" -name '*.hashlog' -delete
exit $rc
