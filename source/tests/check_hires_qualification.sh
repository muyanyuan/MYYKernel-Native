#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d);trap 'rm -rf "$T"' EXIT
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I ports/s31 tests/test_hires_qualification.c -o "$T/t"
"$T/t"
python3 - <<'PY'
from pathlib import Path
src=Path('ports/s31/i2s_probe.c').read_text()
assert src.index('bool vq_stopped=pcm_vq_stop();')<src.index('qual=myy_hires_qualify(&audit,&audit_faults)')
assert src.index('if(prechecked==MYY_VERIFY_WAIT)sync_tail++;')<src.index('qual=myy_hires_qualify(&audit,&audit_faults)')
assert src.index('if(!source_keep_decoder||result!=4u)myy_wav_close(&wav_src);')<src.index('qual=myy_hires_qualify(&audit,&audit_faults)')
assert 'if(qual==MYQ_FAIL&&(result==2u||result==4u||result==5u))' in src
assert 'wav_prefix=wav_src.info.bits!=32u&&' in src
print('PASS stopped-only audit, independent CRC32 coverage and retained mute')
PY
