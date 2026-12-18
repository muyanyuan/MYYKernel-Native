#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
for f in test_flac_bitreader test_wide_predict_bounds test_flac_range_interval; do
  ${CC:-cc} -std=c11 -O2 -Wall -Wextra -Werror -fsanitize=undefined -I kernel "tests/$f.c" kernel/wav_pcm.c -o "$T/$f"
  UBSAN_OPTIONS=halt_on_error=1 "$T/$f"
done
