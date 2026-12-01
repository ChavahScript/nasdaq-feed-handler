#!/usr/bin/env bash
# Compiles the Java book into build/java (SPEC 8). Needs a JDK 21 or newer.
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."

mkdir -p build/java
find build/java -name '*.class' -delete
find java/src -name '*.java' -print0 | sort -z |
  xargs -0 javac --release 21 -encoding UTF-8 -Xlint:all -Werror -d build/java
