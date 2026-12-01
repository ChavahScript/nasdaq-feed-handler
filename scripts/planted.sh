#!/usr/bin/env bash
# Plants each bug of TESTING 8 in a temporary copy of the last commit and shows which test catches it.
#
#   scripts/planted.sh [--preset mac-debug] [--only P1,A1] [--table FILE]
#
# The list is tests/planted/planted.tsv, one patch per bug in tests/planted/. A patch that is missing, no
# longer applies or does not build fails the run, and so does a bug that its test does not notice or that
# shows at another message of the golden script than listed. The working tree is never touched.
# Exit code 0: every bug was caught at the listed message. 1: wrong usage. 2: something was not.
set -euo pipefail

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
usage() { sed -n '2,9s/^# \{0,1\}//p' "${BASH_SOURCE[0]}"; }
die() { echo "planted: $*" >&2; exit 1; }

case $(uname -s) in Darwin) preset=mac-debug ;; *) preset=linux-gcc ;; esac
only='' table=''
while [ $# -gt 0 ]; do
  case $1 in
    --preset) [ $# -ge 2 ] || die "$1 needs a value"; preset=$2; shift 2 ;;
    --only) [ $# -ge 2 ] || die "$1 needs a value"; only=,$2,; shift 2 ;;
    --table) [ $# -ge 2 ] || die "$1 needs a value"; table=$2; shift 2 ;;
    -h|--help) usage; exit 0 ;;
    *) usage >&2; exit 1 ;;
  esac
done

if [ -n "$(git -C "$root" status --porcelain -- core replay apps tests/planted)" ]; then
  echo "planted: note: uncommitted changes are not part of this run" >&2
fi
case $table in ''|/*) ;; *) table=$PWD/$table ;; esac   # the script changes directory

copy=$(mktemp -d "${TMPDIR:-/tmp}/irr_planted.XXXXXX")
cleanup() { find "$copy" -depth -delete 2>/dev/null || true; }
trap cleanup EXIT
git -C "$root" archive HEAD | tar -x -C "$copy"
cd "$copy"
git init -q .   # git apply wants to know where the tree starts
build=$copy/build/planted

# Reuse a GoogleTest that is already unpacked, so that the run needs no network.
gtest=()
for have in "$root"/build/*/_deps/googletest-src; do
  if [ -f "$have/CMakeLists.txt" ]; then gtest=(-D "FETCHCONTENT_SOURCE_DIR_GOOGLETEST=$have"); break; fi
done
configure_log=$copy/configure.log
cmake --preset "$preset" -B "$build" ${gtest[@]+"${gtest[@]}"} >"$configure_log" 2>&1 || { cat "$configure_log" >&2; die "configure failed"; }

# The golden script as a BinaryFILE: two length bytes before each message.
octal() { local out='' byte; for byte in $1; do out+="\\$(printf '%03o' "0x$byte")"; done; printf '%s' "$out"; }
while IFS= read -r line; do
  set -f; set -- $line; set +f
  printf "$(octal "00 $(printf '%02x' $#)")"
  printf "$(octal "$line")"
done <"$root/tests/data/g1.hex" >"$copy/g1.bin"
[ "$(wc -c <"$copy/g1.bin" | tr -d ' ')" = 692 ] || die "g1.bin has the wrong size"

build_targets() { cmake --build "$build" -j4 --target "$@" >"$copy/build.log" 2>&1; }

# First message whose H (field 1) or K (field 2) differs from the table; 0 if none.
first_difference() {
  "$build/apps/irr_book" --checkpoint 1 <"$copy/g1.bin" 2>/dev/null |
    sed -n 's/^checkpoint n=\([0-9]*\) .*H=\([0-9a-f]*\) K=\([0-9a-f]*\) .*/\2 \3/p' >"$copy/got.txt" || true
  awk -v f="$1" 'NR==FNR {want[FNR]=$f; n=FNR; next} {got[FNR]=$f; m=FNR}
    END {for (i=1; i<=n; i++) if (i>m || want[i] != got[i]) {print i; exit} print 0}' \
    "$root/tests/data/g1_hk.txt" "$copy/got.txt"
}
# The message of G1 at which irr_book --check-every 1 reports a broken invariant and exits with 1.
first_broken_invariant() {
  local code=0
  "$build/apps/irr_book" --check-every 1 <"$copy/g1.bin" >/dev/null 2>"$copy/inv.txt" || code=$?
  [ "$code" = 1 ] && sed -n 's/.*invariant.* \([0-9][0-9]*\).*/\1/p' "$copy/inv.txt"
}
run_test() { # program, test: 0 passed, 1 failed, 2 the test does not exist
  local code=0
  # A bug may also make the test hang: 120 seconds, then it counts as failed.
  perl -e 'alarm 120; exec @ARGV' "$build/tests/$1" --gtest_filter="$2" >"$copy/test.log" 2>&1 || code=$?
  grep -q '1 test from 1 test suite' "$copy/test.log" || return 2
  [ "$code" -eq 0 ]
}

# Without a bug everything passes; otherwise the run below would prove nothing.
build_targets irr_book test_book test_arbiter test_queue_threads || { tail -20 "$copy/build.log" >&2; die "the unpatched tree does not build"; }
[ "$(first_difference 1)" = 0 ] && [ "$(first_difference 2)" = 0 ] || die "the unpatched book differs from the table"

caught=0 total=0 bad=0
report() { # id, result, detail
  local line
  line=$(printf '%-4s %-10s %s' "$1" "$2" "$3")
  echo "$line"
  if [ -n "$table" ]; then echo "$line" >>"$table"; fi
}
if [ -n "$table" ]; then : >"$table"; fi
while IFS=$'\t' read -r id column message program test what <&3; do
  case $id in ''|\#*) continue ;; esac
  if [ -n "$only" ] && [ "${only#*,"$id",}" = "$only" ]; then continue; fi
  total=$((total + 1))
  patch=$root/tests/planted/$id.patch
  if [ ! -f "$patch" ]; then report "$id" MISSING "$what"; bad=$((bad + 1)); continue; fi
  if ! git apply --check "$patch" 2>"$copy/apply.log"; then
    report "$id" NO-APPLY "$what: $(tail -1 "$copy/apply.log")"; bad=$((bad + 1)); continue
  fi
  git apply "$patch"
  result=CAUGHT detail=$what
  if ! build_targets irr_book "$program"; then
    result=NO-BUILD detail="$what: $(grep -m1 'error' "$copy/build.log" || true)"
  else
    code=0
    if [ "$column" = INV ]; then
      at=$(first_broken_invariant) || true
      [ "$at" = "$message" ] && code=1 || result=WRONG
    else
      h=$(first_difference 1) k=$(first_difference 2)
      run_test "$program" "$test" || code=$?
    fi
    case $column in
      H) [ "$h" = "$message" ] || result=WRONG ;;
      HK) [ "$h,$k" = "$message" ] || result=WRONG ;;
    esac
    case $column in -) ;; INV) detail="$what: irr_book --check-every 1 stops at ${at:-none}, listed $message" ;; *) detail="$what: H differs first at $h, K at $k, listed $message" ;; esac
    [ "$code" -eq 1 ] || [ "$result" = WRONG ] || result=SURVIVED
    [ "$code" -ne 2 ] || result=NO-TEST
    detail="$detail ($test)"
  fi
  [ "$result" = CAUGHT ] && caught=$((caught + 1)) || bad=$((bad + 1))
  report "$id" "$result" "$detail"
  git apply -R "$patch"
done 3<"$root/tests/planted/planted.tsv"

report all "$caught/$total" "caught at the listed place, commit $(git -C "$root" rev-parse --short HEAD), preset $preset"
[ "$bad" -eq 0 ] || exit 2
