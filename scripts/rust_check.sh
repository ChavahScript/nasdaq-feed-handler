#!/usr/bin/env bash
# Format, lint and test the Rust workspace, as CI does. Needs cargo (rustup.rs or Homebrew `rust`) and no data file.
#
#   scripts/rust_check.sh [--table results/rust-tests.txt]
#
# With --table the lines of `cargo test` that name a test or a result are written to that file.
set -euo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")/.."
table=
if [ "${1:-}" = --table ]; then table=${2:?--table needs a file}; fi
command -v cargo >/dev/null || { echo "rust_check: cargo is not installed (https://rustup.rs)" >&2; exit 1; }
manifest=rust/Cargo.toml
cargo --version
cargo fmt --manifest-path $manifest --all --check
cargo clippy --manifest-path $manifest --workspace --all-targets --locked -- -D warnings
if [ -n "$table" ]; then
  mkdir -p "$(dirname "$table")"
  {
    echo "# $(cargo --version); cargo test --manifest-path rust/Cargo.toml --workspace --locked"
    cargo test --manifest-path $manifest --workspace --locked -- --test-threads=1 2>&1 | grep -E '^(test |test result|     Running )' | sed -E 's/ finished in [0-9.]+s//; s/ \(.*target.*\)//'
  } >"$table"
  tail -n +2 "$table" | grep -c '^test .* \.\.\. ok$' | sed 's/^/tests passed: /'
  ! grep -E 'FAILED|failed; [1-9]' "$table"
else
  cargo test --manifest-path $manifest --workspace --locked
fi
