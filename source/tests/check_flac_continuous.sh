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
Path(sys.argv[1]).write_text(s[start:end]+'\n'+s[crc:crc_end]+'\n'+s[fill:fill_end]+'\n'+s[cursor:cursor_end]+'\n'+s[take:take_end]+'\n'+s[position:position_end]+'\nstatic unsigned check_account(unsigned result){const char *reason=0;\n'+s[account:account_end]+'\n(void)reason;return result;}\n')
PY
${CC:-cc} -std=c11 -O2 -Wall -Wextra -Wno-misleading-indentation -Wno-unused-function -fsanitize=undefined -DMYY_FLAC_CONTINUOUS=1 -DMYY_NORMAL_PLAYER=1 -I kernel -I ports/s31 -I "$T" kernel/wav_pcm.c kernel/flac_pcm.c kernel/flac_md5.c kernel/fs_ro.c kernel/sd_native.c kernel/storage_ro.c ports/s31/wav_source.c tests/test_flac_continuous.c -o "$T/test"
for rate in ${MYY_TEST_RATES:-32000 44100 48000}; do
 for ch in ${MYY_TEST_CHANNELS:-1 2}; do
  for bits in ${MYY_TEST_BITS:-16 24}; do
   for spec in '991 a' '1207 b'; do
    set -- $spec
    # Floating-point source keeps real 24-bit low-order data; stereo channels differ.
    expr="0.13*sin(2*PI*$1*t)+0.0000013*sin(2*PI*123.7*t)"
    if [ "$ch" = 2 ]; then expr="$expr|0.11*sin(2*PI*($1+47)*t)+0.0000017*sin(2*PI*193.1*t)"; fi
    ffmpeg -y -nostdin -v error -f lavfi -i "aevalsrc=$expr:s=$rate:d=0.70" -ac "$ch" -f "s${bits}le" "$T/$2.raw"
    flac -f -s --force-raw-format --endian=little --sign=signed --channels="$ch" --bps="$bits" --sample-rate="$rate" --blocksize="${MYY_TEST_BLOCKSIZE:-4096}" --no-padding --no-seektable -o "$T/$2.flac" "$T/$2.raw"
   done
   echo "BITS=$bits"; "$T/test" "$T/a.flac" "$T/b.flac" "$rate" "$ch" "$T/a.raw" "$T/b.raw"
  done
 done
done
