#!/usr/bin/env bash
# The recorded day offline (MEASUREMENT 3 and 5, T1.25, T1.26, T3.37, T3.40): counts, both books after every
# message, volume by tape. Local only: needs the data file and the release and Java builds.
#
#   scripts/whole_day.sh [--out results/day-offline.json] [--keep-logs]
#
# Prints every check and writes them, with the commands and their times, to the JSON file. The hash logs
# (233 MB each) are deleted unless --keep-logs is given. Exit code 0: everything agreed. 2: something did not.
set -euo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")/.."
usage() { sed -n '2,8s/^# \{0,1\}//p' "${BASH_SOURCE[0]}"; }
die() { echo "whole_day: $*" >&2; exit 1; }
case $(uname -s) in Darwin) preset=mac-release ;; *) preset=linux-release ;; esac
data=data/20191230.BX_ITCH_50.gz out=results/day-offline.json keep=0
while [ $# -gt 0 ]; do
  case $1 in
    --out) [ $# -ge 2 ] || die "$1 needs a value"; out=$2; shift 2 ;;
    --keep-logs) keep=1; shift ;;
    -h|--help) usage; exit 0 ;;
    *) usage >&2; exit 1 ;;
  esac
done
[ -f "$data" ] || die "$data is not there: tools/fetch_data.py fetches it"
[ -x build/$preset/apps/irr_book ] || die "build the preset $preset first"
[ -f build/java/irr/Main.class ] || die "run scripts/java_build.sh first"
if command -v uv >/dev/null; then python="uv run --no-project --python 3.13 python"; else python=python3; fi

work=build/whole_day
mkdir -p "$work" "$(dirname "$out")"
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

step irr_count "gzip -dc $data | build/$preset/apps/irr_count > $work/irr_count.txt"
step count_types "gzip -dc $data | $python tools/count_types.py > $work/count_types.txt"
step counts_equal "diff <(grep -v '^status' $work/irr_count.txt) $work/count_types.txt"
step counts_1m "gzip -dc $data 2>/dev/null | build/$preset/apps/irr_count --limit 1000000 | grep -v '^status' > $work/c1.txt; gzip -dc $data 2>/dev/null | $python tools/count_types.py --limit 1000000 > $work/c2.txt; diff $work/c1.txt $work/c2.txt"
step cpp_book "gzip -dc $data | build/$preset/apps/irr_book --hashlog build/cpp.hashlog > $work/cpp.txt"
step java_book "gzip -dc $data | java -Xmx3g -cp build/java irr.Main --hashlog build/java.hashlog > $work/java.txt"
step hashlogs_equal "cmp build/cpp.hashlog build/java.hashlog"
step lines_equal "diff <(grep -v '^referee' $work/cpp.txt) $work/java.txt"
step hashlog_sha256 "sha build/cpp.hashlog build/java.hashlog > $work/sha.txt"
step tape_volume "gzip -dc $data | $python tools/tape_volume.py > $work/tape.txt"
step data_sha256 "sha $data > $work/data_sha.txt"

$python - "$work" "$out" "$preset" <<'PY'
import json, os, platform, subprocess, sys
work, out, preset = sys.argv[1:]
def lines(name):
    with open(f"{work}/{name}", encoding="utf-8") as f:
        return f.read().splitlines()
def pairs(line):
    return {k: int(v) if v.isdigit() and len(v) < 16 else v for k, v in (x.split("=", 1) for x in line.split() if "=" in x)}
def git(*args):
    return subprocess.run(["git", *args], capture_output=True, text=True).stdout.strip()
def first(lines_, start):
    return next((x for x in lines_ if x.startswith(start)), "")
steps = [dict(zip(("step", "exit_code", "seconds", "command"), x.split("\t"))) for x in lines("steps.tsv")]
for s in steps:
    s["exit_code"], s["seconds"] = int(s["exit_code"]), int(s["seconds"])
cpp, java, count, tape, sha = lines("cpp.txt"), lines("java.txt"), lines("irr_count.txt"), lines("tape.txt"), lines("sha.txt")
ok = all(s["exit_code"] == 0 for s in steps)
result = {
    "what": "one historical Nasdaq BX day (2019-12-30) from Nasdaq's public sample files, offline",
    "commit": git("rev-parse", "HEAD"), "tree": "dirty" if git("status", "--porcelain", "--", ":!results") else "clean",
    "machine": {"system": platform.system(), "arch": platform.machine(), "environment": "results/env-" + ("mac" if platform.system() == "Darwin" else "linux") + ".json"},
    "preset": preset, "data_sha256": lines("data_sha.txt")[0].split()[0],
    "everything_agreed": ok,
    "counts": {"end": first(count, "end="), "messages": pairs(first(count, "messages"))["messages"],
               "status": pairs(first(count, "status")), "lines": [x for x in count if x.startswith("type ")],
               "irr_count_equals_count_types": steps[2]["exit_code"] == 0, "equal_first_million": steps[3]["exit_code"] == 0},
    "books": {"end": first(cpp, "end="), **pairs(first(cpp, "messages")), "rejects": pairs(first(cpp, "rejects")),
              "types": pairs(first(cpp, "types")), "hash_logs_identical": steps[6]["exit_code"] == 0,
              "printed_lines_identical": steps[7]["exit_code"] == 0, "compared_messages": os.path.getsize("build/cpp.hashlog") // 8,
              "hash_log_sha256": {"cpp": sha[0].split()[0], "java": sha[1].split()[0]},
              "checkpoints": sum(x.startswith("checkpoint") for x in cpp)},
    "referee": pairs(first(cpp, "referee")),
    "volume": tape,
    "steps": steps,
}
with open(out, "w", encoding="utf-8") as f:
    json.dump(result, f, indent=1)
    f.write("\n")
print(json.dumps({k: result[k] for k in ("commit", "tree", "everything_agreed", "counts", "books", "referee", "volume")}, indent=1))
sys.exit(0 if ok else 2)
PY
[ "$keep" = 1 ] || find build/cpp.hashlog build/java.hashlog -delete
