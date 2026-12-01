#!/usr/bin/env bash
# T3.28 and T3.29: the C++ book and the Java book on seeded synthetic flows (TESTING 6).
#
#   tests/differential.sh --kind valid|hostile [--first 1] [--last 1000] [--messages 5000] [--jobs 4]
#                         [--build build/linux-gcc] [--java build/java] [--keep DIR]
#
# For each seed tools/synth_flow.py makes a flow; both books read it; cmp compares the hash logs and diff the
# printed lines, the C++ referee line aside (SPEC 7.7). The first failure is kept in DIR (default:
# build/differential). Exit code 0: no difference; 2: a difference; 1: wrong usage.
set -euo pipefail

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
usage() { sed -n '2,9s/^# \{0,1\}//p' "${BASH_SOURCE[0]}"; }

# One seed. Called through xargs with the settings in the environment.
if [ "${1:-}" = --one ]; then
  seed=$2
  work=$(mktemp -d "${TMPDIR:-/tmp}/irr_diff.XXXXXX")
  trap 'find "$work" -depth -delete 2>/dev/null || true' EXIT
  fail() {
    mkdir -p "$IRR_KEEP/$IRR_KIND-$seed"
    cp "$work"/* "$IRR_KEEP/$IRR_KIND-$seed/"
    echo "FAIL $IRR_KIND seed $seed: $1 (kept in $IRR_KEEP/$IRR_KIND-$seed)"
    exit 1
  }
  $IRR_PYTHON "$root/tools/synth_flow.py" --seed "$seed" --messages "$IRR_MESSAGES" --kind "$IRR_KIND" --out "$work/flow.bin"
  cpp=0; java=0
  "$IRR_BUILD/apps/irr_book" --hashlog "$work/cpp.log" <"$work/flow.bin" >"$work/cpp.txt" 2>"$work/cpp.err" || cpp=$?
  java -Xmx512m -XX:+UseSerialGC -XX:TieredStopAtLevel=1 -cp "$IRR_JAVA" irr.Main --hashlog "$work/java.log" \
    <"$work/flow.bin" >"$work/java.txt" 2>"$work/java.err" || java=$?
  [ "$cpp" = "$java" ] || fail "exit codes $cpp and $java"
  if [ "$IRR_KIND" = valid ]; then want=0; else want=2; fi
  [ "$cpp" = "$want" ] || fail "exit code $cpp, expected $want"
  # A run that compares nothing must not pass: one H of 8 bytes for each message.
  [ "$(wc -c <"$work/cpp.log" | tr -d ' ')" = $((IRR_MESSAGES * 8)) ] || fail "the hash log has the wrong size"
  grep -q "^messages=$IRR_MESSAGES " "$work/cpp.txt" || fail "the message count is not $IRR_MESSAGES"
  cmp "$work/cpp.log" "$work/java.log" >/dev/null || fail "$($IRR_PYTHON "$root/tools/first_diff.py" "$work/cpp.log" "$work/java.log" || true)"
  diff <(grep -v '^referee' "$work/cpp.txt") "$work/java.txt" >"$work/lines.diff" || fail "printed lines differ"
  sed -n 's/^rejects //p' "$work/cpp.txt" >>"$IRR_KEEP/rejects-$IRR_KIND-$seed.txt"
  exit 0
fi

kind='' first=1 last=1000 messages=5000 jobs=4 build=$root/build/linux-gcc java=$root/build/java keep=$root/build/differential
while [ $# -gt 0 ]; do
  case $1 in
    -h|--help) usage; exit 0 ;;
  esac
  [ $# -ge 2 ] || { usage >&2; exit 1; }
  case $1 in
    --kind) kind=$2 ;;
    --first) first=$2 ;;
    --last) last=$2 ;;
    --messages) messages=$2 ;;
    --jobs) jobs=$2 ;;
    --build) build=$2 ;;
    --java) java=$2 ;;
    --keep) keep=$2 ;;
    *) usage >&2; exit 1 ;;
  esac
  shift 2
done
case $kind in valid|hostile) ;; *) usage >&2; exit 1 ;; esac
[ -x "$build/apps/irr_book" ] || { echo "differential: $build/apps/irr_book is not built" >&2; exit 1; }
[ -f "$java/irr/Main.class" ] || { echo "differential: run scripts/java_build.sh first" >&2; exit 1; }
if command -v uv >/dev/null; then python=$(uv python find 3.13); else python=python3; fi

mkdir -p "$keep"
find "$keep" -name "rejects-$kind-*.txt" -delete
export IRR_KIND=$kind IRR_MESSAGES=$messages IRR_BUILD=$build IRR_JAVA=$java IRR_KEEP=$keep IRR_PYTHON=$python
if seq "$first" "$last" | xargs -P "$jobs" -I {} "${BASH_SOURCE[0]}" --one {}; then
  flows=$(find "$keep" -name "rejects-$kind-*.txt" | wc -l | tr -d ' ')
  [ "$flows" = $((last - first + 1)) ] || { echo "only $flows flows were compared" >&2; exit 2; }
  echo "$kind: $flows flows of $messages messages, seeds $first to $last: no difference"
  find "$keep" -name "rejects-$kind-*.txt" -exec cat {} + | tr ' ' '\n' |
    awk -F= '{n[$1] += $2} END {for (k in n) printf "%s=%d ", k, n[k]; print ""}'
  # TESTING 6, T3.29: the hostile flows must cover every reject reason that a file can hold. An empty
  # message ends a file (SPEC 3), so `empty` stays 0.
  if [ "$kind" = hostile ] && [ "$flows" -ge 100 ]; then
    for reason in bad_length bad_field zero_shares unknown_ref locate_mismatch dup_ref over_reduce; do
      find "$keep" -name "rejects-$kind-*.txt" -exec cat {} + | grep "$reason=[1-9]" >/dev/null ||
        { echo "no hostile flow has $reason" >&2; exit 2; }
    done
  fi
else
  exit 2
fi
