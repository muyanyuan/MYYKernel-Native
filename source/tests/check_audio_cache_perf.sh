#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I kernel -I ports/s31 kernel/fs_ro.c kernel/sd_native.c kernel/storage_ro.c tests/test_audio_cache_perf.c -o "$T/check"
"$T/check"
