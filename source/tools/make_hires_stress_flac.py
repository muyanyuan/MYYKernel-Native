#!/usr/bin/env python3
"""Generate guarded 24-bit FLAC test media using independent Xiph flac CLI.
Digital qualification only; not a headphone or analog listening test.
"""
import argparse
import hashlib
import json
import shutil
import subprocess
import tempfile
import wave
import zlib
from pathlib import Path
from make_hires_stress_wav import pattern


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--rate', type=int, choices=(88200,96000,176400,192000,352800,384000), default=384000)
    p.add_argument('--seconds', type=int, default=5)
    p.add_argument('--blocksize', type=int, choices=(256,512,576,1024,1152,2048,2304,4096,4608), default=1024)
    p.add_argument('--compression', type=int, choices=range(9), default=0)
    p.add_argument('--output', type=Path)
    a = p.parse_args()
    if not 1 <= a.seconds <= 600:
        p.error('--seconds must be 1..600')
    enc = shutil.which('flac')
    if not enc:
        p.error('Xiph flac executable must be installed and available in PATH')
    output = a.output or Path(f'MYY_{a.rate}_24b_stereo_{a.seconds}s_B{a.blocksize}_C{a.compression}_STRESS.flac')
    if output.suffix.lower() != '.flac' or output.exists() or output.with_suffix('.json').exists():
        p.error('choose a new .flac output path (no overwrite)')
    frames = a.seconds*a.rate
    raw, slots = pattern(24)
    data_crc = slot_crc = 0
    md5 = hashlib.md5()
    with tempfile.TemporaryDirectory() as tmp:
        wav = Path(tmp)/'source.wav'
        with wave.open(str(wav), 'wb') as f:
            f.setparams((2,3,a.rate,frames,'NONE','not compressed'))
            remaining = frames
            while remaining:
                take = min(remaining,65521)
                rb,sb = raw[:take*6],slots[:take*8]
                f.writeframesraw(rb)
                data_crc=zlib.crc32(rb,data_crc);slot_crc=zlib.crc32(sb,slot_crc);md5.update(rb)
                remaining-=take
        candidate = Path(tmp)/'output.flac'
        subprocess.run([enc,'-s','--lax',f'-{a.compression}',f'--blocksize={a.blocksize}','--no-padding','--no-seektable','-o',str(candidate),str(wav)],check=True)
        subprocess.run([enc,'-s','--lax','-t',str(candidate)],check=True)
        with candidate.open('rb') as f: head=f.read(42)
        assert head[:4]==b'fLaC' and head[4]&127==0 and int.from_bytes(head[5:8],'big')==34
        lo=int.from_bytes(head[8:10],'big');hi=int.from_bytes(head[10:12],'big');max_bytes=int.from_bytes(head[15:18],'big')
        assert lo==hi==a.blocksize and 0<max_bytes<=32768 and head[26:42]==md5.digest(), 'encoder output outside guarded profile'
        manifest=dict(file=output.name,rate=a.rate,bits=24,channels=2,seconds=a.seconds,frames=frames,retired=frames,blocksize=a.blocksize,max_compressed_frame=max_bytes,compression=a.compression,file_bytes=candidate.stat().st_size,data_crc=f'{data_crc:08x}',slot_crc=f'{slot_crc:08x}',md5=md5.hexdigest(),underrun=0,crc_err=0,irq_fault=0,scope='DIGITAL_ONLY_EXPECTED_NOT_DEVICE_RESULT')
        with output.open('xb') as f, candidate.open('rb') as src: shutil.copyfileobj(src,f)
    with output.with_suffix('.json').open('x',encoding='utf-8') as f: json.dump(manifest,f,indent=2);f.write('\n')
    print(json.dumps(manifest,indent=2))

if __name__=='__main__': main()
