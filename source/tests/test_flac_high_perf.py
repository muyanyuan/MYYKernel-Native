#!/usr/bin/env python3
"""Verify the actual embedded high-rate fixture against independent Xiph PCM."""
import os,re,subprocess,tempfile
from pathlib import Path
root=Path(__file__).resolve().parents[1]
import sys
full='--full' in sys.argv
frames=8192 if full else 1024
header=(root/('tests/flac_perf_high_fixture_full.h' if full else 'kernel/flac_perf_high_fixture.h')).read_text()
with tempfile.TemporaryDirectory() as d:
    d=Path(d); f=d/'high.flac'; expected=d/'expected.raw'; result=d/'result.raw'; exe=d/'decoder'
    f.write_bytes(bytes(int(v,16) for v in re.findall(r'0x([0-9a-f]{2})',header)))
    def run(*args,**kw):return subprocess.run(args,check=True,**kw)
    assert subprocess.check_output(['metaflac','--show-sample-rate',str(f)]).strip()==b'384000'
    assert subprocess.check_output(['metaflac','--show-bps',str(f)]).strip()==b'32'
    assert subprocess.check_output(['metaflac','--show-total-samples',str(f)]).strip()==str(frames).encode()
    run('flac','-s','-t',str(f));run('flac','-s','-d','--force-raw-format','--endian=little','--sign=signed','-o',str(expected),str(f))
    run('cc','-std=c11','-Wall','-Wextra','-Werror','-O2','-fsanitize=undefined','-I',str(root/'kernel'),*[str(root/p) for p in ('tests/flac_wide_cli.c','kernel/flac_pcm.c','kernel/flac_md5.c')],'-o',str(exe))
    for sliced in (False,True):
        env=dict(os.environ,UBSAN_OPTIONS='halt_on_error=1');env.pop('MYY_TEST_WIDE_SLICED',None)
        if sliced:env['MYY_TEST_WIDE_SLICED']='1'
        run(str(exe),str(f),str(result),env=env);assert result.read_bytes()==expected.read_bytes()
        print(f'PASS {"host full" if full else "embedded compact"} 384000 Hz / 32 bit / {frames}-frame fixture, exact Xiph PCM and MD5, sliced={sliced}')
