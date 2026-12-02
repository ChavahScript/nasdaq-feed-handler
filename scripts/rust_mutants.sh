#!/usr/bin/env bash
# One-edit mutants of the Rust book. Each is built in a copy under build/rust_mutants and run on the first
# 3,000,000 messages of the recorded day; it is caught if its hash log or its printed lines differ from the Java
# book's on the same prefix. Local only: needs the data file and the Java build.
#
#   scripts/rust_mutants.sh [--out results/rust-mutants.json]
#
# Exit code 0: every mutant caught. 2: at least one survived.
set -euo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")/.."
data=data/20191230.BX_ITCH_50.gz out=results/rust-mutants.json limit=3000000
[ "${1:-}" = --out ] && out=${2:?--out needs a value}
[ -f "$data" ] || { echo "rust_mutants: $data is not there" >&2; exit 1; }
[ -f build/java/irr/Main.class ] || { echo "rust_mutants: run scripts/java_build.sh first" >&2; exit 1; }
if command -v uv >/dev/null; then python="uv run --no-project --python 3.13 python"; else python=python3; fi

work=build/rust_mutants
mkdir -p "$work" "$(dirname "$out")"
export CARGO_TARGET_DIR=$PWD/$work/target
{ gzip -dc "$data" || true; } | java -Xmx3g -cp build/java irr.Main --limit $limit --hashlog "$work/java.hashlog" >"$work/java.txt"

: >"$work/mutants.tsv"
while IFS='|' read -r name file edit; do
  [ -n "$name" ] || continue
  dir=$work/$name
  find "$dir" -mindepth 0 -delete 2>/dev/null || true
  mkdir -p "$dir"
  cp -R rust/Cargo.toml rust/Cargo.lock rust/rustfmt.toml rust/irr-core rust/irr-book "$dir/"
  perl -0pi -e "$edit" "$dir/$file"
  if diff -q "rust/$file" "$dir/$file" >/dev/null; then echo "rust_mutants: $name changed nothing" >&2; exit 1; fi
  status=survived
  if cargo build --release --quiet -j4 --manifest-path "$dir/Cargo.toml" 2>"$work/$name.err"; then
    rc=0
    { gzip -dc "$data" || true; } | "$CARGO_TARGET_DIR/release/irr_book_rs" --limit $limit --hashlog "$dir/m.hashlog" >"$dir/m.txt" || rc=$?
    if [ "$rc" != 0 ] && [ "$rc" != 2 ]; then status=crashed
    elif ! cmp -s "$dir/m.hashlog" "$work/java.hashlog" || ! diff -q "$dir/m.txt" "$work/java.txt" >/dev/null; then status=caught; fi
  else
    status=did_not_build
  fi
  echo "$name $status"
  printf '%s\t%s\t%s\t%s\n' "$name" "$status" "$file" "$edit" >>"$work/mutants.tsv"
  find "$dir" -delete
done < <(grep -v '^#' scripts/rust_mutants.list)

$python - "$work/mutants.tsv" "$out" "$limit" "$(git rev-parse HEAD)" <<'PY'
import json, sys
tsv, out, limit, commit = sys.argv[1:]
rows = [dict(zip(("mutant", "status", "file", "edit"), l.rstrip("\n").split("\t"))) for l in open(tsv, encoding="utf-8")]
res = {"what": "one-edit mutants of the Rust book on the first %s messages of the recorded day, against the Java book" % limit,
       "command": "scripts/rust_mutants.sh", "commit": commit, "messages": int(limit),
       "mutants": len(rows), "caught": sum(r["status"] == "caught" for r in rows),
       "survived": [r["mutant"] for r in rows if r["status"] == "survived"],
       "did_not_build": [r["mutant"] for r in rows if r["status"] == "did_not_build"], "crashed": [r["mutant"] for r in rows if r["status"] == "crashed"], "list": rows}
json.dump(res, open(out, "w", encoding="utf-8"), indent=1)
open(out, "a", encoding="utf-8").write("\n")
print(json.dumps({k: res[k] for k in ("mutants", "caught", "survived", "crashed", "did_not_build")}))
sys.exit(0 if res["caught"] == res["mutants"] else 2)
PY
