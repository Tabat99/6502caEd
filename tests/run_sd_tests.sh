#!/usr/bin/env bash
set -euo pipefail
project_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
test_dir="$(mktemp -d "${TMPDIR:-/tmp}/6502caed-sd-tests.XXXXXX")"
trap 'rm -rf "$test_dir"' EXIT
"${CC:-cc}" -std=gnu11 -Wall -Wextra -Werror \
  -I "$project_dir/6502caEd/sim" \
  "$project_dir/tests/sd_spi_test.c" "$project_dir/6502caEd/sim/sd.c" \
  -o "$test_dir/sd_spi_test"
"$test_dir/sd_spi_test" "$test_dir/disposable.img"
