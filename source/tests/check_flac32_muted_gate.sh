#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
cat > "$T/t.c" <<'C'
#include <stdbool.h>
#include <assert.h>
#include <stdio.h>
static bool card_path_qualified,async_ready,supported;
static bool myy_sd_resident_async_can_start(void){return async_ready;}
typedef struct {bool flac;struct {unsigned bits,rate;} info;} test_source;
static test_source wav_src;
static bool myy_wav_hires_flac_supported(const test_source *s){assert(s==&wav_src);return supported;}
C
sed -n '/^bool myy_sd_resident_flac32_ready(void)/p' ports/s31/sd_resident.c >> "$T/t.c"
sed -n '/^static bool source_wide_muted(void)/p' ports/s31/i2s_probe.c >> "$T/t.c"
cat >> "$T/t.c" <<'C'
int main(void){
 for(unsigned mask=0;mask<64;mask++){
  card_path_qualified=!!(mask&1);async_ready=!!(mask&2);supported=!!(mask&4);wav_src.flac=!!(mask&8);wav_src.info.bits=mask&16?32:24;wav_src.info.rate=mask&32?384000:192000;
  assert(myy_sd_resident_flac32_ready()==((mask&3)==3));
  assert(source_wide_muted()==(mask==63));
 }
 puts("PASS 64 muted FLAC32 admission combinations (actual predicates, mocked runtime)");
}
C
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 "$T/t.c" -o "$T/t"; "$T/t"
python3 - <<'PY'
from pathlib import Path
sd=Path('ports/s31/sd_resident.c').read_text(); i2s=Path('ports/s31/i2s_probe.c').read_text()
assert 'card_path_qualified=overlap_ok&&overlap_sd_ok;' in sd
assert 'report_pending=false;card_path_qualified=false;st_offline' in sd
assert 'ahead_enabled=false;card_path_qualified=false;' in sd
assert 'myy_wav_flac32_card_authorize((pass&1u)&&highpass==0x0fu&&soak&&restore);' in i2s
assert i2s.count('if(wav_src.info.bits==32u&&!source_wide_muted())')==2
print('PASS source audit: reset, cleanup, 384k payload, entry and launch guards')
PY
