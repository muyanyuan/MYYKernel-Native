#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d);trap 'rm -rf "$T"' EXIT
H=third_party/minimp3
${CC:-cc} -std=c11 -O2 -fsanitize=undefined -I kernel -I ports/s31 tests/test_sample_ledger.c -o "$T/ledger"
"$T/ledger"
${CC:-cc} -std=c11 -O3 -ffp-contract=off -I kernel -I "$H" kernel/mp3_decoder.c kernel/mp3_stream.c tests/mp3_decode_cli.c -o "$T/decode"
${CC:-cc} -std=c11 -O3 -ffp-contract=off -DMYY_MP3_PLAYER=1 -DMYY_NORMAL_PLAYER=1 -DMYY_MP3_GAPLESS_TRIM=1 -I kernel -I ports/s31 -I "$H" kernel/mp3_decoder.c kernel/mp3_stream.c kernel/wav_pcm.c kernel/flac_pcm.c kernel/flac_md5.c kernel/fs_ro.c kernel/sd_native.c kernel/storage_ro.c ports/s31/wav_source.c tests/test_gapless_trim.c -o "$T/trim"
for spec in '32000 1 1' '44100 2 1' '48000 2 1' '44100 2 3'; do
 set -- $spec;rate=$1;ch=$2;sec=$3;expected=$((rate*sec))
 python3 - "$T/in.wav" "$rate" "$ch" "$sec" <<'PY'
import sys, wave, random, array
path, rate, ch, seconds = sys.argv[1], *map(int,sys.argv[2:])
r=random.Random(rate+seconds); a=array.array('h',(r.randrange(-16000,16000) for _ in range(rate*ch*seconds)))
if sys.byteorder!='little': a.byteswap()
with wave.open(path,'wb') as f:
 f.setnchannels(ch); f.setsampwidth(2); f.setframerate(rate); f.writeframes(a.tobytes())
PY
 for mode in cbr vbr; do
  if [ "$mode" = cbr ]; then lame --silent "$T/in.wav" "$T/file.mp3";else lame --silent -V 2 "$T/in.wav" "$T/file.mp3";fi
  "$T/decode" "$T/file.mp3" "$T/raw"
  "$T/trim" "$T/file.mp3" "$T/raw" "$expected" 1
  ffmpeg -y -nostdin -v error -i "$T/file.mp3" -f s24le -acodec pcm_s24le "$T/ref"
  python3 - "$T/raw" "$T/ref" "$ch" "$expected" <<'PY'
import sys
from pathlib import Path
raw,ref=map(lambda p:Path(p).read_bytes(),sys.argv[1:3]);ch,n=map(int,sys.argv[3:])
assert len(ref)==n*ch*3
start=2257*ch*3; crop=raw[start:start+len(ref)]
assert len(crop)==len(ref)
def samples(b): return (int.from_bytes(b[i:i+3],'little',signed=True) for i in range(0,len(b),3))
err=max(abs(x-y) for x,y in zip(samples(crop),samples(ref)))
assert err<256,err
print("PASS minimp3/FFmpeg sample alignment: start=2257, samples=%d, max 24-bit LSB difference=%d"%(n,err))
PY
 done
done
# Mismatch: change declared Xing frame count, not actual MPEG frames.
python3 - "$T/file.mp3" "$T/bad.mp3" <<'PY'
from pathlib import Path
import sys
b=bytearray(Path(sys.argv[1]).read_bytes());off=next(b.find(t) for t in (b'Xing',b'Info') if b.find(t)>=0); assert int.from_bytes(b[off+4:off+8],'big')&1
v=int.from_bytes(b[off+8:off+12],'big');b[off+8:off+12]=(v+1).to_bytes(4,'big');Path(sys.argv[2]).write_bytes(b)
PY
"$T/trim" "$T/bad.mp3" "$T/raw" 0 0
ffmpeg -y -nostdin -v error -i "$T/in.wav" -c:a libmp3lame -write_xing 0 "$T/untagged.mp3"
"$T/trim" "$T/untagged.mp3" "$T/raw" 0 0
