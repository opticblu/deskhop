#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
build=$(mktemp -d)
trap 'rm -f "$build/receiver" "$build/gesture"; rmdir "$build"' EXIT
for suite in receiver gesture; do
    "${CC:-cc}" -std=c11 -Wall -Wextra -Werror -Isrc/include "tests/test_mx_$suite.c" -o "$build/$suite"
    "$build/$suite"
done
