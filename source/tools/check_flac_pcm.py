#!/usr/bin/env python3
"""Independent reference decoder: requires Xiph flac executable on PATH.
Outputs decoded PCM and 32-bit slot CRCs in the same format as S31 serial logs.
"""
import argparse
import subprocess
import tempfile
from pathlib import Path
from check_wav_pcm import check

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('file',type=Path)
    a=p.parse_args()
    source=a.file.resolve()
    with tempfile.TemporaryDirectory() as tmp:
        out=Path(tmp)/'decoded.wav'
        subprocess.run(['flac','-d','-s','-o',str(out),str(source)],check=True)
        check(out)

if __name__=='__main__': main()
