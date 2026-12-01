#!/usr/bin/env bash
# Shows that the referee counters of SPEC 7.6 can fail: plants each bug of tests/planted/referee.tsv in a
# temporary copy of the last commit and runs the recorded day through it.
#
#   scripts/referee_controls.sh [--preset mac-release] [--data FILE] [--table FILE]
#
# Local only: needs the data file. Prints one line per bug: the four counters and whether the final K is the
# one of the unchanged book. The working tree is never touched.
# Exit code 0: every listed counter moved. 1: wrong usage. 2: a listed counter did not move.
set -euo pipefail

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
usage() { sed -n '2,10s/^# \{0,1\}//p' "${BASH_SOURCE[0]}"; }
die() { echo "referee_controls: $*" >&2; exit 1; }

case $(uname -s) in Darwin) preset=mac-release ;; *) preset=linux-release ;; esac
data=$root/data/20191230.BX_ITCH_50.gz table=''
while [ $# -gt 0 ]; do
  case $1 in
    --preset) [ $# -ge 2 ] || die "$1 needs a value"; preset=$2; shift 2 ;;
    --data) [ $# -ge 2 ] || die "$1 needs a value"; data=$2; shift 2 ;;
    --table) [ $# -ge 2 ] || die "$1 needs a value"; table=$2; shift 2 ;;
    -h|--help) usage; exit 0 ;;
    *) usage >&2; exit 1 ;;
  esac
done
[ -f "$data" ] || die "$data is not there: tools/fetch_data.py fetches it"
case $table in ''|/*) ;; *) table=$PWD/$table ;; esac   # the script changes directory

copy=$(mktemp -d "${TMPDIR:-/tmp}/irr_referee.XXXXXX")
cleanup() { find "$copy" -depth -delete 2>/dev/null || true; }
trap cleanup EXIT
git -C "$root" archive HEAD | tar -x -C "$copy"
cd "$copy"
git init -q .
gtest=()
for have in "$root"/build/*/_deps/googletest-src; do
  if [ -f "$have/CMakeLists.txt" ]; then gtest=(-D "FETCHCONTENT_SOURCE_DIR_GOOGLETEST=$have"); break; fi
done
build=$copy/build/referee
cmake --preset "$preset" -B "$build" ${gtest[@]+"${gtest[@]}"} >configure.log 2>&1 || { cat configure.log >&2; die "configure failed"; }

counter() { sed -n "s/.*[ ]$1=\([0-9]*\).*/\1/p" <<<"$2"; }
if [ -n "$table" ]; then : >"$table"; fi
bad=0 base='' base_k=''
while IFS=$'\t' read -r id moves what <&3; do
  case $id in ''|\#*) continue ;; esac
  if [ "$id" != none ]; then git apply "$root/tests/planted/$id.patch"; fi
  cmake --build "$build" -j4 --target irr_book >build.log 2>&1 || { tail -20 build.log >&2; die "$id does not build"; }
  code=0
  gzip -dc "$data" | "$build/apps/irr_book" --checkpoint 1000000000 >out.txt || code=$?
  line=$(grep '^referee ' out.txt)
  k=$(sed -n 's/^messages=.* K=\([0-9a-f]*\) .*/\1/p' out.txt)
  if [ "$id" = none ]; then base=$line base_k=$k; else git apply -R "$root/tests/planted/$id.patch"; fi
  same=different; if [ "$k" = "$base_k" ]; then same=same; fi
  result=ok
  if [ "$moves" != - ]; then
    for name in ${moves//,/ }; do
      if [ "$(counter "$name" "$line")" = "$(counter "$name" "$base")" ]; then result=UNMOVED bad=1; fi
    done
  fi
  row=$(printf '%-5s %-8s exit=%s K=%-9s %s  (%s)' "$id" "$result" "$code" "$same" "${line#referee }" "$what")
  echo "$row"
  if [ -n "$table" ]; then echo "$row" >>"$table"; fi
done 3<"$root/tests/planted/referee.tsv"
[ "$bad" -eq 0 ] || exit 2
