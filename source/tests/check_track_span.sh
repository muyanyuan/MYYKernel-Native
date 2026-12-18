#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
for test in test_track_span test_sample_ledger test_source_control test_pcm_engine test_i2s_stream; do
  ${CC:-cc} -std=c11 -O2 -Wall -Wextra -I ports/s31 -I kernel "tests/$test.c" -o "$T/$test"
  "$T/$test"
done
