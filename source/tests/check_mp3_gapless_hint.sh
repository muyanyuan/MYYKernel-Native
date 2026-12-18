#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d);trap 'rm -rf "$T"' EXIT
${CC:-cc} -std=c11 -O2 -fsanitize=undefined -I kernel tests/test_mp3_gapless_hint.c kernel/mp3_stream.c -o "$T/test"
for ch in 1 2; do
 ffmpeg -y -nostdin -v error -f lavfi -i 'sine=frequency=997:sample_rate=44100:duration=1' -ac "$ch" "$T/in.wav"
 lame --silent "$T/in.wav" "$T/out.mp3"
 "$T/test" "$T/out.mp3"
 lame --silent -V 2 "$T/in.wav" "$T/out.mp3"
 "$T/test" "$T/out.mp3"
done
