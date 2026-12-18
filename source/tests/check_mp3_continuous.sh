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
${CC:-cc} -std=c11 -O2 -ffp-contract=off -Wall -Wextra -Wno-misleading-indentation -Wno-unused-function -fsanitize=undefined -DMYY_MP3_PLAYER=1 -DMYY_MP3_NEXT_PRIME=1 -DMYY_MP3_CONTINUOUS=1 -DMYY_NORMAL_PLAYER=1 -I kernel -I ports/s31 -I third_party/minimp3 -I "$T" kernel/mp3_decoder.c kernel/mp3_stream.c kernel/wav_pcm.c kernel/flac_pcm.c kernel/flac_md5.c kernel/fs_ro.c kernel/sd_native.c kernel/storage_ro.c ports/s31/wav_source.c tests/test_mp3_continuous.c -o "$T/test"
for mode in CBR VBR; do
for rate in 32000 44100 48000; do
  for ch in 1 2; do
    for spec in '991 a' '1207 b'; do
      set -- $spec
      if [ "$mode" = CBR ]; then set -- "$1" "$2" -b:a 128k -write_xing 0; else set -- "$1" "$2" -q:a 2 -write_xing 1; fi
      name=$2;freq=$1;shift 2
      ffmpeg -y -nostdin -v error -f lavfi -i "sine=frequency=$freq:sample_rate=$rate:duration=0.90" -ac "$ch" -c:a libmp3lame "$@" "$T/$name.mp3"
    done
    echo "MODE=$mode"; "$T/test" "$T/a.mp3" "$T/b.mp3" "$rate" "$ch"
  done
done
done
