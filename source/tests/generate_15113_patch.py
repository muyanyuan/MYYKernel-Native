from pathlib import Path
import struct, math, subprocess, tempfile
p=Path('kernel/flac_perf_fixture.h')
with tempfile.TemporaryDirectory() as d:
 r=Path(d)/'x.raw'; f=Path(d)/'x.flac'
 pcm=b''.join(struct.pack('<ii',int(1800000000*math.sin(i*.031)),int(1700000000*math.sin(i*.033))) for i in range(16384))
 r.write_bytes(pcm)
 subprocess.run(['flac','-s','-f','-8','--lax','--verify','--no-padding','--no-seektable','--blocksize=4096','--force-raw-format','--endian=little','--sign=signed','--channels=2','--bps=32','--sample-rate=48000','-o',str(f),str(r)],check=True)
 data=f.read_bytes(); p.write_text('/* Xiph FLAC -8, four 4096-sample stereo tone blocks. */\nstatic const uint8_t perf_fixture[]={\n'+''.join(' '+','.join(f'0x{x:02x}' for x in data[i:i+16])+',\n' for i in range(0,len(data),16))+'};\n')
print(len(data))
