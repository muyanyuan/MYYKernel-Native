#!/usr/bin/env python3
"""Real player source and raw/slot packing, synthetic exFAT, UBSan."""
import os, pathlib, tempfile, subprocess, random, math, struct
root=pathlib.Path(__file__).resolve().parents[1]
os.environ['UBSAN_OPTIONS']='halt_on_error=1'
def run(*args): subprocess.run(args,check=True)
with tempfile.TemporaryDirectory() as td:
    d=pathlib.Path(td); exe=d/'source'; enc=d/'in.flac'; raw=d/'in.raw'
    run(os.environ.get('CC','cc'),'-std=c11','-Wall','-Wextra','-Werror','-O2','-fsanitize=undefined','-DMYY_NORMAL_PLAYER=1',*(['-DMYY_TEST_UNALIGNED=1'] if os.environ.get('MYY_TEST_UNALIGNED') else []),'-I',str(root/'kernel'),'-I',str(root/'ports/s31'),*[str(root/p) for p in ('tests/test_wide_source.c','kernel/fs_ro.c','kernel/sd_native.c','kernel/storage_ro.c','kernel/wav_pcm.c','kernel/flac_pcm.c','kernel/flac_md5.c','ports/s31/wav_source.c')],'-o',str(exe))
    rng=random.Random(15112); cases=0
    for rate in (32000,44100,48000,96000,192000,384000):
      for ch in (1,2):
       for block in (192,1024,4096):
        b=bytearray()
        for i in range(8195):
            x=([-2147483648,2147483647,0,-1][i%4] if block==192 else rng.randrange(-2147483648,2147483648) if block==1024 else int(2147483647*.97*math.sin(i*.027)))
            y=~x if block!=1024 else rng.randrange(-2147483648,2147483648)
            for v in ([x] if ch==1 else [x,y]):b+=struct.pack('<i',v)
        raw.write_bytes(b)
        run('flac','-s','-f','--lax','-8','--verify',f'--blocksize={block}',f'--seekpoint={block*2}','--no-padding','--force-raw-format','--endian=little','--sign=signed',f'--channels={ch}','--bps=32',f'--sample-rate={rate}','-o',str(enc),str(raw))
        print(f"CASE {rate} {ch} {block}",flush=True)
        run(str(exe),str(enc),str(raw));cases+=1
    print(f'PASS {cases} complete 32-bit source cases (4 read/seek transactions each); no hardware or real-time claim',flush=True)
