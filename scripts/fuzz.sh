#!/usr/bin/env bash
# Runs the fuzz targets of TESTING 7, two at a time, from the committed seeds, and writes their statistics.
#
#   scripts/fuzz.sh [--seconds 1800] [--targets itch,book,mold,arbiter] [--logs build/fuzz-logs]
#                   [--out results/fuzz.json] [--parse-only]
#
# Builds the fuzz preset first (Homebrew LLVM on the Mac). --parse-only reads the logs of an earlier run.
# A finding is kept in fuzz/findings/ (git-ignored). Exit code 0: no finding. 2: a finding, or a run that failed.
set -euo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")/.."
usage() { sed -n '2,8s/^# \{0,1\}//p' "${BASH_SOURCE[0]}"; }
case $(uname -s) in Darwin) preset=mac-fuzz ;; *) preset=linux-fuzz ;; esac
seconds=1800 targets=itch,book,mold,arbiter logs=build/fuzz-logs out=results/fuzz.json parse=0
while [ $# -gt 0 ]; do
  case $1 in
    --parse-only) parse=1; shift; continue ;;
    -h|--help) usage; exit 0 ;;
  esac
  [ $# -ge 2 ] || { usage >&2; exit 1; }
  case $1 in
    --seconds) seconds=$2 ;;
    --targets) targets=$2 ;;
    --logs) logs=$2 ;;
    --out) out=$2 ;;
    *) usage >&2; exit 1 ;;
  esac
  shift 2
done

if [ "$parse" = 0 ]; then
  cmake --preset "$preset" >/dev/null
  cmake --build --preset "$preset" -j4
  mkdir -p "$logs" fuzz/findings
  one() {
    mkdir -p "fuzz/corpus/$1"
    local code=0
    "build/$preset/fuzz/fuzz_$1" -max_total_time="$seconds" -print_final_stats=1 -artifact_prefix=fuzz/findings/ \
      "fuzz/corpus/$1" "fuzz/seeds/$1" >"$logs/$1.log" 2>&1 || code=$?
    echo "exit $code" >>"$logs/$1.log"
  }
  running=0
  for target in ${targets//,/ }; do
    one "$target" &
    running=$((running + 1))
    if [ $((running % 2)) = 0 ]; then wait; fi
  done
  wait
  git rev-parse HEAD >"$logs/commit"
fi

if command -v uv >/dev/null; then python="uv run --no-project --python 3.13 python"; else python=python3; fi
mkdir -p "$(dirname "$out")"
$python - "$logs" "$out" "$preset" "${targets}" <<'PY'
import json, os, re, sys
logs, out, preset, targets = sys.argv[1:]
rows, bad = [], False
for target in targets.split(","):
    with open(f"{logs}/{target}.log", encoding="utf-8", errors="replace") as f:
        text = f.read()
    done = re.search(r"^Done (\d+) runs in (\d+) second", text, re.M)
    cover = re.search(r"DONE\s+cov: (\d+) ft: (\d+) corp: (\d+)/(\S+)", text)
    code = int(re.search(r"^exit (\d+)", text, re.M).group(1))
    stat = {k: int(v) for k, v in re.findall(r"^stat::(\w+):\s+(\d+)", text, re.M)}
    rows.append({"target": f"fuzz_{target}", "seed": int(re.search(r"INFO: Seed: (\d+)", text).group(1)),
                 "seconds": int(done.group(2)) if done else None, "executions": int(done.group(1)) if done else None,
                 "executions_per_second": stat.get("average_exec_per_sec"), "edges_covered": int(cover.group(1)) if cover else None,
                 "features": int(cover.group(2)) if cover else None, "corpus_inputs": int(cover.group(3)) if cover else None,
                 "peak_rss_mb": stat.get("peak_rss_mb"), "exit_code": code, "findings": 0 if code == 0 else 1})
    bad = bad or code != 0
with open(f"{logs}/commit", encoding="utf-8") as f:
    commit = f.read().strip()
result = {"what": "libFuzzer with ASan and UBSan, two targets at a time, from the committed seeds", "commit": commit,
          "preset": preset, "command": "scripts/fuzz.sh", "hours_total": round(sum(r["seconds"] or 0 for r in rows) / 3600, 2),
          "executions_total": sum(r["executions"] or 0 for r in rows), "findings_total": sum(r["findings"] for r in rows), "targets": rows}
with open(out, "w", encoding="utf-8") as f:
    json.dump(result, f, indent=1)
    f.write("\n")
for r in rows:
    print(r)
sys.exit(2 if bad else 0)
PY
