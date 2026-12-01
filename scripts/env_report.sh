#!/usr/bin/env bash
# Writes the environment report of MEASUREMENT 2 as one JSON object.
#
#   scripts/env_report.sh [--preset NAME] [--if INTERFACE] [--program TEXT] [--sender TEXT] [--data FILE] [--out FILE]
#
# Left out on purpose: serial numbers, MAC addresses, host and user names, Wi-Fi names, home paths.
# A field that this machine cannot answer is "unknown".
set -euo pipefail

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
preset='' interface='' program='' sender='' data='' out=''
while [ $# -gt 0 ]; do
  case $1 in -h|--help) sed -n '2,7s/^# \{0,1\}//p' "${BASH_SOURCE[0]}"; exit 0 ;; esac
  [ $# -ge 2 ] || { echo "env_report: $1 needs a value" >&2; exit 1; }
  case $1 in
    --preset) preset=$2 ;;
    --if) interface=$2 ;;
    --program) program=$2 ;;
    --sender) sender=$2 ;;
    --data) data=$2 ;;
    --out) out=$2 ;;
    *) echo "env_report: unknown option $1" >&2; exit 1 ;;
  esac
  shift 2
done

# Lines that name an address or the home directory are cut before anything is written.
clean() {
  sed -E -e "s|${HOME:-/nonexistent}|~|g" -e 's/([0-9a-fA-F]{2}:){5}[0-9a-fA-F]{2}/[mac]/g' \
    -e '/[Ss]erial|^bus-info|permanent-address|[Pp]ermanent address/d'
}
quote() { # text to a JSON string
  awk 'BEGIN {ORS=""; print "\""} {gsub(/\\/, "\\\\"); gsub(/"/, "\\\""); gsub(/\t/, "\\t"); gsub(/[\001-\037]/, "");
    if (NR > 1) print "\\n"; print} END {print "\""}'
}
first=1
field() { # key, command...: the output of the command, or unknown
  local key=$1 text
  shift
  text=$("$@" 2>/dev/null | clean) || text=''
  [ -n "$text" ] || text=unknown
  [ "$first" = 1 ] || printf ',\n'
  first=0
  printf '    "%s": %s' "$key" "$(printf '%s\n' "$text" | quote)"
}
group() { printf '%s  "%s": {\n' "$1" "$2"; first=1; }
version() { "$@" 2>&1 | head -1; }
read_file() { cat "$1"; }
given() { printf '%s' "$1"; }

git_state() { if [ -z "$(git -C "$root" status --porcelain -- "$root" ":!results")" ]; then echo clean; else echo dirty; fi; }
cache_value() { sed -n "s/^$1:[A-Z]*=//p" "$root/build/$preset/CMakeCache.txt"; }
compiler() { local cxx; cxx=$(cache_value CMAKE_CXX_COMPILER); version "$cxx" --version; }
flags() { for k in CMAKE_BUILD_TYPE CMAKE_CXX_FLAGS CMAKE_CXX_FLAGS_DEBUG CMAKE_CXX_FLAGS_RELEASE IRR_SANITIZE; do echo "$k=$(cache_value $k)"; done; }
linux() { [ "$(uname -s)" = Linux ]; }
processor() { if linux; then sed -n 's/^model name[^:]*: //p' /proc/cpuinfo | sort -u; else sysctl -n machdep.cpu.brand_string; fi; }
cores() { if linux; then nproc; else sysctl -n hw.ncpu; fi; }
memory() { if linux; then sed -n 's/^MemTotal: *//p' /proc/meminfo; else sysctl -n hw.memsize; fi; }
system() { if linux; then sed -n 's/^PRETTY_NAME="\(.*\)"/\1/p' /etc/os-release; else echo "macOS $(sw_vers -productVersion)"; fi; }
power() {
  if linux; then
    cat /sys/class/power_supply/A*/online | head -1 | sed 's/1/mains/; s/0/battery/'
  else
    pmset -g batt | sed -n "1s/.*'\(.*\)'.*/\1/p"
  fi
}
container() { if [ -f /.dockerenv ]; then echo yes; else echo no; fi; }
cstates() { for d in /sys/devices/system/cpu/cpu0/cpuidle/state*; do [ -d "$d" ] || continue; echo "$(cat "$d/name") disabled=$(cat "$d/disable")"; done; }
affinity() { grep -- "$interface" /proc/interrupts | sed 's/:.*//' | while read -r irq; do echo "$irq $(cat "/proc/irq/$irq/smp_affinity_list")"; done; }
sha256() { if command -v sha256sum >/dev/null; then sha256sum "$1"; else shasum -a 256 "$1"; fi | cut -d' ' -f1; }
java_version() { java -version 2>&1 | head -1; }
docker_version() { docker --version; }
llvm_version() { version /opt/homebrew/opt/llvm/bin/clang++ --version; }

report() {
  printf '{\n'
  group '' code
  field commit git -C "$root" rev-parse HEAD
  field tree git_state
  field preset given "$preset"
  field compiler compiler
  field flags flags
  printf '\n  },\n'
  group '' versions
  field cmake version cmake --version
  field ninja version ninja --version
  field clang version clang --version
  field llvm llvm_version
  field gcc version gcc --version
  field java java_version
  field uv version uv --version
  field python version python3 --version
  field docker docker_version
  printf '\n  },\n'
  group '' machine
  field processor processor
  field cores cores
  field memory memory
  field kernel uname -srm
  field system system
  field container container
  field power power
  field governor read_file /sys/devices/system/cpu/cpu0/cpufreq/scaling_governor
  field c_states cstates
  field turbo_disabled read_file /sys/devices/system/cpu/intel_pstate/no_turbo
  field smt read_file /sys/devices/system/cpu/smt/control
  printf '\n  },\n'
  group '' network
  field interface given "$interface"
  field driver ethtool -i "$interface"
  field coalescing ethtool -c "$interface"
  field eee ethtool --show-eee "$interface"
  field speed read_file "/sys/class/net/$interface/speed"
  field duplex read_file "/sys/class/net/$interface/duplex"
  field interrupt_affinity affinity
  field rmem_max read_file /proc/sys/net/core/rmem_max
  field busy_poll read_file /proc/sys/net/core/busy_poll
  printf '\n  },\n'
  group '' run
  field program given "$program"
  field sender given "$sender"
  field data_file given "${data##*/}"
  if [ -n "$data" ]; then field data_sha256 sha256 "$data"; else field data_sha256 given ''; fi
  printf '\n  }\n}\n'
}

if [ -n "$out" ]; then
  mkdir -p "$(dirname "$out")"
  report >"$out"
else
  report
fi
