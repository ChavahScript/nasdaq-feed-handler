#!/usr/bin/env bash
# Runs a command inside the pinned Linux image (docker/Dockerfile.test) with the
# repository mounted at /src.
#
#   scripts/linux.sh cmake --preset linux-gcc
#   scripts/linux.sh --privileged scripts/e2e_netns.sh --mode disjoint --seed 42
#   scripts/linux.sh --versions
#
# --privileged is for network namespaces only. No port is published.
set -euo pipefail

usage() {
  sed -n '2,9s/^# \{0,1\}//p' "$0"
}

root=$(cd "$(dirname "$0")/.." && pwd)
privileged=0
versions=0
while [ $# -gt 0 ]; do
  case $1 in
    --privileged) privileged=1; shift ;;
    --versions) versions=1; shift ;;
    -h|--help) usage; exit 0 ;;
    --) shift; break ;;
    -*) echo "linux.sh: unknown option $1" >&2; exit 1 ;;
    *) break ;;
  esac
done

# The tag follows the Dockerfile, so a changed file is rebuilt and an unchanged one is not.
if command -v sha256sum >/dev/null; then
  sum=$(sha256sum "$root/docker/Dockerfile.test")
else
  sum=$(shasum -a 256 "$root/docker/Dockerfile.test")
fi
image="irr-test:${sum:0:12}"
if ! docker image inspect "$image" >/dev/null 2>&1; then
  docker build -t "$image" -f "$root/docker/Dockerfile.test" "$root/docker" >&2
fi

if [ "$versions" = 1 ]; then
  set -- bash -c '. /etc/os-release; echo "$PRETTY_NAME"; uname -rm; gcc --version | head -1;
    clang --version | head -1; cmake --version | head -1; echo "ninja $(ninja --version)";
    java -version 2>&1 | head -1; python3 --version; ip -V'
fi
[ $# -gt 0 ] || { usage >&2; exit 1; }

args=(run --rm --init -v "$root:/src" -w /src -e HOME=/tmp)
for name in TSAN_OPTIONS ASAN_OPTIONS UBSAN_OPTIONS IRR_BUILD_DIR; do
  if [ -n "${!name:-}" ]; then args+=(-e "$name"); fi
done
if [ "$privileged" = 1 ]; then
  args+=(--privileged)
elif [ "$(uname -s)" = Linux ]; then
  args+=(--user "$(id -u):$(id -g)")
fi
exec docker "${args[@]}" "$image" "$@"
