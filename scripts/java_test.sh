#!/usr/bin/env bash
# Compiles java/test and runs it with the JUnit 5 console launcher. Run scripts/java_build.sh first.
# The launcher is one jar; it is downloaded once into third_party/ (git-ignored) and its SHA-256 is
# checked on every run (docs/DATA.md section 5). Further arguments go to the launcher.
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/.."

version=1.14.5
sha256=beab16fb1a3e7d474e5831a9d6411f31c2e6f58b3b3330e4fd6dd84a296211fb
name=junit-platform-console-standalone-$version.jar
jar=third_party/$name
url=https://repo1.maven.org/maven2/org/junit/platform/junit-platform-console-standalone/$version/$name

checksum() {
  if command -v sha256sum >/dev/null; then sha256sum "$1"; else shasum -a 256 "$1"; fi | cut -d ' ' -f 1
}

if [[ ! -f build/java/irr/Main.class ]]; then
  echo "build/java is empty: run scripts/java_build.sh first" >&2
  exit 1
fi

if [[ ! -f $jar ]]; then
  mkdir -p third_party
  curl --fail --silent --show-error --location --output "$jar.part" "$url"
  mv "$jar.part" "$jar"
fi
found=$(checksum "$jar")
if [[ $found != "$sha256" ]]; then
  echo "$jar: SHA-256 is $found, expected $sha256; delete the file and run again" >&2
  exit 1
fi

mkdir -p build/java-test
find build/java-test -name '*.class' -delete
find java/test -name '*.java' -print0 | sort -z |
  xargs -0 javac --release 21 -encoding UTF-8 -Xlint:all -Werror \
    -cp "build/java:$jar" -d build/java-test
java -Xmx3g -jar "$jar" execute --class-path build/java:build/java-test \
  --scan-class-path build/java-test --fail-if-no-tests --disable-banner --details=summary \
  --disable-ansi-colors "$@"
