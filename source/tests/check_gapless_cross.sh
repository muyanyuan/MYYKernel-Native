#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d);trap 'rm -rf "$T"' EXIT
python3 - "$T/cross_production.inc" <<'PY'
from pathlib import Path
import sys
s=Path('ports/s31/i2s_probe.c').read_text()
start=s.index('static myy_wav_successor cross_next;'); end=s.index('\n#endif\n#if MYY_MP3_PLAYER',start)
crc=s.index('static uint32_t wav_crc_bytes('); crc_end=s.index('\n#endif',crc)
fill=s.index('static bool pcm_fill('); fill_end=s.index('static bool pcm_check(',fill)
cursor=s.index('static myy_track_cursor source_cursor('); cursor_end=s.index('\n#if MYY_WAV_CONTINUOUS',cursor)
take=s.index('bool myy_s31_source_cross_take('); take_end=s.index('\n#endif',take)
position=s.index('static uint64_t source_position('); position_end=s.index('unsigned myy_s31_source_progress(',position)
account=s.index('        uint64_t retired=source_ctl.retired;'); account_end=s.index('        esp_rom_printf("MYYK SOURCE ACCOUNT',account)
Path(sys.argv[1]).write_text(s[start:end]+'\n'+s[crc:crc_end]+'\n'+s[fill:fill_end]+'\n'+s[cursor:cursor_end]+'\n'+s[s.index("void myy_s31_source_cross_offer("):take_end]+'\n'+s[position:position_end]+'\nstatic unsigned check_account(unsigned result){const char *reason=0;\n'+s[account:account_end]+'\n(void)reason;return result;}\n')
PY
${CC:-cc} -std=c11 -O2 -ffp-contract=off -Wall -Wextra -Wno-misleading-indentation -Wno-unused-function -fsanitize=undefined -DMYY_MP3_GAPLESS_TRIM=1 -DMYY_CROSS_FORMAT=1 -DMYY_FLAC_CONTINUOUS=1 -DMYY_MP3_PLAYER=1 -DMYY_MP3_NEXT_PRIME=1 -DMYY_MP3_CONTINUOUS=1 -DMYY_NORMAL_PLAYER=1 -I kernel -I ports/s31 -I third_party/minimp3 -I "$T" kernel/mp3_decoder.c kernel/mp3_stream.c kernel/wav_pcm.c kernel/flac_pcm.c kernel/flac_md5.c kernel/fs_ro.c kernel/sd_native.c kernel/storage_ro.c ports/s31/wav_source.c tests/test_gapless_cross.c -o "$T/test"
for rate in ${MYY_TEST_RATES:-32000 44100 48000}; do
 for ch in ${MYY_TEST_CHANNELS:-1 2}; do
    ffmpeg -y -nostdin -v error -f lavfi -i "sine=frequency=991:sample_rate=$rate:duration=0.70" -ac "$ch" -c:a pcm_s24le "$T/a.wav"
    ffmpeg -y -nostdin -v error -f lavfi -i "sine=frequency=1207:sample_rate=$rate:duration=0.70" -ac "$ch" -f s24le "$T/b.raw"
    flac -f -s --force-raw-format --endian=little --sign=signed --channels="$ch" --bps=24 --sample-rate="$rate" --blocksize=4096 --no-padding --no-seektable -o "$T/b.flac" "$T/b.raw"
    ffmpeg -y -nostdin -v error -f lavfi -i "sine=frequency=777:sample_rate=$rate:duration=0.90" -ac "$ch" -c:a pcm_s16le "$T/c.wav"
    if [ "${MYY_TEST_VBR:-0}" = 1 ]; then
        lame --silent -V 6 --resample "$((rate/1000)).$((rate%1000/100))" "$T/c.wav" "$T/c.mp3"
    else
        lame --silent -b 96 --resample "$((rate/1000)).$((rate%1000/100))" "$T/c.wav" "$T/c.mp3"
    fi
    "$T/test" "$T/a.wav" "$T/b.flac" "$T/c.mp3" "$rate" "$ch"
 done
done
