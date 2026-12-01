#!/usr/bin/env bash
# End-to-end runs over real multicast between two network namespaces (TESTING 10).
# Linux, as root. On a Mac:
#
#   scripts/linux.sh --privileged scripts/e2e_netns.sh --mode disjoint --seed 42
#
#   --mode lossless|disjoint|independent   default lossless
#   --suite                                T2.40 (five runs), then T3.36 and its lossy variant
#   --seed N                               default 42
#   --drop-ppm N --dup-ppm N --delay-ppm N --max-delay N     defaults 10000 5000 5000 4
#   --input FILE      a replay file; without it a synthetic one is made
#   --messages N      size of the synthetic flow, default 50000
#   --book            the receiver runs the book (default: it counts and hashes the stream)
#   --hashlog FILE    with --book --input: the receiver's hash log must equal FILE
#   --garbage         mix in short, trailing and oversize datagrams; F must not change
#   --sigint          stop the receiver in the middle; exit code 7 within a second
#   --build DIR       preset directory or preset name, default build/linux-gcc
#   --pace MODE       pacing of irr_send, default window:64
#   --threads N       threads of irr_recv, default 2
#   --queue N         queue capacity of irr_recv in batches, default 1024
#   --gap-timeout-ms N                     default 50
#   --out FILE        append one JSON object per run
#
# Exit code 0 if every check passed, else 1. Namespaces and files are removed in any case.
set -euo pipefail

root=$(cd "$(dirname "$0")/.." && pwd)
tools=$root/tools
python=${PYTHON:-python3}

usage() { sed -n '2,27s/^# \{0,1\}//p' "$0"; }
die() { echo "e2e_netns: $*" >&2; exit 1; }

mode=lossless seed=42 drop=10000 dup=5000 delay=5000 max_delay=4
input='' messages=50000 consumer=count hashlog='' garbage=0 sigint=0 suite=0
build=$root/build/linux-gcc pace=window:64 threads=2 queue=1024 gap_timeout=50 out=''
while [ $# -gt 0 ]; do
  case $1 in
    --suite|--book|--garbage|--sigint|-h|--help) ;;
    *) [ $# -ge 2 ] || die "$1 needs a value" ;;
  esac
  case $1 in
    --mode) mode=$2; shift ;;
    --seed) seed=$2; shift ;;
    --drop-ppm) drop=$2; shift ;;
    --dup-ppm) dup=$2; shift ;;
    --delay-ppm) delay=$2; shift ;;
    --max-delay) max_delay=$2; shift ;;
    --input) input=$2; shift ;;
    --messages) messages=$2; shift ;;
    --hashlog) hashlog=$2; shift ;;
    --build) build=$2; shift ;;
    --pace) pace=$2; shift ;;
    --threads) threads=$2; shift ;;
    --queue) queue=$2; shift ;;
    --gap-timeout-ms) gap_timeout=$2; shift ;;
    --out) out=$2; shift ;;
    --suite) suite=1 ;;
    --book) consumer=book ;;
    --garbage) garbage=1 ;;
    --sigint) sigint=1 ;;
    -h|--help) usage; exit 0 ;;
    *) die "unknown option $1" ;;
  esac
  shift
done
case $mode in lossless|disjoint|independent) ;; *) die "--mode is lossless, disjoint or independent" ;; esac
[ "$(uname -s)" = Linux ] || die "needs Linux; on a Mac use scripts/linux.sh --privileged"
[ "$(id -u)" = 0 ] || die "needs root for network namespaces"
[ -d "$build" ] || build=$root/build/$build
for program in irr_recv irr_send; do
  [ -x "$build/apps/$program" ] || die "$build/apps/$program is not built"
done

rx=irr-rx-$$ tx=irr-tx-$$
work=$(mktemp -d)
pids=()
cleanup() {
  for pid in ${pids[@]+"${pids[@]}"}; do kill -KILL "$pid" 2>/dev/null || true; done
  ip netns del "$rx" 2>/dev/null || true
  ip netns del "$tx" 2>/dev/null || true
  rm -r -- "$work"
}
trap cleanup EXIT
trap 'exit 1' INT TERM HUP

ip netns add "$rx"
ip netns add "$tx"
ip -n "$rx" link add irrv0 type veth peer name irrv1 netns "$tx"
ip -n "$rx" addr add 10.77.0.1/24 dev irrv0
ip -n "$tx" addr add 10.77.0.2/24 dev irrv1
for pair in "$rx irrv0" "$tx irrv1"; do
  read -r ns dev <<<"$pair"
  ip -n "$ns" link set lo up
  ip -n "$ns" link set "$dev" up
  ip -n "$ns" route add 239.192.0.0/14 dev "$dev"
done

# The synthetic flow: one kind per consumer, made once. Small packets on purpose: with seed 42
# and 1 percent the first packet lost on both lines is number 21,884 (TESTING 10).
make_flow() {
  local kind=types extra=()
  if [ "$consumer" = book ]; then kind=valid; fi
  flow=$work/$kind.itch stream=$work/$kind.rpl expected=''
  if [ "$consumer" = book ]; then expected=$work/$kind.hashlog; extra=(--hashlog "$expected"); fi
  [ ! -e "$stream" ] || return 0
  "$python" "$tools/synth_flow.py" --seed 1 --messages "$messages" --kind "$kind" --out "$flow" \
    ${extra[@]+"${extra[@]}"}
  if [ "$consumer" = book ] && [ -e "$root/build/java/irr/Main.class" ] && command -v java >/dev/null; then
    java -Xmx1g -cp "$root/build/java" irr.Main --hashlog "$work/java.hashlog" <"$flow" >"$work/java.txt" \
      || die "the Java book failed on the synthetic flow"
    cmp "$expected" "$work/java.hashlog" || die "the Java book and synth_flow.py differ"
    expected=$work/java.hashlog
    echo "expected H: the Java book"
  elif [ "$consumer" = book ]; then
    echo "expected H: synth_flow.py (no Java build found)"
  fi
  extra=()
  if [ -n "$expected" ]; then extra=(--hashlog "$expected"); fi
  "$python" "$tools/make_replay.py" --input "$flow" --out "$stream" --window-ns 0 --max-payload 72 \
    ${extra[@]+"${extra[@]}"} 2>"$work/make_replay.json"
}

# Datagrams that the decoder must refuse: 100 of each kind on each line.
send_garbage() {
  ip netns exec "$tx" "$python" - <<'PY'
import socket, time
s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
s.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_IF, socket.inet_aton("10.77.0.2"))
header = b"IRRSESSION" + (1).to_bytes(8, "big")
kinds = [b"", header + b"\0", header + b"\0\1\0\1S" + b"x", header + b"\0\0x",
         header + b"\xff\xffx", header + b"\0\2\0\1S", b"z" * 1473, header + b"z" * 1900]
for _ in range(25):
    for data in kinds:
        for group in ("239.192.77.1", "239.192.77.2"):
            s.sendto(data, (group, 30777))
    time.sleep(0.002)
PY
}

check() {
  "$python" - "$@" <<'PY'
import json, os, sys
a = dict(x.split("=", 1) for x in sys.argv[1:])
work, mode = a["work"], a["mode"]
problems = []
survivors_compared = None   # messages compared with the Java book that read only the predicted survivors

def want(what, got, expected):
    if got != expected:
        problems.append(f"{what}: {got}, expected {expected}")

def load(name):
    try:
        with open(f"{work}/{name}.json", encoding="utf-8") as f:
            return json.load(f)
    except ValueError as e:
        problems.append(f"{name}.json is not JSON: {e}")
        return {}

recv = load("recv")
lines = [recv.get("line_a", {}), recv.get("line_b", {})]
if a["sigint"] == "1":
    want("receiver exit code", a["recv_code"], "7")
    want("ended", recv.get("ended"), False)
    want("stopped within 1 s", int(a["stop_ms"]) < 1000, True)
    if not recv.get("consumer", {}).get("messages"):
        problems.append("the receiver was stopped before the first message")
    row = {"stop_ms": int(a["stop_ms"]), "recv": recv}
else:
    send, predicted = load("send"), load("predict")
    lost = predicted.get("missing_messages", 0)
    code = "5" if lost else "0"
    want("sender exit code", a["send_code"], code)
    rejects = recv.get("consumer", {}).get("rejects")
    # A stream of one's own may hold rejects (exit code 2); the synthetic valid flow must not.
    with_rejects = a["input"] and a["consumer"] == "book" and rejects
    want("receiver exit code", a["recv_code"], "2" if with_rejects and not lost else code)
    want("a reject was announced in a reply", send.get("reject_flag"), bool(rejects))
    if mode != "independent":
        want("predicted missing messages", lost, 0)
    else:
        want("at least one message predicted missing", lost > 0, True)
    # Sets of sequence numbers: neighbouring ranges may be cut differently on the two sides.
    def numbers(ranges):
        return {n for first, last in ranges for n in range(first, last + 1)}
    target = numbers(predicted.get("missing", []))
    want("missing set reported by the receiver equals the prediction",
         numbers(recv.get("missing_ranges", [])) == target, True)
    want("missing set seen in the replies equals the prediction",
         numbers(send.get("missing", [])) == target, True)
    arbiter = recv.get("arbiter", {})
    want("missing messages counted by the receiver", arbiter.get("missing"), lost)
    want("gap events", (arbiter.get("gaps", 0) > 0), lost > 0)
    want("messages delivered", recv.get("consumer", {}).get("messages"), predicted.get("messages", 0) - lost)
    want("kernel drops", [x.get("kernel_drops") for x in lines], [0, 0])
    want("packets", send.get("packets"), predicted.get("packets"))
    want("dropped by the sender", [send.get(f"line_{x}", {}).get("dropped") for x in "ab"],
         [predicted.get("lost_a"), predicted.get("lost_b")])
    for key in ("hash_bad", "unknown_reply", "malformed_replies", "overlapping_replies",
                "reply_timeout", "end_reply_missing"):
        want(key, send.get(key), 0)
    want("no_reply", send.get("no_reply"), predicted.get("lost_both"))
    want("replies matched", send.get("matched"), send.get("hash_ok", 0) + send.get("hash_skipped", 0))
    want("send errors of the receiver", recv.get("replies", {}).get("send_errors"), 0)
    for key in ("wrong_session", "bad_seq", "eos_conflict", "late", "overflow"):
        want(f"arbiter {key}", arbiter.get(key), 0)
    bad = [[x.get(k) for k in ("too_short", "truncated", "trailing", "oversize")] for x in lines]
    want("refused datagrams", bad, [[50, 25, 75, 50] if a["garbage"] == "1" else [0] * 4] * 2)
    if a["consumer"] == "count" and not lost:
        f = 0xCBF29CE484222325
        with open(a["stream"], "rb") as s:   # bodies of a replay stream are length, message, ...
            s.read(32)
            while True:
                head = s.read(32)
                if head[24:26] == b"\xff\xff":
                    break
                for byte in s.read(int.from_bytes(head[26:28], "big")):
                    f = ((f ^ byte) * 0x100000001B3) & (1 << 64) - 1
        want("F", recv.get("consumer", {}).get("hash"), f"{f:016x}")
        if a["count_types"]:
            want("F of tools/count_types.py", a["count_types"], f"{f:016x}")
    if a["consumer"] == "book" and not lost and a["expected"]:
        want("every reply's hash compared", send.get("hash_ok"), send.get("packets"))
        with open(a["expected"], "rb") as x, open(f"{work}/recv.hashlog", "rb") as y:
            want("hash logs identical", x.read() == y.read(), True)
        if not a["input"]:
            want("rejects", rejects, 0)
    if a["consumer"] == "book" and lost:
        want("some replies before the first gap compared", send.get("hash_ok", 0) > 0 or not a["expected"], True)
        survivors = f"{work}/survivors.hashlog"
        if os.path.exists(survivors):
            with open(survivors, "rb") as x, open(f"{work}/recv.hashlog", "rb") as y:
                same = x.read() == y.read()
            want("hash log equals the Java book's on the predicted survivors", same, True)
            with open(f"{work}/survivors.txt", encoding="utf-8") as f:
                lines_of_java = dict(x.split(" ", 1) for x in f.read().splitlines() if " " in x)
            rejects_of_java = sum(int(x.split("=")[1]) for x in lines_of_java["rejects"].split())
            want("rejects equal the Java book's on the predicted survivors", rejects, rejects_of_java)
            survivors_compared = os.path.getsize(survivors) // 8
    row = {"survivors_compared": survivors_compared,
           "predicted": {k: v for k, v in predicted.items() if k != "lost_both_packets"},
           "send": send, "recv": recv}
    print(f"  packets {predicted.get('packets')}, lost on A {predicted.get('lost_a')}, on B "
          f"{predicted.get('lost_b')}, on both {predicted.get('lost_both')}; gap events "
          f"{arbiter.get('gaps')}; missing messages predicted {lost}, reported {arbiter.get('missing')}; "
          f"kernel drops {sum(x.get('kernel_drops', 0) for x in lines)}; {recv.get('consumer', {}).get('name')} "
          f"hash {recv.get('consumer', {}).get('hash')}"
          + (f"; compared with the Java book on the survivors: {survivors_compared}" if survivors_compared else ""))
for p in problems:
    print(f"  FAIL {p}")
if a["out"]:
    settings = {k: a[k] for k in ("name", "mode", "consumer", "garbage", "sigint", "pace", "threads",
                                  "gap_timeout_ms", "build")}
    with open(a["out"], "a", encoding="utf-8") as f:
        json.dump({"settings": settings, "passed": not problems, "problems": problems, **row}, f)
        f.write("\n")
sys.exit(1 if problems else 0)
PY
}

failed=0
run_case() {
  local name=$1 stream expected flow='' count_types='' rates=() predict=() send_code=0 recv_code=0 stop_ms=0
  if [ -n "$input" ]; then
    stream=$input expected=$hashlog
  else
    make_flow
    if [ "$consumer" = count ] && [ -e "$tools/count_types.py" ]; then
      count_types=$("$python" "$tools/count_types.py" --stream-hash <"$flow" 2>/dev/null |
        grep -oE '\b[0-9a-f]{16}\b' | tail -1) || count_types=''
    fi
  fi
  if [ "$mode" != lossless ]; then
    rates=(--seed "$seed" --drop-a "$drop" --drop-b "$drop" --dup-a "$dup" --dup-b "$dup"
           --delay-a "$delay" --delay-b "$delay" --max-delay "$max_delay")
    predict=(--seed "$seed" --drop-a "$drop" --drop-b "$drop")
    if [ "$mode" = disjoint ]; then rates+=(--disjoint); predict+=(--disjoint); fi
  fi

  local recv_args=(--if 10.77.0.1 --group-a 239.192.77.1 --group-b 239.192.77.2 --port 30777
                   --reply 10.77.0.2:30778 --start-seq 1 --gap-timeout-ms "$gap_timeout"
                   --queue "$queue" --threads "$threads" --consumer "$consumer")
  if [ "$consumer" = book ]; then recv_args+=(--hashlog "$work/recv.hashlog"); fi
  local send_pace=$pace
  if [ "$sigint" = 1 ]; then send_pace=fixed:5000; fi
  local send_args=(--if 10.77.0.2 --pace "$send_pace" --out "$work/send.json" ${rates[@]+"${rates[@]}"})

  ip netns exec "$rx" "$build/apps/irr_recv" "${recv_args[@]}" >"$work/recv.json" 2>"$work/recv.err" &
  local recv_pid=$!
  pids=("$recv_pid")
  # Ready when both groups are joined (239.192.77.1 and .2 as /proc/net/igmp writes them).
  local tries=0
  until [ "$(ip netns exec "$rx" grep -cE '0[12]4DC0EF' /proc/net/igmp)" = 2 ]; do
    tries=$((tries + 1))
    if [ "$tries" -gt 100 ] || ! kill -0 "$recv_pid" 2>/dev/null; then
      cat "$work/recv.err" >&2
      die "the receiver did not join its groups"
    fi
    sleep 0.1
  done

  if [ "$sigint" = 1 ]; then
    ip netns exec "$tx" "$build/apps/irr_send" --input "$stream" "${send_args[@]}" 2>"$work/send.err" &
    local send_pid=$!
    pids+=("$send_pid")
    sleep 1
    local from to
    from=$(date +%s%N)
    kill -INT "$recv_pid"
    ( sleep 10; kill -KILL "$recv_pid" ) 2>/dev/null &
    local guard=$!
    pids+=("$guard")
    wait "$recv_pid" || recv_code=$?
    to=$(date +%s%N)
    stop_ms=$(((to - from) / 1000000))
    for pid in "$send_pid" "$guard"; do
      kill -KILL "$pid" 2>/dev/null || true
      wait "$pid" 2>/dev/null || true
    done
    pids=()
  else
    if [ "$garbage" = 1 ]; then
      # Half of the stream, then the bad datagrams, then the rest: they cannot come too late.
      local half=$(($(stat -c %s "$stream") / 2))
      { head -c "$half" "$stream"; send_garbage; tail -c "+$((half + 1))" "$stream"; } |
        timeout 600 ip netns exec "$tx" "$build/apps/irr_send" --input - "${send_args[@]}" \
          2>"$work/send.err" || send_code=$?
    else
      timeout 3600 ip netns exec "$tx" "$build/apps/irr_send" --input "$stream" "${send_args[@]}" \
        2>"$work/send.err" || send_code=$?
    fi
    ( sleep 20; kill -KILL "$recv_pid" ) 2>/dev/null &
    local guard=$!
    wait "$recv_pid" || recv_code=$?
    kill -KILL "$guard" 2>/dev/null || true
    wait "$guard" 2>/dev/null || true
    pids=()
    rm -f -- "$work/survivors.hashlog"
    if [ "$consumer" = book ] && [ "$mode" = independent ] && [ -e "$root/build/java/irr/Main.class" ] &&
       command -v java >/dev/null; then
      # The book behind the receiver must end like the Java book that reads what is predicted to arrive.
      predict+=(--survivors "$work/survivors.itch")
    fi
    "$python" "$tools/predict_faults.py" ${predict[@]+"${predict[@]}"} --input "$stream" >"$work/predict.json"
    if [ -e "$work/survivors.itch" ]; then
      java -Xmx3g -cp "$root/build/java" irr.Main --hashlog "$work/survivors.hashlog" <"$work/survivors.itch" \
        >"$work/survivors.txt" || [ $? = 2 ] || die "the Java book failed on the predicted survivors"
      rm -- "$work/survivors.itch"
    fi
    [ -s "$work/send.json" ] || echo '{}' >"$work/send.json"
  fi

  local problem=0
  check "name=$name" "work=$work" "mode=$mode" "seed=$seed" "consumer=$consumer" "stream=$stream" \
    "expected=$expected" "send_code=$send_code" "recv_code=$recv_code" "garbage=$garbage" \
    "sigint=$sigint" "stop_ms=$stop_ms" "count_types=$count_types" "out=$out" "pace=$send_pace" \
    "threads=$threads" "input=$input" "gap_timeout_ms=$gap_timeout" "build=$(basename "$build")" || problem=1
  if [ "$problem" = 1 ]; then
    failed=1
    sed 's/^/  irr_send: /' "$work/send.err" >&2 || true
    sed 's/^/  irr_recv: /' "$work/recv.err" >&2 || true
    echo "FAIL $name"
  else
    echo "pass $name"
  fi
}

if [ "$suite" = 1 ]; then
  [ -z "$input" ] || die "--suite makes its own streams"
  consumer=count garbage=0 sigint=0
  mode=lossless;    run_case "T2.40 lossless"
  mode=disjoint;    run_case "T2.40 disjoint, seed $seed"
  mode=independent; run_case "T2.40 independent, seed $seed"
  mode=lossless garbage=1; run_case "T2.40 bad datagrams mixed in"
  garbage=0 sigint=1;      run_case "T2.40 SIGINT in the middle"
  sigint=0 consumer=book mode=disjoint; run_case "T3.36 book, disjoint, seed $seed"
  mode=independent; run_case "book, independent, seed $seed"
else
  run_case "$mode, $consumer, seed $seed"
fi
exit "$failed"
