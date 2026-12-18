#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
T=$(mktemp -d);trap 'rm -rf "$T"' EXIT
export UBSAN_OPTIONS=halt_on_error=1
${CC:-cc} -std=c11 -Wall -Wextra -Werror -O2 -fsanitize=undefined -I kernel tests/flac_wide_cli.c kernel/flac_pcm.c kernel/flac_md5.c -o "$T/wide"
python3 - "$T/in.raw" <<'PY'
import random,sys
r=random.Random(151250)
open(sys.argv[1],'wb').write(r.randbytes(8195*8))
PY
flac -f -s --lax -0 --blocksize=4096 --no-padding --no-seektable --force-raw-format --endian=little --sign=signed --channels=2 --bps=32 --sample-rate=384000 -o "$T/in.flac" "$T/in.raw"
python3 - "$T" <<'PY'
import os,pathlib,subprocess,sys
t=pathlib.Path(sys.argv[1]);src=t/'in.flac';raw=(t/'in.raw').read_bytes();data=src.read_bytes();out=t/'out.raw';bad=t/'bad.flac'
i=4
while True:
 h=data[i];size=int.from_bytes(data[i+1:i+4],'big');i+=4+size
 if h&128:break
assert len(data)-i>32768
for sliced in (False,True):
 env=dict(os.environ)
 if sliced:env['MYY_TEST_WIDE_SLICED']='1'
 subprocess.run([str(t/'wide'),str(src),str(out)],env=env,check=True)
 assert out.read_bytes()==raw
 for off in (15,4095,4096,4097,8192,16384,24576,32760):
  # Inside the first 4096-sample frame, which is near 32768 bytes.
  b=bytearray(data);b[i+off]^=1;bad.write_bytes(b)
  p=subprocess.run([str(t/'wide'),str(bad),str(out)],env=env)
  assert p.returncode==1 and out.stat().st_size==0,(sliced,off,p.returncode,out.stat().st_size)
 for off in (4095,4096,4097,8192):
  bad.write_bytes(data[:i+off])
  p=subprocess.run([str(t/'wide'),str(bad),str(out)],env=env)
  assert p.returncode==1 and out.stat().st_size==0,(sliced,off,p.returncode)
 print('PASS', 'sliced' if sliced else 'sync', 'full exact PCM/MD5; 8 body mutations and 4 truncations across refill boundaries rejected before first PCM')
PY
