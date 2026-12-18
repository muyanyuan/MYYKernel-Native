#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d);trap 'rm -rf "$T"' EXIT
cc -std=c11 -O2 -Wall -Wextra -Werror -pthread -fsanitize=undefined -I ports/s31 tests/test_pcm_verify_async.c -o "$T/test"
UBSAN_OPTIONS=halt_on_error=1 "$T/test"
