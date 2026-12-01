#!/usr/bin/env bash
# Builds every preset of this system, runs every test of it, the Java tests and (with --differential) both
# books on synthetic flows, and writes one line each.
#
#   scripts/check_all.sh [--out FILE] [--jobs 4] [--differential]
#   scripts/linux.sh scripts/check_all.sh --out results/tests-linux.txt
#
# --differential: T3.28 and T3.29 (seeds 1 to 1000), then the seeds 900001 to 900500 that no published range
# contains. Exit code 0: everything passed. 2: something did not.
set -euo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")/.."
usage() { sed -n '2,9s/^# \{0,1\}//p' "${BASH_SOURCE[0]}"; }
out='' jobs=4 differential=0
while [ $# -gt 0 ]; do
  case $1 in
    --out) [ $# -ge 2 ] || { usage >&2; exit 1; }; out=$2; shift 2 ;;
    --jobs) [ $# -ge 2 ] || { usage >&2; exit 1; }; jobs=$2; shift 2 ;;
    --differential) differential=1; shift ;;
    -h|--help) usage; exit 0 ;;
    *) usage >&2; exit 1 ;;
  esac
done
case $(uname -s) in
  Darwin) presets='mac-debug mac-release mac-asan mac-tsan mac-fuzz' release=mac-release ;;
  *) presets='linux-gcc linux-clang linux-release linux-asan linux-tsan linux-fuzz' release=linux-release ;;
esac
work=build/check_all
mkdir -p "$work"
: >"$work/report.txt"
bad=0
say() { printf '%s\n' "$*" | tee -a "$work/report.txt"; }
say "commit $(git rev-parse HEAD), $(uname -sm), $(date +%Y-%m-%d)"
for preset in $presets; do
  if ! cmake --preset "$preset" >"$work/$preset.log" 2>&1 || ! cmake --build --preset "$preset" -j"$jobs" >>"$work/$preset.log" 2>&1; then
    say "$preset: BUILD FAILED"; bad=1; continue
  fi
  case $preset in *-fuzz) say "$preset: built, no warning"; continue ;; esac
  ctest --preset "$preset" -j"$jobs" >"$work/$preset-ctest.log" 2>&1 || bad=1
  say "$preset: $(grep -E 'tests passed' "$work/$preset-ctest.log" || echo 'no test result')"
done
scripts/java_build.sh >"$work/java.log" 2>&1 || bad=1
scripts/java_test.sh >>"$work/java.log" 2>&1 || bad=1
say "java: $(sed -n 's/^\[ *\([0-9]*\) tests successful *\]/\1 tests passed/p' "$work/java.log"), $(sed -n 's/^\[ *\([0-9]*\) tests failed *\]/\1 failed/p' "$work/java.log")"
if [ "$differential" = 1 ]; then
  for range in '1 1000' '900001 900500'; do
    for kind in valid hostile; do
      set -- $range
      tests/differential.sh --kind "$kind" --first "$1" --last "$2" --build "build/$release" --jobs "$jobs" >"$work/differential.log" 2>&1 || bad=1
      say "differential $(grep -E 'no difference|FAIL' "$work/differential.log" | head -1)"
    done
  done
fi
if [ -n "$out" ]; then mkdir -p "$(dirname "$out")"; cp "$work/report.txt" "$out"; fi
[ "$bad" = 0 ] || exit 2
