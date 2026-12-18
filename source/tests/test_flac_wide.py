#!/usr/bin/env python3
"""32-bit software qualification only: no DAC, no target performance claim."""
import os, pathlib, tempfile, subprocess, random, math, struct, sys
from make_flac_wide_fixture import vector
root=pathlib.Path(__file__).resolve().parents[1]
os.environ['UBSAN_OPTIONS']='halt_on_error=1'
def run(*args,**kw):return subprocess.run(args,check=True,**kw)
with tempfile.TemporaryDirectory() as td:
    d=pathlib.Path(td); exe=d/'wide'; enc=d/'in.flac'; raw=d/'in.raw'; out=d/'out.raw'
    run(os.environ.get('CC','cc'),'-std=c11','-Wall','-Wextra','-Werror','-O2','-fsanitize=undefined','-I',str(root/'kernel'),*[str(root/p) for p in ('tests/flac_wide_cli.c','kernel/flac_pcm.c','kernel/flac_md5.c')],'-o',str(exe))
    run(str(exe)); print('PASS boot fixture four stereo modes, signed extrema, CRC rejection (sync + sliced)',flush=True)
    data,pcm=vector();enc.write_bytes(data);run('flac','-s','-t',str(enc));run(str(exe),str(enc),str(out));assert out.read_bytes()==pcm
    print('PASS independent hand-built 33-bit side extrema fixture (also Xiph verified)',flush=True)
    rng=random.Random(1511); cases=0; seeks=0
    for rate in (32000,44100,48000,96000,192000,384000):
      for ch in (1,2):
       for mode in ('constant','random','ramp','tone','anti','wasted'):
        n=8195; b=bytearray()
        for i in range(n):
            x={'constant':-(1<<31),'random':rng.randrange(-(1<<31),1<<31),'ramp':(i-4096)*200003,'tone':int(0.8*((1<<31)-1)*math.sin(i*0.037)),'anti':(1<<31)-1 if i%2 else -(1<<31),'wasted':int(30000000*math.sin(i*.018))*64}[mode]
            y=(~x if mode in ('anti','tone') else (rng.randrange(-(1<<31),1<<31) if mode=='random' else x+1 if mode=='ramp' else x))
            for v in ([x] if ch==1 else [x,y]):b+=struct.pack('<i',v)
        raw.write_bytes(b)
        run('flac','-f','-s','--lax','-8','--verify','--blocksize=4096','--seekpoint=4096','--force-raw-format','--endian=little','--sign=signed',f'--channels={ch}','--bps=32',f'--sample-rate={rate}','-o',str(enc),str(raw))
        run(str(exe),str(enc),str(out));assert out.read_bytes()==b,(rate,ch,mode);cases+=1
        run(str(exe),str(enc),str(out),'5000');assert out.read_bytes()==b[5000*ch*4:];seeks+=1
    # Exercise larger and smaller frame sizes and alternate encoder choices.
    for block in (192,1024,4608,8192,16384):
      for level in ('-0','-5','-8'):
        run('flac','-f','-s','--lax',level,'--verify',f'--blocksize={block}','--force-raw-format','--endian=little','--sign=signed','--channels=2','--bps=32','--sample-rate=48000','-o',str(enc),str(raw))
        run(str(exe),str(enc),str(out));assert out.read_bytes()==b;cases+=1
    orig=enc.read_bytes()
    for bad in (orig[:-1],orig[:-1]+bytes([orig[-1]^1]),orig+b'\0'):
        enc.write_bytes(bad);assert subprocess.run([str(exe),str(enc),str(out)]).returncode==1
    print(f'PASS {cases} Xiph 32-bit vectors + {seeks} indexed suffix tests; exact PCM and MD5; 3 malformed stream rejections; UBSan',flush=True)
