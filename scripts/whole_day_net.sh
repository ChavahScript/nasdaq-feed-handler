#!/usr/bin/env bash
# The recorded day over UDP multicast between two network namespaces, with seeded loss (MEASUREMENT 4, T3.38,
# T3.39). Local only: needs the data file, the linux-release build and the Java build. On a Mac the runs go
# through scripts/linux.sh.
#
#   scripts/whole_day_net.sh [--out results/day-net.json] [--keep-stream] [--long]
#
# First the first 1,000,000 messages with the counting consumer (F, M2): lossless, disjoint and independent.
# Then the whole day with the book: lossless, then seeds 42 and 43 in disjoint and in independent mode, 1 percent
# loss on each line.
# --long adds 5 percent on each line, seed 43, independent (about 20 minutes: each message lost on both lines
# costs one gap timeout of 50 ms). The stream (1.1 GB) and the hash log are deleted afterwards.
# Exit code 0: every run passed. 2: one did not.
set -euo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")/.."
usage() { sed -n '2,14s/^# \{0,1\}//p' "${BASH_SOURCE[0]}"; }
die() { echo "whole_day_net: $*" >&2; exit 1; }
data=data/20191230.BX_ITCH_50.gz stream=data/day.rpl log=build/java.hashlog out=results/day-net.json keep=0 long=0
while [ $# -gt 0 ]; do
  case $1 in
    --out) [ $# -ge 2 ] || die "$1 needs a value"; out=$2; shift 2 ;;
    --keep-stream) keep=1; shift ;;
    --long) long=1; shift ;;
    -h|--help) usage; exit 0 ;;
    *) usage >&2; exit 1 ;;
  esac
done
[ -f "$data" ] || die "$data is not there: tools/fetch_data.py fetches it"
[ -x build/linux-release/apps/irr_recv ] || die "build the preset linux-release first (scripts/linux.sh)"
[ -f build/java/irr/Main.class ] || die "run scripts/java_build.sh first"
if command -v uv >/dev/null; then python="uv run --no-project --python 3.13 python"; else python=python3; fi
if [ "$(uname -s)" = Linux ]; then here=$PWD linux=(); else here=/src linux=(scripts/linux.sh --privileged); fi

mkdir -p build/whole_day "$(dirname "$out")"
runs=build/whole_day/net.jsonl
: >"$runs"
[ -f "$log" ] || gzip -dc "$data" | java -Xmx3g -cp build/java irr.Main --hashlog "$log" >build/whole_day/java.txt
[ -f "$stream" ] || gzip -dc "$data" |
  $python tools/make_replay.py --hashlog "$log" --window-ns 1000000 --max-payload 1400 --out "$stream"

bad=0
e2e() {
  ${linux[@]+"${linux[@]}"} scripts/e2e_netns.sh --build linux-release --out "$here/$runs" "$@" || bad=1
}
run() { e2e --book --input "$stream" --hashlog "$log" "$@"; }

million=data/day_million.rpl
{ gzip -dc "$data" 2>/dev/null || true; } | $python tools/make_replay.py --limit 1000000 --window-ns 1000000 --out "$million"
f_of_file=$({ gzip -dc "$data" 2>/dev/null || true; } | $python tools/count_types.py --limit 1000000 --stream-hash | sed -n 's/^F=//p')
e2e --input "$million" --mode lossless
e2e --input "$million" --mode disjoint --seed 42
e2e --input "$million" --mode independent --seed 42
find "$million" -delete

run --mode lossless
run --mode disjoint --seed 42
run --mode disjoint --seed 43
run --mode independent --seed 42
run --mode independent --seed 43
if [ "$long" = 1 ]; then run --mode independent --seed 43 --drop-ppm 50000 --dup-ppm 0 --delay-ppm 0; fi

$python - "$runs" "$out" "$f_of_file" <<'PY'
import json, platform, subprocess, sys
runs, out, f_of_file = sys.argv[1:]
def git(*args):
    return subprocess.run(["git", *args], capture_output=True, text=True).stdout.strip()
rows = []
for line in open(runs, encoding="utf-8"):
    d = json.loads(line)
    s, p, send, recv = d["settings"], d["predicted"], d["send"], d["recv"]
    lines = [recv["line_a"], recv["line_b"]]
    rows.append({
        "consumer": s["consumer"], "mode": s["mode"], "seed": p["seed"] if s["mode"] != "lossless" else None, "passed": d["passed"], "problems": d["problems"],
        "drop_ppm": [send["line_a"]["drop_ppm"], send["line_b"]["drop_ppm"]],
        "copy_ppm": [send["line_a"]["dup_ppm"], send["line_b"]["dup_ppm"]],
        "delay_ppm": [send["line_a"]["delay_ppm"], send["line_b"]["delay_ppm"]], "max_delay": send["max_delay"],
        "pace": s["pace"], "threads": s["threads"], "build": s["build"],
        "packets": p["packets"], "messages": p["messages"],
        "lost_on_a": p["lost_a"], "lost_on_b": p["lost_b"], "lost_on_both_predicted": p["lost_both"],
        "repaired_from_the_other_line": p["lost_a"] + p["lost_b"] - 2 * p["lost_both"],
        "gap_events": recv["arbiter"]["gaps"], "missing_messages_predicted": p["missing_messages"],
        "missing_messages_reported": recv["arbiter"]["missing"],
        "missing_sets_equal": {n for a, b in p["missing"] for n in range(a, b + 1)} == {n for a, b in recv["missing_ranges"] for n in range(a, b + 1)},
        "kernel_drops": [x["kernel_drops"] for x in lines], "delivered": recv["consumer"]["messages"],
        "rejects": recv["consumer"]["rejects"],
        "final_F" if s["consumer"] == "count" else "final_H": recv["consumer"]["hash"], "live": recv["consumer"]["live"],
        "replies": {k: send[k] for k in ("matched", "hash_ok", "hash_bad", "hash_skipped", "no_reply", "unknown_reply")},
        "hash_log_equals_java": d["passed"] if s["consumer"] == "book" and p["missing_messages"] == 0 else None,
        "F_equals_count_types": recv["consumer"]["hash"] == f_of_file if s["consumer"] == "count" and p["missing_messages"] == 0 else None,
        "messages_compared_with_java_on_survivors": d["survivors_compared"],
        "arbiter": {k: recv["arbiter"][k] for k in ("dup", "partial", "pending_superseded", "late", "overflow")},
        "datagrams": [x["datagrams"] for x in lines], "queue": recv["queue"],
    })
result = {"what": "one historical Nasdaq BX day (2019-12-30) from Nasdaq's public sample files, replayed with simulated loss between two Linux network namespaces; functional runs, nothing is timed",
          "commit": git("rev-parse", "HEAD"), "tree": "dirty" if git("status", "--porcelain", "--", ":!results") else "clean",
          "host": platform.system(), "command": "scripts/whole_day_net.sh", "runs": rows}
with open(out, "w", encoding="utf-8") as f:
    json.dump(result, f, indent=1)
    f.write("\n")
PY
if [ "$keep" = 0 ]; then find "$stream" "$log" -delete; fi
[ "$bad" = 0 ] || exit 2
