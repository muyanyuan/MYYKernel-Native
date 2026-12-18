#!/usr/bin/env python3
# Independent Xiph encoder. Reproduce boot fixture with real 384 kHz metadata.
from pathlib import Path
import random,struct,subprocess,tempfile,argparse
parser=argparse.ArgumentParser()
parser.add_argument("--full",action="store_true",help="Generate full host-only stress vector")
args=parser.parse_args()
block=4096 if args.full else 512
frames=block*2
root=Path(__file__).resolve().parents[1]
rng=random.Random(15127)
with tempfile.TemporaryDirectory() as td:
    raw=Path(td)/'high.raw'; enc=Path(td)/'high.flac'
    pcm=bytearray(); x=y=0
    for i in range(frames):
        if i<block:
            x=(x+rng.randrange(-16000000,16000001))//1
            x=max(-2000000000,min(2000000000,x));y=x+rng.randrange(-200000,200001)
        else:
            x=rng.randrange(-2147483648,2147483648);y=rng.randrange(-2147483648,2147483648)
        pcm.extend(struct.pack('<ii',x,y))
    raw.write_bytes(pcm)
    subprocess.run(['flac','-f','-s','--lax','-8','--verify',f'--blocksize={block}','--no-padding','--no-seektable','--force-raw-format','--endian=little','--sign=signed','--channels=2','--bps=32','--sample-rate=384000','-o',str(enc),str(raw)],check=True)
    data=enc.read_bytes()
    (root/('tests/flac_perf_high_fixture_full.h' if args.full else 'kernel/flac_perf_high_fixture.h')).write_text(f'/* Xiph FLAC, seed 15127, {frames} stereo 32-bit frames @ 384000 Hz. */\n#define PERF_HIGH_FRAMES {frames}u\nstatic const unsigned char perf_high_fixture[]={{\n'+''.join('    '+','.join('0x%02x'%v for v in data[i:i+16])+',\n' for i in range(0,len(data),16))+'};\n')
