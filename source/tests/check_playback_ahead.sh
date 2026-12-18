#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d);trap 'rm -rf "$T"' EXIT
for active in 0 1; do
    ${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -DMYY_STORAGE_HOST_TEST -DMYY_SD_ASYNC_PROBE=1 -DMYY_SD_ASYNC_PLAY=$active -DMYY_NORMAL_PLAYER=1 -I kernel -I ports/s31 kernel/fs_ro.c kernel/sd_native.c kernel/storage_ro.c ports/s31/sd_resident.c tests/test_storage_resident.c -o "$T/check"
    "$T/check"
done
