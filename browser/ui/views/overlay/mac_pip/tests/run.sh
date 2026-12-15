#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
flags=(-std=c++17 -Wall -Wextra -Wpedantic -Werror -I .)
case "${1:-}" in
  --sanitize)
    flags+=(-g -O1 -fno-omit-frame-pointer -fsanitize=address,undefined,float-cast-overflow -fno-sanitize-recover=all)
    if [[ $(uname -s) == Linux ]]; then flags+=(-no-pie); fi ;;
  "") flags+=(-O2) ;;
  *) echo "Usage: tests/run.sh [--sanitize]" >&2; exit 2 ;;
esac
for name in geometry_test state_test; do
  "${CXX:-c++}" "${flags[@]}" "tests/$name.cc" -o "$out/$name"
  "$out/$name"
done
