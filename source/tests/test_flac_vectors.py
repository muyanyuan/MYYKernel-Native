#!/usr/bin/env python3
"""Independent reference encoder (Xiph flac), raw PCM comparisons. No firmware claims."""
import pathlib, tempfile, subprocess, wave, random, math, os, sys
root=pathlib.Path(__file__).resolve().parents[1]
def run(*args,**kw): return subprocess.run(args,check=True,**kw)
with tempfile.TemporaryDirectory() as td:
    d=pathlib.Path(td); exe=d/'decode'
    run(os.environ.get('CC','cc'),'-std=c11','-Wall','-Wextra','-Werror','-O2','-fsanitize=undefined','-I',str(root/'kernel'),str(root/'tests/flac_decode_cli.c'),str(root/'kernel/flac_pcm.c'),'-o',str(exe))
    rng=random.Random(125); cases=0
    for rate in (32000,44100,48000,88200,96000,176400,192000):
      for bits in (16,24):
       for ch in (1,2):
        for mode in ('constant','noise','tone'):
            n=8195; b=bits//8; lim=1<<(bits-1); raw=bytearray()
            for i in range(n):
                for c in range(ch):
                    x=0 if mode=='constant' else rng.randrange(-lim,lim) if mode=='noise' else int((lim//4)*math.sin(2*math.pi*(501+17*c)*i/rate)+(lim//8)*math.sin(2*math.pi*(1234+5*c)*i/rate))
                    if mode=='tone' and bits==24:x=x//16*16
                    raw+=x.to_bytes(b,'little',signed=True)
            wav=d/'in.wav'; enc=d/'in.flac'; out=d/'out.raw'
            with wave.open(str(wav),'wb') as f:f.setnchannels(ch);f.setsampwidth(b);f.setframerate(rate);f.writeframes(raw)
            run('flac','-f','-s','-8','--blocksize=4096','-o',str(enc),str(wav),stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
            run(str(exe),str(enc),str(out));assert out.read_bytes()==raw,(rate,bits,ch,mode);cases+=1
    # Last file has three frames. Corrupt CRC, truncation, trailing byte; each rejected.
    orig=enc.read_bytes()
    for bad in (orig[:-1],orig[:-1]+bytes([orig[-1]^1]),orig+b'\0'):
        enc.write_bytes(bad);r=subprocess.run([str(exe),str(enc),str(out)],stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL);assert r.returncode==1
    # Extra block sizes, compression levels, all reference stereo modes selected by encoder.
    for bs in (192,576,1024,4608,8192,16384):
      for level in ('-0','-5','-8'):
        run('flac','-f','-s','--lax',level,f'--blocksize={bs}','-o',str(enc),str(wav),stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
        run(str(exe),str(enc),str(out));assert out.read_bytes()==raw;cases+=1
    src=d/'source'; rawfile=d/'expected.raw';rawfile.write_bytes(raw)
    run(os.environ.get('CC','cc'),'-std=c11','-Wall','-Wextra','-Werror','-O2','-fsanitize=undefined','-I',str(root/'kernel'),'-I',str(root/'ports/s31'),*[str(root/p) for p in ('tests/test_flac_source.c','kernel/flac_pcm.c','kernel/flac_md5.c','kernel/wav_pcm.c','kernel/fs_ro.c','kernel/sd_native.c','kernel/storage_ro.c','ports/s31/wav_source.c')],'-o',str(src))
    run(str(src),str(enc),str(rawfile))
    run('flac','-f','-s','--lax','-8','--blocksize=1024','-o',str(enc),str(wav),stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
    run(str(src),str(enc),str(rawfile))
    # Fused raw/slot packing: verify mono duplication, 16-bit and 24-bit,
    # both small SRAM frames and ordinary PSRAM frames through actual source.
    for bits in (16,24):
      for ch in (1,2):
        b=bits//8; raw=bytearray()
        for i in range(2051):
          for c in range(ch):
            x=rng.randrange(-(1<<(bits-1)),1<<(bits-1));raw+=x.to_bytes(b,'little',signed=True)
        with wave.open(str(wav),'wb') as f:f.setnchannels(ch);f.setsampwidth(b);f.setframerate(48000);f.writeframes(raw)
        rawfile.write_bytes(raw)
        run('flac','-f','-s','--lax','-5','--blocksize=1024','-o',str(enc),str(wav),stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
        run(str(src),str(enc),str(rawfile))
    print(f'PASS {cases} independent FLAC vectors, exact PCM, CRC/truncation/trailing rejection (UBSan)')
