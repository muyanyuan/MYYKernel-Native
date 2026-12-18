#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d);trap 'rm -rf "$T"' EXIT
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I kernel kernel/fs_ro.c kernel/sd_native.c kernel/storage_ro.c tests/test_cache_read.c -o "$T/test_cache"
"$T/test_cache"
