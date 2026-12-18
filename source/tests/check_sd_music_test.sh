#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d);trap 'rm -rf "$T"' EXIT
cat > "$T/t.c" <<'C'
#include <stdbool.h>
#include <assert.h>
#include <stdio.h>
C
sed -n '/^static bool sd_test_name(/,/^}/p' ports/s31/amoled_probe.c >> "$T/t.c"
cat >> "$T/t.c" <<'C'
int main(void){assert(sd_test_name("MYYTEST.FLAC"));assert(sd_test_name("myytest.flac"));assert(!sd_test_name("MYYTEST.FLAC.bak"));assert(!sd_test_name("MYYTEST.WAV"));assert(!sd_test_name("MYYTEST"));assert(!sd_test_name(""));puts("PASS exact case-insensitive marker matching");}
C
cc -std=c11 -Wall -Wextra -Werror "$T/t.c" -o "$T/t"; "$T/t"
python3 - <<'PY2'
from pathlib import Path
ui=Path('ports/s31/amoled_probe.c').read_text(); src=Path('ports/s31/i2s_probe.c').read_text(); wav=Path('ports/s31/wav_source.c').read_text(); sd=Path('ports/s31/sd_resident.c').read_text()
assert 'myy_wav_flac32_perf(' not in ui and 'myy_wav_flac32_overlap_work(' not in sd
assert 'sd_test_request&&(!wav_src.flac||wav_src.info.bits!=32u||wav_src.info.rate!=384000u||wav_src.info.channels!=2u)' in src
assert 'qual=myy_hires_qualify(&audit,&audit_faults)' in src
assert 'wav_prefix=wav_src.info.bits!=32u&&' in src
assert 'if(!MYY_NORMAL_PLAYER)myy_thread_audio_window(' in ui
assert src.index('MYYK FLAC32 ARM MUTED=1')<src.index('stream_state=1u;')
assert 'MYYK FLAC32 LIVE MUTED' not in src
assert 'myy_wav_hires_wide_step(&wav_src,frames,&decoded)' in src
assert 'if(!sd_test_active&&myy_s31_wav_active()' in ui
assert 'sd_test_entries<256u' in ui and 'sd_test_scanned=true;' in ui
assert 'if(media_request){myy_s31_stream_cancel();sd_test_active=false;' in ui
assert '#ifndef ESP_PLATFORM\n#include "flac_wide_fixture.h"' in Path('kernel/flac_pcm.c').read_text()
assert 'flac_perf_fixture.h' not in wav
print('PASS source audit: exact format, hardware gate, muted output, MD5, opt-in, cancellation, no embedded audio')
PY2
